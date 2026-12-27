// audio/Ring.h - lock-free single-producer / single-consumer sample queue (audio callbacks must never lock).
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace oz {

template <size_t N> class Ring {
    static_assert((N & (N - 1)) == 0, "N must be a power of two");
public:
    size_t size() const { return m_w.load(std::memory_order_acquire) - m_r.load(std::memory_order_acquire); }
    size_t write(const int16_t* in, size_t n) {                  // producer only
        const size_t w = m_w.load(std::memory_order_relaxed), free = N - (w - m_r.load(std::memory_order_acquire));
        if (n > free) n = free;
        for (size_t i = 0; i < n; ++i) m_data[(w + i) & (N - 1)] = in[i];
        m_w.store(w + n, std::memory_order_release);
        return n;
    }
    size_t read(int16_t* out, size_t n) {                        // consumer only
        const size_t r = m_r.load(std::memory_order_relaxed), have = m_w.load(std::memory_order_acquire) - r;
        if (n > have) n = have;
        for (size_t i = 0; i < n; ++i) out[i] = m_data[(r + i) & (N - 1)];
        m_r.store(r + n, std::memory_order_release);
        return n;
    }
    void skip(size_t n) { const size_t have = size(); m_r.fetch_add(n > have ? have : n); }   // consumer only
    void clear() { m_r.store(m_w.load()); }
private:
    int16_t m_data[N] = {};
    std::atomic<size_t> m_w{0}, m_r{0};
};

} // namespace oz
