#pragma once
#include <unistd.h>
#include <cstdint>

namespace lean {

constexpr int MAX_TOPIC_LEN = 64;
constexpr int MAX_LINKS = 32;

struct NodeManifest {
    pid_t os_process_id;                // The actual Linux PID
    char node_name[MAX_TOPIC_LEN];
    
    // Bounded arrays for topology tracking
    uint32_t pub_count{0};
    char published_topics[MAX_LINKS][MAX_TOPIC_LEN];
    
    uint32_t sub_count{0};
    char subscribed_topics[MAX_LINKS][MAX_TOPIC_LEN];
};

} // namespace lean
