#pragma once

#include <atomic>
#include <cstdint>
#include <cstring>

namespace lean {

struct alignas(64) MailboxHeader {
    char type_name[64]{0};
    std::atomic<uint32_t> sequence{0};
    char _padding[60]{0}; // Pad to 128 bytes total
};

template <typename T>
struct PodMailbox : public MailboxHeader {
    T payload{};
};

} // namespace lean
