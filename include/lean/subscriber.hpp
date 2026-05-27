#pragma once

#include "lean/shm_mailbox.hpp"
#include "lean/shm_manager.hpp"
#include <atomic>
#include <thread>
#include <functional>
#include <linux/futex.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <climits>
#include <string>

namespace lean {

template <typename T>
class Subscriber {
public:
    Subscriber(const std::string& topic_name, std::function<void(const T&)> callback) 
        : topic_name_(topic_name), mailbox_(nullptr), callback_(std::move(callback)), running_(true) {
        
        worker_ = std::thread(&Subscriber::listen, this);
    }

    ~Subscriber() {
        running_ = false;
        
        // If we successfully mapped, wake up the futex
        if (mailbox_) {
            syscall(SYS_futex, &mailbox_->sequence, FUTEX_WAKE, INT_MAX, NULL, NULL, 0);
        }
        
        if (worker_.joinable()) {
            worker_.join();
        }
    }

private:
    void listen() {
        size_t mem_size = sizeof(PodMailbox<T>);
        void* mem = ShmManager::map_subscriber_memory(topic_name_, mem_size, &running_);
        
        if (!mem || !running_) {
            return;
        }
        
        mailbox_ = static_cast<PodMailbox<T>*>(mem);
        
        uint32_t current_seq = mailbox_->sequence.load(std::memory_order_acquire);
        
        // Ensure we don't start with an odd sequence (mid-write). Wait for it to become even if so.
        if (current_seq % 2 != 0) {
            current_seq--; 
        }

        while (running_) {
            uint32_t seq1 = mailbox_->sequence.load(std::memory_order_acquire);
            
            // If the sequence is odd, a write is in progress. We should wait.
            // If the sequence is exactly equal to current_seq, there is no new data.
            // Note: We don't check seq1 <= current_seq because if seq1 < current_seq, 
            // the publisher either restarted (reset to 0) or the sequence overflowed.
            if (seq1 % 2 != 0 || seq1 == current_seq) {
                // Sleep until the publisher wakes us
                syscall(SYS_futex, &mailbox_->sequence, FUTEX_WAIT, seq1, NULL, NULL, 0);
                continue;
            }

            // Valid new data! Start SeqLock read.
            T temp_payload = mailbox_->payload;
            
            // Memory barrier to ensure payload read finishes before checking sequence again
            std::atomic_thread_fence(std::memory_order_acquire);
            
            uint32_t seq2 = mailbox_->sequence.load(std::memory_order_acquire);
            
            if (seq1 == seq2) {
                // Successfully read the payload
                current_seq = seq1;
                callback_(temp_payload);
            }
            // If seq1 != seq2, it was overwritten mid-read. We just loop again.
        }
    }

    std::string topic_name_;
    PodMailbox<T>* mailbox_;
    std::function<void(const T&)> callback_;
    std::atomic<bool> running_;
    std::thread worker_;
};

} // namespace lean
