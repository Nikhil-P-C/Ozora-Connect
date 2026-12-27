// audio/ToneAudio.h - a fake mic (440 Hz tone) and speaker (loudness meter) for tests and screenshots.
#pragma once
#include <atomic>
#include <chrono>
#include <cmath>
#include "audio/AudioDevice.h"

namespace oz {

struct ToneStats { std::atomic<long> loudFrames{0}, frames{0}; };

class ToneAudio : public AudioDevice {
public:
    explicit ToneAudio(ToneStats* s = nullptr) : m_stats(s) {}
    bool start() override { m_t0 = Clock::now(); m_read = m_written = 0; return true; }
    void stop() override {}
    bool readFrame(int16_t* out) override {
        if (elapsed() < m_read + FRAME) return false;
        for (int i = 0; i < FRAME; ++i, ++m_read) out[i] = int16_t(9000.0 * std::sin(6.283185307 * 440.0 * double(m_read) / RATE));
        return true;
    }
    size_t queuedOut() override { const long long q = m_written - elapsed(); if (q < 0) { m_written = elapsed(); return 0; } return size_t(q); }
    void write(const int16_t* in, size_t n) override {
        m_written += (long long)n;
        if (!m_stats) return;
        double e = 0; for (size_t i = 0; i < n; ++i) e += double(in[i]) * in[i];
        ++m_stats->frames;
        if (n && std::sqrt(e / double(n)) > 2000) ++m_stats->loudFrames;
    }
private:
    using Clock = std::chrono::steady_clock;
    long long elapsed() const { return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - m_t0).count() * RATE / 1000000; }
    Clock::time_point m_t0;
    long long m_read = 0, m_written = 0;
    ToneStats* m_stats;
};

} // namespace oz
