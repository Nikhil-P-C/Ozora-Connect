// audio/JitterBuffer.h - reorders voice frames and decides what to play next.
// UDP loses, delays and reorders packets. The buffer holds a few 20 ms frames: more when the link stutters,
// fewer when it is clean, so delay stays as low as the radio allows.
#pragma once
#include <cstdint>
#include <map>
#include <vector>

namespace oz {

class JitterBuffer {
public:
    enum class Kind { Silence, Frame, Fec, Conceal };   // Fec: `data` is the NEXT packet, which carries a backup of this one
    static constexpr int MIN_DEPTH = 2, MAX_DEPTH = 8;

    void reset() { m_q.clear(); m_started = m_seen = false; m_next = 0; m_target = MIN_DEPTH + 1; m_dry = m_clean = 0; played = lost = 0; }

    void push(uint16_t seq, const uint8_t* data, size_t n) {
        if (!m_seen) { m_seen = true; m_next = seq; }
        int64_t ext = m_next + int16_t(uint16_t(seq - uint16_t(m_next)));      // unwrap the 16-bit counter
        if (ext < m_next) { if (m_started) return; m_next = ext; }             // too late to play
        if (ext - m_next > 100) { m_q.clear(); m_started = false; m_next = ext; }   // long outage: start over
        m_q[ext].assign(data, data + n);
    }

    Kind pop(std::vector<uint8_t>& data) {
        data.clear();
        if (!m_started) {
            if (int(m_q.size()) < m_target) return Kind::Silence;
            m_started = true; m_next = m_q.begin()->first;
        }
        while (int(m_q.size()) > m_target + 3) {                               // queue grew: skip ahead to cut the delay
            m_q.erase(m_q.begin()); m_next = m_q.begin()->first;
        }
        if (m_q.empty()) {                                                     // ran dry
            m_clean = 0;
            if (++m_dry >= 3) { m_started = false; m_dry = 0; if (m_target < MAX_DEPTH) ++m_target; return Kind::Silence; }
            return Kind::Conceal;
        }
        m_dry = 0;
        if (++m_clean > 500) { m_clean = 0; if (m_target > MIN_DEPTH) --m_target; }    // 10 s clean: tighten
        ++played;
        auto it = m_q.find(m_next);
        if (it != m_q.end()) { data.swap(it->second); m_q.erase(it); ++m_next; return Kind::Frame; }
        ++lost; ++m_next;
        it = m_q.find(m_next);
        if (it != m_q.end()) { data = it->second; return Kind::Fec; }
        return Kind::Conceal;
    }

    int depth() const { return int(m_q.size()); }
    int target() const { return m_target; }
    uint32_t played = 0, lost = 0;

private:
    std::map<int64_t, std::vector<uint8_t>> m_q;
    bool m_started = false, m_seen = false;
    int64_t m_next = 0;
    int m_target = MIN_DEPTH + 1, m_dry = 0, m_clean = 0;
};

} // namespace oz
