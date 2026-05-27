#include <iostream>
#include <string>
#include <vector>
#include <regex>
#include <dirent.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <linux/futex.h>
#include <sys/syscall.h>
#include <chrono>
#include <thread>
#include <atomic>
#include <csignal>
#include <cstring>
#include <climits>
#include <mutex>
#define MCAP_COMPRESSION_NO_LZ4
#define MCAP_COMPRESSION_NO_ZSTD
#define MCAP_IMPLEMENTATION
#include <mcap/writer.hpp>
#include "lean/shm_mailbox.hpp"

using namespace lean;

std::atomic<bool> recording{true};

void signal_handler(int) {
    recording.store(false, std::memory_order_relaxed);
}

struct LoggerCtx {
    std::string topic_name;
    std::string type_name;
    int shm_fd;
    size_t payload_size;
    MailboxHeader* header;
    void* payload;
    mcap::ChannelId channel_id;
    std::thread worker;
};

std::mutex writer_mutex;

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "Usage: lean_bag_record <output_file.mcap> [--regex <pattern>]\n";
        return 1;
    }

    std::string filename = argv[1];
    if (filename == "-h" || filename == "--help") {
        std::cout << "Usage: lean_bag_record <output_file.mcap> [options]\n";
        std::cout << "Options:\n";
        std::cout << "  --regex <pattern>       Record only topics matching the regular expression\n";
        std::cout << "  -t, --topics <topics>   Record specific topics (space separated)\n";
        std::cout << "  -h, --help              Show this help message\n";
        return 0;
    }

    std::string regex_str = ".*";
    std::vector<std::string> explicit_topics;
    bool using_topics = false;

    for (int i = 2; i < argc; ++i) {
        if (std::string(argv[i]) == "--regex" && i + 1 < argc) {
            regex_str = argv[i + 1];
            i++;
        } else if (std::string(argv[i]) == "-t" || std::string(argv[i]) == "--topics") {
            using_topics = true;
            for (int j = i + 1; j < argc; ++j) {
                if (argv[j][0] == '-') {
                    break;
                }
                explicit_topics.push_back(argv[j]);
                i = j;
            }
        }
    }
    
    std::regex topic_regex(regex_str);

    std::signal(SIGINT, signal_handler);
    std::signal(SIGTERM, signal_handler);

    mcap::McapWriterOptions options("");
    mcap::McapWriter writer;
    auto status = writer.open(argv[1], options);
    if (!status.ok()) {
        std::cerr << "Failed to open MCAP file: " << status.message << "\n";
        return 1;
    }

    DIR* dir = opendir("/dev/shm");
    if (!dir) {
        std::cerr << "Could not open /dev/shm\n";
        return 1;
    }

    std::vector<LoggerCtx*> contexts;

    struct dirent* entry;
    while ((entry = readdir(dir)) != nullptr) {
        std::string name = entry->d_name;
        if (name.find("lean_topic_") == 0) {
            std::string topic_name = name.substr(11);
            size_t pos = 0;
            while ((pos = topic_name.find("__", pos)) != std::string::npos) {
                topic_name.replace(pos, 2, "/");
                pos += 1;
            }

            if (using_topics) {
                bool found = false;
                for (const auto& t : explicit_topics) {
                    if (t == topic_name) {
                        found = true;
                        break;
                    }
                }
                if (!found) continue;
            } else {
                if (!std::regex_match(topic_name, topic_regex)) {
                    continue;
                }
            }

            std::string shm_name = name;
            int fd = shm_open(shm_name.c_str(), O_RDONLY, 0666);
            if (fd == -1) continue;

            struct stat st;
            fstat(fd, &st);
            size_t total_size = st.st_size;
            size_t payload_size = total_size - sizeof(MailboxHeader);

            void* ptr = mmap(NULL, total_size, PROT_READ, MAP_SHARED, fd, 0);
            if (ptr == MAP_FAILED) {
                close(fd);
                continue;
            }

            auto* header = static_cast<MailboxHeader*>(ptr);
            std::string type_name = header->type_name;

            // Load schema
            std::string clean_type = type_name;
            pos = 0;
            while ((pos = clean_type.find("::", pos)) != std::string::npos) {
                clean_type.replace(pos, 2, "_");
                pos += 1;
            }
            std::string schema_file = "lean_sys_schema_" + clean_type;
            int schema_fd = shm_open(schema_file.c_str(), O_RDONLY, 0666);
            std::string schema_text = "";
            if (schema_fd != -1) {
                struct stat schema_st;
                fstat(schema_fd, &schema_st);
                void* schema_ptr = mmap(NULL, schema_st.st_size, PROT_READ, MAP_SHARED, schema_fd, 0);
                if (schema_ptr != MAP_FAILED) {
                    schema_text = std::string(static_cast<const char*>(schema_ptr), schema_st.st_size);
                    munmap(schema_ptr, schema_st.st_size);
                }
                close(schema_fd);
            }

            // Register schema and channel
            mcap::Schema schema(type_name, "ros2msg", schema_text);
            writer.addSchema(schema);

            mcap::Channel channel(topic_name, "cdr", schema.id);
            writer.addChannel(channel);

            auto* ctx = new LoggerCtx();
            ctx->topic_name = topic_name;
            ctx->type_name = type_name;
            ctx->shm_fd = fd;
            ctx->payload_size = payload_size;
            ctx->header = header;
            ctx->payload = static_cast<char*>(ptr) + sizeof(MailboxHeader);
            ctx->channel_id = channel.id;

            contexts.push_back(ctx);
            std::cout << "Recording topic: " << topic_name << "\n";
        }
    }
    closedir(dir);

    // The magic CDR header (Little Endian)
    const uint8_t cdr_header[4] = {0x00, 0x01, 0x00, 0x00};

    std::cout << "Recording... Press Ctrl+C to stop.\n";

    for (auto* ctx : contexts) {
        ctx->worker = std::thread([ctx, &writer, &cdr_header]() {
            uint32_t last_seq = ctx->header->sequence.load(std::memory_order_acquire);
            if (last_seq % 2 != 0) last_seq--;

            std::vector<uint8_t> cdr_payload;
            cdr_payload.reserve(4 + ctx->payload_size);

            while (recording.load(std::memory_order_relaxed)) {
                uint32_t seq1 = ctx->header->sequence.load(std::memory_order_acquire);
                if (seq1 % 2 != 0 || seq1 == last_seq) {
                    syscall(SYS_futex, &ctx->header->sequence, FUTEX_WAIT, seq1, NULL, NULL, 0);
                    continue;
                }

                std::atomic_thread_fence(std::memory_order_acquire);
                uint32_t seq2 = ctx->header->sequence.load(std::memory_order_acquire);
                
                if (seq1 == seq2) {
                    last_seq = seq1;
                    
                    cdr_payload.clear();
                    cdr_payload.insert(cdr_payload.end(), cdr_header, cdr_header + 4);
                    auto raw_bytes = static_cast<const uint8_t*>(ctx->payload);
                    cdr_payload.insert(cdr_payload.end(), raw_bytes, raw_bytes + ctx->payload_size);

                    uint64_t now_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                        std::chrono::system_clock::now().time_since_epoch()).count();

                    mcap::Message msg;
                    msg.channelId = ctx->channel_id;
                    msg.sequence = seq1 / 2;
                    msg.publishTime = now_ns;
                    msg.logTime = now_ns;
                    msg.data = reinterpret_cast<const std::byte*>(cdr_payload.data());
                    msg.dataSize = cdr_payload.size();

                    std::lock_guard<std::mutex> lock(writer_mutex);
                    writer.write(msg);
                }
            }
        });
    }

    // Wait until recording stops
    while (recording.load(std::memory_order_relaxed)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    // Wake all futexes to cleanly join threads
    for (auto* ctx : contexts) {
        syscall(SYS_futex, &ctx->header->sequence, FUTEX_WAKE, INT_MAX, NULL, NULL, 0);
    }

    for (auto* ctx : contexts) {
        if (ctx->worker.joinable()) ctx->worker.join();
        munmap(ctx->header, ctx->payload_size + sizeof(MailboxHeader));
        close(ctx->shm_fd);
        delete ctx;
    }

    writer.close();
    std::cout << "Recording finished.\n";
    return 0;
}
