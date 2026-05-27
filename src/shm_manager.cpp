#include "lean/shm_manager.hpp"
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdexcept>
#include <thread>
#include <chrono>
#include <iostream>

namespace lean {

void* ShmManager::map_publisher_memory(const std::string& topic_name, size_t size) {
    // 1. shm_open with O_CREAT
    std::string clean_name = topic_name;
    size_t pos = 0;
    while ((pos = clean_name.find('/', pos)) != std::string::npos) {
        clean_name.replace(pos, 1, "__");
        pos += 2;
    }
    clean_name = "/lean_topic_" + clean_name;
    
    // We also use O_TRUNC to ensure clean memory if it existed before
    int fd = shm_open(clean_name.c_str(), O_CREAT | O_RDWR | O_TRUNC, 0666);
    if (fd == -1) {
        throw std::runtime_error("shm_open failed for publisher: " + topic_name);
    }

    // 2. ftruncate
    if (ftruncate(fd, size) == -1) {
        close(fd);
        throw std::runtime_error("ftruncate failed for publisher: " + topic_name);
    }

    // 3. mmap
    void* ptr = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd); // Can close fd after mapping

    if (ptr == MAP_FAILED) {
        throw std::runtime_error("mmap failed for publisher: " + topic_name);
    }

    return ptr;
}

void* ShmManager::map_subscriber_memory(const std::string& topic_name, size_t size, std::atomic<bool>* running) {
    std::string clean_name = topic_name;
    size_t pos = 0;
    while ((pos = clean_name.find('/', pos)) != std::string::npos) {
        clean_name.replace(pos, 1, "__");
        pos += 2;
    }
    clean_name = "/lean_topic_" + clean_name;

    int fd = -1;
    // Loop until the publisher creates the shared memory or we are asked to stop
    while (running && running->load(std::memory_order_relaxed)) {
        fd = shm_open(clean_name.c_str(), O_RDWR, 0666);
        if (fd != -1) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    if (!running || !running->load(std::memory_order_relaxed)) {
        if (fd != -1) close(fd);
        return nullptr;
    }

    void* ptr = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);

    if (ptr == MAP_FAILED) {
        throw std::runtime_error("mmap failed for subscriber: " + topic_name);
    }

    return ptr;
}

} // namespace lean
