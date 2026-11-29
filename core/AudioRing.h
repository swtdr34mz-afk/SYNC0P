#pragma once
// A long recording buffer: the audio thread keeps writing, other threads copy out any range
// that is still in it. Sample positions count from the start of the stream (never wrap).

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <vector>

namespace swtd::sync0p
{
    class AudioRing
    {
    public:
        explicit AudioRing (size_t capacitySamples) : buf (std::max<size_t> (capacitySamples, 1024)) {}

        void reset() noexcept { total.store (0); }

        // Audio thread only.
        void write (const float* data, int n) noexcept
        {
            int64_t w = total.load (std::memory_order_relaxed);
            const auto cap = (int64_t) buf.size();
            for (int i = 0; i < n; ++i) buf[(size_t) ((w + i) % cap)] = data[i];
            total.store (w + n, std::memory_order_release);
        }

        int64_t written() const noexcept { return total.load (std::memory_order_acquire); }
        size_t capacity() const noexcept { return buf.size(); }

        // Copies [from, from + n). False if part of it is not recorded yet or already overwritten.
        bool read (int64_t from, size_t n, float* dest) const noexcept
        {
            const auto cap = (int64_t) buf.size();
            const int64_t w = written();
            if (from < 0 || from + (int64_t) n > w || w - from > cap) return false;
            for (size_t i = 0; i < n; ++i) dest[i] = buf[(size_t) ((from + (int64_t) i) % cap)];
            // Still valid after copying? (the writer may have lapped us meanwhile)
            return written() - from <= cap;
        }

    private:
        std::vector<float> buf;
        std::atomic<int64_t> total { 0 };
    };
}
