#pragma once

#include <string>
#include <cstddef>
#include <atomic>

namespace lean {

class ShmManager {
public:
    static void* map_publisher_memory(const std::string& topic_name, size_t size);
    static void* map_subscriber_memory(const std::string& topic_name, size_t size, std::atomic<bool>* running);
};

} // namespace lean
