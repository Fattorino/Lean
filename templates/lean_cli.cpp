#include <iostream>
#include <string>
#include <vector>
#include <dirent.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <linux/futex.h>
#include <sys/syscall.h>
#include <chrono>
#include <thread>
#include <signal.h>
#include "lean_cli_registry.hpp"
#include "lean/shm_mailbox.hpp"
#include "lean/manifest.hpp"

using namespace lean;

bool is_node_alive(pid_t pid) {
    return (kill(pid, 0) == 0);
}

void list_topics() {
    DIR* dir = opendir("/dev/shm");
    if (!dir) {
        std::cerr << "Could not open /dev/shm\n";
        return;
    }
    
    std::cout << "Active Topics:\n";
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
            
            int fd = shm_open(name.c_str(), O_RDONLY, 0666);
            if (fd != -1) {
                void* ptr = mmap(NULL, sizeof(MailboxHeader), PROT_READ, MAP_SHARED, fd, 0);
                if (ptr != MAP_FAILED) {
                    auto* header = static_cast<MailboxHeader*>(ptr);
                    std::cout << "  " << topic_name << "\t[" << header->type_name << "]\n";
                    munmap(ptr, sizeof(MailboxHeader));
                }
                close(fd);
            }
        }
    }
    closedir(dir);
}

void echo_topic(const std::string& topic_name) {
    std::string clean_name = topic_name;
    size_t pos = 0;
    while ((pos = clean_name.find('/', pos)) != std::string::npos) {
        clean_name.replace(pos, 1, "__");
        pos += 2;
    }
    clean_name = "/lean_topic_" + clean_name;

    int fd = shm_open(clean_name.c_str(), O_RDONLY, 0666);
    if (fd == -1) {
        std::cerr << "Topic not found: " << topic_name << "\n";
        return;
    }

    struct stat st;
    fstat(fd, &st);
    size_t total_size = st.st_size;

    void* ptr = mmap(NULL, total_size, PROT_READ, MAP_SHARED, fd, 0);
    close(fd);
    if (ptr == MAP_FAILED) return;

    auto* header = static_cast<MailboxHeader*>(ptr);
    void* payload = static_cast<char*>(ptr) + sizeof(MailboxHeader);

    std::string type_name = header->type_name;
    if (lean_cli::get_payload_size(type_name) == 0) {
        std::cerr << "Unknown type in registry: " << type_name << "\n";
        return;
    }

    uint32_t last_seq = header->sequence.load(std::memory_order_acquire);
    if (last_seq % 2 != 0) last_seq--;

    while (true) {
        uint32_t seq1 = header->sequence.load(std::memory_order_acquire);
        if (seq1 % 2 != 0 || seq1 == last_seq) {
            syscall(SYS_futex, &header->sequence, FUTEX_WAIT, seq1, NULL, NULL, 0);
            continue;
        }

        std::atomic_thread_fence(std::memory_order_acquire);
        uint32_t seq2 = header->sequence.load(std::memory_order_acquire);
        
        if (seq1 == seq2) {
            last_seq = seq1;
            lean_cli::print_payload_as_json(type_name, payload);
        }
    }
}

void hz_topic(const std::string& topic_name) {
    std::string clean_name = topic_name;
    size_t pos = 0;
    while ((pos = clean_name.find('/', pos)) != std::string::npos) {
        clean_name.replace(pos, 1, "__");
        pos += 2;
    }
    clean_name = "/lean_topic_" + clean_name;

    int fd = shm_open(clean_name.c_str(), O_RDONLY, 0666);
    if (fd == -1) {
        std::cerr << "Topic not found: " << topic_name << "\n";
        return;
    }

    void* ptr = mmap(NULL, sizeof(MailboxHeader), PROT_READ, MAP_SHARED, fd, 0);
    close(fd);
    if (ptr == MAP_FAILED) return;

    auto* header = static_cast<MailboxHeader*>(ptr);
    uint32_t last_seq = header->sequence.load(std::memory_order_acquire);
    if (last_seq % 2 != 0) last_seq--;

    auto last_time = std::chrono::high_resolution_clock::now();
    int count = 0;
    
    std::cout << "Subscribed to " << topic_name << "\n";

    while (true) {
        uint32_t seq1 = header->sequence.load(std::memory_order_acquire);
        if (seq1 % 2 != 0 || seq1 == last_seq) {
            syscall(SYS_futex, &header->sequence, FUTEX_WAIT, seq1, NULL, NULL, 0);
            continue;
        }

        std::atomic_thread_fence(std::memory_order_acquire);
        uint32_t seq2 = header->sequence.load(std::memory_order_acquire);
        
        if (seq1 == seq2) {
            last_seq = seq1;
            auto now = std::chrono::high_resolution_clock::now();
            if (count > 0) {
                double dt = std::chrono::duration<double>(now - last_time).count();
                std::cout << "Hz: " << (1.0 / dt) << " | Period: " << (dt * 1e6) << " us\n";
            }
            last_time = now;
            count++;
        }
    }
}

void info_topic(const std::string& topic_name) {
    std::string clean_name = topic_name;
    size_t pos = 0;
    while ((pos = clean_name.find('/', pos)) != std::string::npos) {
        clean_name.replace(pos, 1, "__");
        pos += 2;
    }
    clean_name = "/lean_topic_" + clean_name;

    int fd = shm_open(clean_name.c_str(), O_RDONLY, 0666);
    if (fd == -1) {
        std::cerr << "Topic not found: " << topic_name << "\n";
        return;
    }

    void* ptr = mmap(NULL, sizeof(MailboxHeader), PROT_READ, MAP_SHARED, fd, 0);
    close(fd);
    if (ptr == MAP_FAILED) return;

    auto* header = static_cast<MailboxHeader*>(ptr);
    std::string type_name = header->type_name;
    munmap(ptr, sizeof(MailboxHeader));

    std::cout << "Topic: " << topic_name << "\n";
    std::cout << "Type:  " << type_name << "\n\n";

    DIR* dir = opendir("/dev/shm");
    if (!dir) return;

    std::vector<std::string> publishers;
    std::vector<std::string> subscribers;

    struct dirent* entry;
    while ((entry = readdir(dir)) != nullptr) {
        std::string name = entry->d_name;
        if (name.find("lean_sys_node_") == 0) {
            int nfd = shm_open(name.c_str(), O_RDWR, 0666);
            if (nfd != -1) {
                void* nptr = mmap(NULL, sizeof(NodeManifest), PROT_READ | PROT_WRITE, MAP_SHARED, nfd, 0);
                if (nptr != MAP_FAILED) {
                    auto* manifest = static_cast<NodeManifest*>(nptr);
                    if (is_node_alive(manifest->os_process_id)) {
                        for (uint32_t i = 0; i < manifest->pub_count && i < MAX_LINKS; ++i) {
                            if (std::string(manifest->published_topics[i]) == topic_name) {
                                publishers.push_back(manifest->node_name);
                            }
                        }
                        for (uint32_t i = 0; i < manifest->sub_count && i < MAX_LINKS; ++i) {
                            if (std::string(manifest->subscribed_topics[i]) == topic_name) {
                                subscribers.push_back(manifest->node_name);
                            }
                        }
                    } else {
                        shm_unlink(name.c_str());
                    }
                    munmap(nptr, sizeof(NodeManifest));
                }
                close(nfd);
            }
        }
    }
    closedir(dir);

    std::cout << "Publishers: (" << publishers.size() << ")\n";
    for (const auto& pub : publishers) {
        std::cout << "  - " << pub << "\n";
    }

    std::cout << "\nSubscribers: (" << subscribers.size() << ")\n";
    for (const auto& sub : subscribers) {
        std::cout << "  - " << sub << "\n";
    }
}

void list_nodes() {
    DIR* dir = opendir("/dev/shm");
    if (!dir) {
        std::cerr << "Could not open /dev/shm\n";
        return;
    }
    
    std::cout << "Active Nodes:\n";
    struct dirent* entry;
    while ((entry = readdir(dir)) != nullptr) {
        std::string name = entry->d_name;
        if (name.find("lean_sys_node_") == 0) {
            int fd = shm_open(name.c_str(), O_RDWR, 0666);
            if (fd != -1) {
                void* ptr = mmap(NULL, sizeof(NodeManifest), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
                if (ptr != MAP_FAILED) {
                    auto* manifest = static_cast<NodeManifest*>(ptr);
                    if (is_node_alive(manifest->os_process_id)) {
                        std::cout << "  " << manifest->node_name << " [PID: " << manifest->os_process_id << "]\n";
                    } else {
                        // Cleanup ghost node
                        std::cout << "  Cleaning up ghost node: " << manifest->node_name << "\n";
                        shm_unlink(name.c_str());
                    }
                    munmap(ptr, sizeof(NodeManifest));
                }
                close(fd);
            }
        }
    }
    closedir(dir);
}

void info_node(const std::string& node_name) {
    std::string clean_name = node_name;
    if (clean_name.front() == '/') clean_name = clean_name.substr(1);
    
    std::string shm_name = "/lean_sys_node_" + clean_name;
    
    int fd = shm_open(shm_name.c_str(), O_RDWR, 0666);
    if (fd == -1) {
        std::cerr << "Node not found: " << node_name << "\n";
        return;
    }
    
    void* ptr = mmap(NULL, sizeof(NodeManifest), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (ptr == MAP_FAILED) {
        std::cerr << "Failed to map manifest for node: " << node_name << "\n";
        return;
    }
    
    auto* manifest = static_cast<NodeManifest*>(ptr);
    
    if (!is_node_alive(manifest->os_process_id)) {
        std::cout << "Node is a ghost (process dead). Cleaning up.\n";
        munmap(ptr, sizeof(NodeManifest));
        shm_unlink(shm_name.c_str());
        return;
    }
    
    std::cout << "Node: " << manifest->node_name << "\n";
    std::cout << "  PID: " << manifest->os_process_id << "\n";
    
    std::cout << "  Publishers: (" << manifest->pub_count << ")\n";
    for (uint32_t i = 0; i < manifest->pub_count && i < MAX_LINKS; ++i) {
        std::cout << "    - " << manifest->published_topics[i] << "\n";
    }
    
    std::cout << "  Subscribers: (" << manifest->sub_count << ")\n";
    for (uint32_t i = 0; i < manifest->sub_count && i < MAX_LINKS; ++i) {
        std::cout << "    - " << manifest->subscribed_topics[i] << "\n";
    }
    
    munmap(ptr, sizeof(NodeManifest));
}

int main(int argc, char** argv) {
    if (argc < 3) {
        std::cerr << "Usage: lean_cli [topic|node] [command] [args...]\n";
        return 1;
    }
    
    std::string type = argv[1];
    std::string cmd = argv[2];
    
    if (type == "topic") {
        if (cmd == "list") {
            list_topics();
        } else if (cmd == "echo" && argc >= 4) {
            echo_topic(argv[3]);
        } else if (cmd == "hz" && argc >= 4) {
            hz_topic(argv[3]);
        } else if (cmd == "info" && argc >= 4) {
            info_topic(argv[3]);
        } else {
            std::cerr << "Invalid topic command\n";
        }
    } else if (type == "node") {
        if (cmd == "list") {
            list_nodes();
        } else if (cmd == "info" && argc >= 4) {
            info_node(argv[3]);
        } else {
            std::cerr << "Invalid node command\n";
        }
    } else {
        std::cerr << "Unknown entity type: " << type << "\n";
    }
    return 0;
}
