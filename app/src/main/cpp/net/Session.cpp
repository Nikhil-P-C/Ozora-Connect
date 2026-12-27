#include "net/Session.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/ip.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/resource.h>
#include <unistd.h>
#include <opus.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <random>

namespace oz {
namespace {

using proto::Type;
using proto::Reason;

constexpr double RING_TIMEOUT = 30, PEER_TIMEOUT = 6, ENDED_SHOW = 2.5;

double monotonic() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
uint32_t millis() { return uint32_t(monotonic() * 1000.0); }

float level(const int16_t* s, int n) {
    double e = 0; for (int i = 0; i < n; ++i) e += double(s[i]) * s[i];
    return float(std::min(1.0, std::sqrt(e / n) / 9000.0));
}

} // namespace

Session::Session(AudioFactory audio, StateHook hook) : m_factory(std::move(audio)), m_hook(std::move(hook)) {}
Session::~Session() { stop(); }

bool Session::start(const SessionConfig& cfg) {
    stop();
    m_cfg = cfg;
    m_sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (m_sock < 0) return false;
    const int one = 1, tos = 0xB8;                                     // expedited forwarding: Wi-Fi voice queue
    setsockopt(m_sock, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    setsockopt(m_sock, IPPROTO_IP, IP_TOS, &tos, sizeof tos);
    sockaddr_in a{}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_ANY); a.sin_port = htons(cfg.localPort);
    if (bind(m_sock, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0) { close(m_sock); m_sock = -1; return false; }
    fcntl(m_sock, F_SETFL, fcntl(m_sock, F_GETFL, 0) | O_NONBLOCK);

    m_peerIp = 0; m_peerPort = htons(cfg.peerPort);
    if (!cfg.peerIp.empty() && inet_pton(AF_INET, cfg.peerIp.c_str(), &m_peerIp) != 1) { close(m_sock); m_sock = -1; return false; }
    m_linked = false; m_state = Call::Offline; m_peerName.clear(); m_note.clear(); m_call = m_lastEnded = 0; m_rtt = -1;
    m_nextHello = 0; m_muted = false;
    { std::lock_guard<std::mutex> l(m_mutex); m_snap = Snapshot{}; m_cmds.clear(); }
    m_run = true;
    m_thread = std::thread(&Session::loop, this);
    return true;
}

void Session::stop() {
    m_run = false;
    if (m_thread.joinable()) m_thread.join();
}

void Session::command(Cmd c) { std::lock_guard<std::mutex> l(m_mutex); m_cmds.push_back(c); }
Snapshot Session::snapshot() const { std::lock_guard<std::mutex> l(m_mutex); return m_snap; }

void Session::loop() {
    setpriority(PRIO_PROCESS, 0, -16);                                 // best effort (Android allows it)
    uint8_t buf[proto::MAX_PACKET + 1];
    while (m_run) {
        pollfd p{m_sock, POLLIN, 0};
        poll(&p, 1, m_state == Call::Active ? 4 : 30);
        const double now = monotonic();
        for (int i = 0; i < 64; ++i) {
            sockaddr_in from{}; socklen_t len = sizeof from;
            const ssize_t n = recvfrom(m_sock, buf, sizeof buf, 0, reinterpret_cast<sockaddr*>(&from), &len);
            if (n <= 0) break;
            handle(buf, size_t(n), from.sin_addr.s_addr, from.sin_port, now);
        }
        std::vector<Cmd> cmds;
        { std::lock_guard<std::mutex> l(m_mutex); cmds.swap(m_cmds); }
        for (Cmd c : cmds) apply(c, now);
        timers(now);
        if (m_state == Call::Active) pumpVoice(now);
        publish(now);
    }
    if (m_call && (m_state == Call::Outgoing || m_state == Call::Active || m_state == Call::Incoming)) sendBye(m_call, Reason::Hangup);
    stopVoice();
    setState(Call::Offline);
    publish(monotonic());
    close(m_sock); m_sock = -1;
}

void Session::send(Type t, const void* data, size_t n, uint32_t call, uint16_t seq) {
    if (!m_peerIp) return;
    uint8_t buf[proto::MAX_PACKET];
    const size_t len = proto::encode(buf, {t, seq, call}, data, n);
    sockaddr_in a{}; a.sin_family = AF_INET; a.sin_addr.s_addr = m_peerIp; a.sin_port = m_peerPort;
    sendto(m_sock, buf, len, 0, reinterpret_cast<sockaddr*>(&a), sizeof a);
}

void Session::sendBye(uint32_t call, Reason r) {
    const uint8_t b = uint8_t(r);
    for (int i = 0; i < 3; ++i) send(Type::Bye, &b, 1, call);          // UDP: repeat instead of waiting for a reply
}

void Session::handle(const uint8_t* p, size_t n, uint32_t ip, uint16_t port, double now) {
    proto::Header h;
    if (!proto::decode(p, n, h)) return;
    const bool hello = h.type == Type::Hello || h.type == Type::HelloAck;
    if (m_peerIp && (ip != m_peerIp || port != m_peerPort)) return;    // one peer at a time
    if (!m_peerIp) { if (h.type != Type::Hello) return; m_peerIp = ip; m_peerPort = port; }
    const uint8_t* data = p + proto::HEADER;
    const size_t len = n - proto::HEADER;
    m_lastHeard = now;

    if (hello) {
        std::string name(reinterpret_cast<const char*>(data), std::min<size_t>(len, 48));
        for (char& c : name) if (static_cast<unsigned char>(c) < 32) c = ' ';
        if (!name.empty()) m_peerName = name;
        if (h.type == Type::Hello) send(Type::HelloAck, m_cfg.name.data(), m_cfg.name.size());
    }
    if (!m_linked && (hello || h.type == Type::Ping)) { m_linked = true; if (m_state == Call::Offline) { m_note.clear(); setState(Call::Idle); } }
    if (!m_linked) return;

    switch (h.type) {
        case Type::Ping: send(Type::Pong, data, len); break;
        case Type::Pong: if (len == 4) m_rtt = int(millis() - proto::get32(data)); break;
        case Type::Invite:
            if (!h.call) break;
            if (h.call == m_lastEnded) sendBye(h.call, Reason::Hangup);
            else if (m_state == Call::Idle || m_state == Call::Ended) { m_call = h.call; m_lastInvite = now; m_note.clear(); setState(Call::Incoming); }
            else if (m_state == Call::Incoming && h.call == m_call) m_lastInvite = now;
            else if (m_state == Call::Outgoing) {                      // both pressed CALL: the lower id wins
                if (h.call < m_call) { m_call = h.call; send(Type::Accept, nullptr, 0, m_call); startVoice(now); }
            } else if (m_state == Call::Active && h.call == m_call) send(Type::Accept, nullptr, 0, m_call);   // our accept was lost
            else if (h.call != m_call) sendBye(h.call, Reason::Busy);
            break;
        case Type::Accept:
            if (m_state == Call::Outgoing && h.call == m_call) startVoice(now);
            else if (h.call == m_lastEnded) sendBye(h.call, Reason::Hangup);
            break;
        case Type::Bye: {
            if (h.call != m_call || (m_state != Call::Outgoing && m_state != Call::Incoming && m_state != Call::Active)) break;
            const Reason r = len ? Reason(data[0]) : Reason::Hangup;
            finish(r == Reason::Declined ? "CALL DECLINED" : r == Reason::Busy ? "PEER IS BUSY" : r == Reason::NoAnswer ? "NO ANSWER"
                   : m_state == Call::Incoming ? "MISSED CALL" : "CALL ENDED", now);
            break;
        }
        case Type::Audio:
            if (h.call == m_call && m_state == Call::Outgoing) startVoice(now);        // the accept was lost but they are talking
            if (h.call == m_call && m_state == Call::Active) { m_bytes += n; m_jitter.push(h.seq, data, len); }
            else if (h.call == m_lastEnded) sendBye(h.call, Reason::Hangup);
            break;
        default: break;
    }
}

void Session::apply(Cmd c, double now) {
    switch (c) {
        case Cmd::Call:
            if (m_state != Call::Idle && m_state != Call::Ended) return;
            { std::random_device rd; do m_call = rd(); while (!m_call || m_call == m_lastEnded); }
            m_note.clear(); m_nextInvite = now; setState(Call::Outgoing);
            break;
        case Cmd::Accept:
            if (m_state != Call::Incoming) return;
            send(Type::Accept, nullptr, 0, m_call); startVoice(now);
            break;
        case Cmd::Decline:
            if (m_state != Call::Incoming) return;
            sendBye(m_call, Reason::Declined); finish("CALL DECLINED", now);
            break;
        case Cmd::Hangup:
            if (m_state != Call::Outgoing && m_state != Call::Active) return;
            sendBye(m_call, m_state == Call::Outgoing ? Reason::Cancelled : Reason::Hangup); finish("CALL ENDED", now);
            break;
    }
}

void Session::timers(double now) {
    if (m_peerIp && now >= m_nextHello) {
        if (!m_linked) { send(Type::Hello, m_cfg.name.data(), m_cfg.name.size()); m_nextHello = now + 0.4; }
        else { uint8_t t[4]; proto::put32(t, millis()); send(Type::Ping, t, 4); m_nextHello = now + 1.0; }
    }
    if (m_linked && now - m_lastHeard > PEER_TIMEOUT) {
        m_linked = false; m_rtt = -1;
        if (m_state == Call::Outgoing || m_state == Call::Incoming || m_state == Call::Active) { m_lastEnded = m_call; stopVoice(); }
        m_note = "LINK LOST"; setState(Call::Offline);
        if (m_cfg.peerIp.empty()) m_peerIp = 0;                        // group owner: the peer may return on a new port
    }
    if (m_state == Call::Outgoing) {
        if (now - m_stateSince > RING_TIMEOUT) { sendBye(m_call, Reason::NoAnswer); finish("NO ANSWER", now); }
        else if (now >= m_nextInvite) { send(Type::Invite, nullptr, 0, m_call); m_nextInvite = now + 0.4; }
    }
    if (m_state == Call::Incoming && now - m_lastInvite > 3) finish("MISSED CALL", now);
    if (m_state == Call::Ended && now - m_stateSince > ENDED_SHOW) setState(Call::Idle);
}

void Session::finish(const std::string& note, double now) {
    m_lastEnded = m_call; m_note = note;
    stopVoice(); setState(Call::Ended); m_stateSince = now;
}

void Session::setState(Call c) {
    if (c == m_state) return;
    m_state = c; m_stateSince = monotonic();
    if (m_hook) m_hook(c, m_peerName);
}

void Session::startVoice(double now) {
    m_jitter.reset(); m_seq = 0; m_bytes = 0; m_kbps = 0; m_rateSince = m_callStart = now; m_audioRetry = 0;
    int err = 0;
    m_enc = opus_encoder_create(RATE, 1, OPUS_APPLICATION_VOIP, &err);
    m_dec = opus_decoder_create(RATE, 1, &err);
    if (m_enc) {
        opus_encoder_ctl(m_enc, OPUS_SET_BITRATE(m_cfg.bitrate));
        opus_encoder_ctl(m_enc, OPUS_SET_SIGNAL(OPUS_SIGNAL_VOICE));
        opus_encoder_ctl(m_enc, OPUS_SET_INBAND_FEC(1));
        opus_encoder_ctl(m_enc, OPUS_SET_PACKET_LOSS_PERC(10));
    }
    setState(Call::Active);                                            // the hook switches the phone to call audio first
    m_audio = m_factory();
    if (!m_enc || !m_dec || !m_audio || !m_audio->start()) { sendBye(m_call, Reason::Hangup); finish("AUDIO UNAVAILABLE", now); }
}

void Session::stopVoice() {
    if (m_audio) { m_audio->stop(); m_audio.reset(); }
    if (m_enc) { opus_encoder_destroy(m_enc); m_enc = nullptr; }
    if (m_dec) { opus_decoder_destroy(m_dec); m_dec = nullptr; }
    m_mic = m_spk = 0;
}

void Session::pumpVoice(double now) {
    if (!m_audio) return;
    if (m_audio->broken() && now >= m_audioRetry) {                    // headset plugged in, route changed, ...
        m_audioRetry = now + 1; m_audio->stop(); m_audio->start();
    }
    int16_t pcm[FRAME];
    uint8_t out[400];
    for (int i = 0; i < 4 && m_audio->readFrame(pcm); ++i) {           // microphone -> network
        if (m_muted) std::fill(pcm, pcm + FRAME, int16_t(0));
        m_mic = level(pcm, FRAME);
        const int n = opus_encode(m_enc, pcm, FRAME, out, sizeof out);
        if (n <= 0) continue;
        const uint16_t seq = m_seq++;
        if (m_cfg.dropEvery && ++m_sentVoice % unsigned(m_cfg.dropEvery) == 0) continue;
        send(Type::Audio, out, size_t(n), m_call, seq);
        m_bytes += size_t(n) + proto::HEADER;
    }
    std::vector<uint8_t> data;
    for (int i = 0; i < 3 && m_audio->queuedOut() < FRAME + FRAME / 2; ++i) {   // network -> speaker, paced by the speaker
        int n = 0;
        switch (m_jitter.pop(data)) {
            case JitterBuffer::Kind::Frame:   n = opus_decode(m_dec, data.data(), int(data.size()), pcm, FRAME, 0); break;
            case JitterBuffer::Kind::Fec:     n = opus_decode(m_dec, data.data(), int(data.size()), pcm, FRAME, 1); break;
            case JitterBuffer::Kind::Conceal: n = opus_decode(m_dec, nullptr, 0, pcm, FRAME, 0); break;
            case JitterBuffer::Kind::Silence: break;
        }
        if (n != FRAME) std::fill(pcm, pcm + FRAME, int16_t(0));
        m_spk = level(pcm, FRAME);
        m_audio->write(pcm, FRAME);
    }
    if (now - m_rateSince >= 1) { m_kbps = float(double(m_bytes) * 8 / 1000 / (now - m_rateSince)); m_bytes = 0; m_rateSince = now; }
}

void Session::publish(double now) {
    Snapshot s;
    s.state = m_state; s.peer = m_peerName; s.note = m_note; s.rttMs = m_rtt; s.muted = m_muted;
    if (m_state == Call::Active) {
        s.seconds = now - m_callStart;
        s.bufferMs = m_jitter.depth() * 20;
        const uint32_t total = m_jitter.played;
        s.lossPct = total ? 100.0f * float(m_jitter.lost) / float(total) : 0;
        s.kbps = m_kbps; s.micLevel = m_mic; s.spkLevel = m_spk;
    }
    std::lock_guard<std::mutex> l(m_mutex);
    m_snap = std::move(s);
}

} // namespace oz
