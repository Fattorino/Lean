#pragma once

#include "lean/shm_mailbox.hpp"
#include <memory>
#include <atomic>
#include <linux/futex.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <climits>
#include <cstring>

namespace lean {

template <typename T>
class Publisher {
public:
    explicit Publisher(PodMailbox<T>* mailbox) : mailbox_(mailbox) {
        // Embed the auto-generated static TYPE_NAME into the shared memory header
        std::strncpy(mailbox_->type_name, T::TYPE_NAME, sizeof(mailbox_->type_name) - 1);
        mailbox_->type_name[sizeof(mailbox_->type_name) - 1] = '\0';
    }

    void publish(const T& msg) {
        uint32_t seq = mailbox_->sequence.load(std::memory_order_relaxed);
        
        // Write logic: Increment sequence (becomes odd), signifying a write is in progress
        mailbox_->sequence.store(seq + 1, std::memory_order_release);
        
        // Write payload
        mailbox_->payload = msg;
        
        // Finish write: Increment sequence again (becomes even)
        mailbox_->sequence.store(seq + 2, std::memory_order_release);

        // Wake sleeping subscribers
        syscall(SYS_futex, &mailbox_->sequence, FUTEX_WAKE, INT_MAX, NULL, NULL, 0);
    }

private:
    PodMailbox<T>* mailbox_;
};

} // namespace lean
