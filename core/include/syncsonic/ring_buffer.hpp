#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <type_traits>
#include <vector>
#include <algorithm>
#include <cstring>

namespace syncsonic {

// Lock-free Single-Producer Single-Consumer ring buffer for real-time audio.
// Capacity is rounded up to a power of two for fast masking.
template <typename T>
class SpscRingBuffer {
    static_assert(std::is_trivially_copyable_v<T>, "SpscRingBuffer requires trivially copyable element type");

public:
    explicit SpscRingBuffer(size_t min_capacity) {
        size_t cap = 1;
        const size_t max_pow2 = size_t(1) << (std::numeric_limits<size_t>::digits - 1);
        const size_t target = std::min(std::max<size_t>(1, min_capacity), max_pow2);
        while (cap < target) {
            cap <<= 1;
        }
        buffer_.resize(cap);
        mask_ = cap - 1;
    }

    size_t capacity() const noexcept { return buffer_.size(); }

    size_t available_read() const noexcept {
        const size_t w = write_idx_.load(std::memory_order_acquire);
        const size_t r = read_idx_.load(std::memory_order_relaxed);
        return w - r;
    }

    size_t available_write() const noexcept {
        const size_t w = write_idx_.load(std::memory_order_relaxed);
        const size_t r = read_idx_.load(std::memory_order_acquire);
        const size_t used = w - r;
        return (used >= buffer_.size()) ? 0 : (buffer_.size() - used);
    }

    size_t push(const T* data, size_t count) noexcept {
        if (!data || count == 0) return 0;
        const size_t w = write_idx_.load(std::memory_order_relaxed);
        const size_t r = read_idx_.load(std::memory_order_acquire);
        const size_t used = w - r;
        const size_t free_space = (used >= buffer_.size()) ? 0 : (buffer_.size() - used);
        const size_t to_write = std::min(count, free_space);
        if (to_write == 0) return 0;

        const size_t start = w & mask_;
        const size_t first_chunk = std::min(to_write, buffer_.size() - start);
        std::memcpy(&buffer_[start], data, first_chunk * sizeof(T));
        if (to_write > first_chunk) {
            std::memcpy(&buffer_[0], data + first_chunk, (to_write - first_chunk) * sizeof(T));
        }

        write_idx_.store(w + to_write, std::memory_order_release);
        return to_write;
    }

    size_t pop(T* out, size_t count) noexcept {
        if (!out || count == 0) return 0;
        const size_t w = write_idx_.load(std::memory_order_acquire);
        const size_t r = read_idx_.load(std::memory_order_relaxed);
        const size_t avail = w - r;
        const size_t to_read = std::min(count, avail);
        if (to_read == 0) return 0;

        const size_t start = r & mask_;
        const size_t first_chunk = std::min(to_read, buffer_.size() - start);
        std::memcpy(out, &buffer_[start], first_chunk * sizeof(T));
        if (to_read > first_chunk) {
            std::memcpy(out + first_chunk, &buffer_[0], (to_read - first_chunk) * sizeof(T));
        }

        read_idx_.store(r + to_read, std::memory_order_release);
        return to_read;
    }

    // Consumer-thread ONLY: discard oldest elements to keep buffer latency bounded.
    // Calling from the producer thread concurrently with pop() is a data race.
    size_t discard(size_t count) noexcept {
        const size_t w = write_idx_.load(std::memory_order_acquire);
        const size_t r = read_idx_.load(std::memory_order_relaxed);
        const size_t avail = w - r;
        const size_t to_drop = std::min(count, avail);
        read_idx_.store(r + to_drop, std::memory_order_release);
        return to_drop;
    }

    // Non-concurrent: call only from the consumer thread or when both threads are stopped.
    void clear() noexcept {
        const size_t w = write_idx_.load(std::memory_order_acquire);
        read_idx_.store(w, std::memory_order_release);
    }

private:
    std::vector<T> buffer_;
    size_t mask_ = 0;
    alignas(64) std::atomic<size_t> write_idx_{0};
    alignas(64) std::atomic<size_t> read_idx_{0};
};

} // namespace syncsonic
