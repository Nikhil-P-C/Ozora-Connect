// net/Session.h - everything that happens over an established link: presence, ringing, the call and the voice.
// One thread owns the socket, the codec and the audio device. The UI only sends commands and reads snapshots,
// so a call keeps running while the app is in the background.
#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "audio/AudioDevice.h"
#include "audio/JitterBuffer.h"
#include "net/Protocol.h"

struct OpusEncoder;
struct OpusDecoder;

namespace oz {

constexpr uint16_t PORT = 47128;

enum class Call { Offline, Idle, Outgoing, Incoming, Active, Ended };

struct Snapshot {
    Call state = Call::Offline;
    std::string peer;                       // the other phone's name
    std::string note;                       // why the last call ended / what went wrong
    double seconds = 0;                     // call duration
    int rttMs = -1, bufferMs = 0;
    float lossPct = 0, kbps = 0;
    float micLevel = 0, spkLevel = 0;       // 0..1
    bool muted = false;
};

struct SessionConfig {
    uint16_t localPort = PORT;
    std::string peerIp;                     // empty: wait for the peer to say hello (Wi-Fi Direct group owner)
    uint16_t peerPort = PORT;
    std::string name = "OZORA";
    int bitrate = 24000;
    int dropEvery = 0;                      // tests: discard every Nth voice packet
};

class Session {
public:
    using StateHook = std::function<void(Call, const std::string& peer)>;   // runs on the session thread
    explicit Session(AudioFactory audio, StateHook hook = {});
    ~Session();

    bool start(const SessionConfig& cfg);
    void stop();                            // hangs up and closes the socket
    bool running() const { return m_run; }

    void call()    { command(Cmd::Call); }
    void accept()  { command(Cmd::Accept); }
    void decline() { command(Cmd::Decline); }
    void hangup()  { command(Cmd::Hangup); }
    void setMuted(bool m) { m_muted = m; }

    Snapshot snapshot() const;

private:
    enum class Cmd { Call, Accept, Decline, Hangup };
    void command(Cmd c);
    void loop();
    void handle(const uint8_t* p, size_t n, uint32_t ip, uint16_t port, double now);
    void apply(Cmd c, double now);
    void timers(double now);
    void send(proto::Type t, const void* data = nullptr, size_t n = 0, uint32_t call = 0, uint16_t seq = 0);
    void sendBye(uint32_t call, proto::Reason r);
    void startVoice(double now);
    void stopVoice();
    void pumpVoice(double now);
    void finish(const std::string& note, double now);
    void setState(Call c);
    void publish(double now);

    AudioFactory m_factory;
    StateHook m_hook;
    SessionConfig m_cfg;
    std::thread m_thread;
    std::atomic<bool> m_run{false}, m_muted{false};

    mutable std::mutex m_mutex;             // guards m_snap and m_cmds
    Snapshot m_snap;
    std::vector<Cmd> m_cmds;

    // ---- session thread only ----
    int m_sock = -1;
    uint32_t m_peerIp = 0;                  // network order; 0 = not known yet
    uint16_t m_peerPort = 0;
    bool m_linked = false;
    Call m_state = Call::Offline;
    std::string m_peerName, m_note;
    uint32_t m_call = 0, m_lastEnded = 0;
    double m_lastHeard = 0, m_nextHello = 0, m_nextInvite = 0, m_stateSince = 0, m_lastInvite = 0, m_callStart = 0;
    int m_rtt = -1;

    std::unique_ptr<AudioDevice> m_audio;
    OpusEncoder* m_enc = nullptr;
    OpusDecoder* m_dec = nullptr;
    JitterBuffer m_jitter;
    uint16_t m_seq = 0;
    float m_mic = 0, m_spk = 0, m_kbps = 0;
    size_t m_bytes = 0;
    double m_rateSince = 0, m_audioRetry = 0;
    unsigned m_sentVoice = 0;
};

} // namespace oz
