#include <iostream>
#include <string>
#include <map>
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <linux/futex.h>
#include <sys/syscall.h>
#include <chrono>
#include <thread>
#include <cstring>
#include <climits>
#include <getopt.h>

#define MCAP_COMPRESSION_NO_LZ4
#define MCAP_COMPRESSION_NO_ZSTD
#define MCAP_IMPLEMENTATION
#include <mcap/reader.hpp>
#include "lean/shm_mailbox.hpp"

using namespace lean;

struct PlaybackTopic {
    std::string topic_name;
    std::string type_name;
    size_t payload_size;
    MailboxHeader* header;
    void* payload;
};

int main(int argc, char** argv) {
    double rate = 1.0;
    bool loop = false;
    bool step = false;

    static struct option long_options[] = {
        {"rate", required_argument, 0, 'r'},
        {"loop", no_argument, 0, 'l'},
        {"step", no_argument, 0, 's'},
        {0, 0, 0, 0}
    };
    int opt;
    int option_index = 0;
    while ((opt = getopt_long(argc, argv, "r:ls", long_options, &option_index)) != -1) {
        switch (opt) {
            case 'r': rate = std::stod(optarg); break;
            case 'l': loop = true; break;
            case 's': step = true; break;
            default: return 1;
        }
    }
    
    if (optind >= argc) {
        std::cerr << "Usage: lean_bag_play [options] <input_file.mcap>\n";
        std::cerr << "Options:\n";
        std::cerr << "  -r, --rate <multiplier>  Playback speed multiplier (default: 1.0)\n";
        std::cerr << "  -l, --loop               Loop playback forever\n";
        std::cerr << "  -s, --step               Step through messages manually\n";
        return 1;
    }
    
    std::string filename = argv[optind];

    mcap::McapReader reader;
    auto status = reader.open(filename);
    if (!status.ok()) {
        std::cerr << "Failed to open MCAP file: " << status.message << "\n";
        return 1;
    }

    std::map<mcap::ChannelId, PlaybackTopic> topics;

    do {
        auto messages = reader.readMessages();
        uint64_t start_record_time = 0;
        auto start_play_time = std::chrono::high_resolution_clock::now();

        std::cout << "Starting MCAP playback...\n";

        for (const auto& view : messages) {
            if (start_record_time == 0) {
                start_record_time = view.message.logTime;
                start_play_time = std::chrono::high_resolution_clock::now();
            }

            auto it = topics.find(view.channel->id);
            if (it == topics.end()) {
                PlaybackTopic pt;
                pt.topic_name = view.channel->topic;
                pt.type_name = view.schema->name;
                
                if (view.message.dataSize < 4) {
                    std::cerr << "Warning: Payload too small for CDR header on topic " << pt.topic_name << "\n";
                    continue;
                }
                pt.payload_size = view.message.dataSize - 4;

                std::string clean_name = pt.topic_name;
                size_t pos = 0;
                while ((pos = clean_name.find('/', pos)) != std::string::npos) {
                    clean_name.replace(pos, 1, "__");
                    pos += 2;
                }
                clean_name = "/lean_topic_" + clean_name;

                int shm_fd = shm_open(clean_name.c_str(), O_CREAT | O_RDWR | O_TRUNC, 0666);
                if (shm_fd == -1) {
                    std::cerr << "Failed to create SHM for topic " << pt.topic_name << "\n";
                    continue;
                }
                
                size_t total_size = sizeof(MailboxHeader) + pt.payload_size;
                ftruncate(shm_fd, total_size);

                void* shm_ptr = mmap(NULL, total_size, PROT_READ | PROT_WRITE, MAP_SHARED, shm_fd, 0);
                close(shm_fd);

                pt.header = static_cast<MailboxHeader*>(shm_ptr);
                pt.payload = static_cast<char*>(shm_ptr) + sizeof(MailboxHeader);

                pt.header->sequence.store(0);
                std::strncpy(pt.header->type_name, pt.type_name.c_str(), 63);
                pt.header->type_name[63] = '\0';

                topics[view.channel->id] = pt;
                it = topics.find(view.channel->id);
                
                std::cout << "Mapped playback topic: " << pt.topic_name << " [" << pt.type_name << "]\n";
            }

            PlaybackTopic& pt = it->second;

            if (step) {
                std::cout << "\n[STEP] Ready to publish to " << pt.topic_name << " (Press Enter)";
                std::cin.get();
                start_play_time = std::chrono::high_resolution_clock::now();
                start_record_time = view.message.logTime;
            } else {
                uint64_t record_elapsed = (view.message.logTime - start_record_time) / rate;
                auto now = std::chrono::high_resolution_clock::now();
                uint64_t play_elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(now - start_play_time).count();

                if (record_elapsed > play_elapsed) {
                    std::this_thread::sleep_for(std::chrono::nanoseconds(record_elapsed - play_elapsed));
                }
            }

            uint32_t current_seq = pt.header->sequence.load(std::memory_order_relaxed);
            pt.header->sequence.store(current_seq + 1, std::memory_order_release);
            
            std::memcpy(pt.payload, reinterpret_cast<const char*>(view.message.data) + 4, pt.payload_size);
            
            pt.header->sequence.store(current_seq + 2, std::memory_order_release);
            syscall(SYS_futex, &pt.header->sequence, FUTEX_WAKE, INT_MAX, NULL, NULL, 0);
        }
        
        if (loop) {
            std::cout << "Looping playback...\n";
            reader.close();
            reader.open(filename);
        }
    } while (loop);

    std::cout << "Playback finished.\n";
    return 0;
}
