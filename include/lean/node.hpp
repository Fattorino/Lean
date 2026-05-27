#pragma once

#include "lean/shm_manager.hpp"
#include "lean/publisher.hpp"
#include "lean/subscriber.hpp"
#include "lean/shm_mailbox.hpp"
#include "lean/manifest.hpp"
#include <string>
#include <memory>
#include <new>
#include <functional>
#include <cstring>
#include <atomic>
#include <sys/mman.h>
#include <unistd.h>
#include <fcntl.h>
#include <toml++/toml.h>

namespace lean {

class Node {
public:
    Node(int argc, char** argv, const std::string& node_name);
    ~Node();

    // Prevent copy and move to ensure manifest stays valid
    Node(const Node&) = delete;
    Node& operator=(const Node&) = delete;

    template <typename T>
    std::shared_ptr<Publisher<T>> create_publisher(const std::string& topic_name) {
        size_t mem_size = sizeof(PodMailbox<T>);
        void* mem = ShmManager::map_publisher_memory(topic_name, mem_size);
        
        auto* mailbox = new (mem) PodMailbox<T>();

        // Decentralized schema dump
        std::string t_name = T::TYPE_NAME;
        size_t pos = 0;
        while ((pos = t_name.find("::", pos)) != std::string::npos) {
            t_name.replace(pos, 2, "_");
            pos += 1;
        }
        std::string schema_file = "/lean_sys_schema_" + t_name;
        
        // Use O_EXCL to only write if it doesn't exist
        int schema_fd = shm_open(schema_file.c_str(), O_CREAT | O_EXCL | O_RDWR, 0666);
        if (schema_fd != -1) {
            std::string schema_content = T::SCHEMA;
            ftruncate(schema_fd, schema_content.length());
            void* ptr = mmap(NULL, schema_content.length(), PROT_WRITE, MAP_SHARED, schema_fd, 0);
            if (ptr != MAP_FAILED) {
                std::memcpy(ptr, schema_content.c_str(), schema_content.length());
                munmap(ptr, schema_content.length());
            }
            close(schema_fd);
        }

        // Register publisher in manifest
        if (manifest_ && manifest_->pub_count < MAX_LINKS) {
            // Using atomic fetch_add in case of multithreaded creation
            uint32_t idx = __sync_fetch_and_add(&manifest_->pub_count, 1);
            if (idx < MAX_LINKS) {
                std::strncpy(manifest_->published_topics[idx], topic_name.c_str(), MAX_TOPIC_LEN - 1);
                manifest_->published_topics[idx][MAX_TOPIC_LEN - 1] = '\0';
            } else {
                __sync_fetch_and_sub(&manifest_->pub_count, 1);
            }
        }

        return std::make_shared<Publisher<T>>(mailbox);
    }

    template <typename T>
    std::shared_ptr<Subscriber<T>> create_subscriber(const std::string& topic_name, std::function<void(const T&)> callback) {
        // Register subscriber in manifest
        if (manifest_ && manifest_->sub_count < MAX_LINKS) {
            uint32_t idx = __sync_fetch_and_add(&manifest_->sub_count, 1);
            if (idx < MAX_LINKS) {
                std::strncpy(manifest_->subscribed_topics[idx], topic_name.c_str(), MAX_TOPIC_LEN - 1);
                manifest_->subscribed_topics[idx][MAX_TOPIC_LEN - 1] = '\0';
            } else {
                __sync_fetch_and_sub(&manifest_->sub_count, 1);
            }
        }

        return std::make_shared<Subscriber<T>>(topic_name, std::move(callback));
    }

    const toml::table& config() const { return config_tree_; }

protected:
    toml::table config_tree_;

private:
    std::string node_name_;
    int manifest_fd_{-1};
    NodeManifest* manifest_{nullptr};
};

} // namespace lean
