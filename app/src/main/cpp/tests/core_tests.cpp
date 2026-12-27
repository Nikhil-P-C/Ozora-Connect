// Core tests: wire format, jitter buffer, and two real Sessions calling each other over UDP on this machine.
#include <cstdio>
#include <thread>
#include "audio/ToneAudio.h"
#include "net/Session.h"

using namespace oz;
static int fails = 0, checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++fails; std::printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

static bool waitFor(const std::function<bool()>& f, double secs = 5) {
    for (int i = 0; i < int(secs * 100); ++i) { if (f()) return true; std::this_thread::sleep_for(std::chrono::milliseconds(10)); }
    return false;
}
static void sleepMs(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

int main() {
    {   // wire format
        uint8_t b[proto::MAX_PACKET]; proto::Header h{};
        const size_t n = proto::encode(b, {proto::Type::Audio, 65535, 0xDEADBEEF}, "abc", 3);
        CHECK(n == proto::HEADER + 3); CHECK(proto::decode(b, n, h)); CHECK(h.seq == 65535 && h.call == 0xDEADBEEF);
        CHECK(!proto::decode(b, 5, h)); b[0] ^= 1; CHECK(!proto::decode(b, n, h));
    }
    {   // jitter buffer: reorder, loss with FEC, counter wrap, late packets
        JitterBuffer j; j.reset(); std::vector<uint8_t> d;
        auto push = [&](uint16_t s) { const uint8_t v = uint8_t(s); j.push(s, &v, 1); };
        CHECK(j.pop(d) == JitterBuffer::Kind::Silence);
        push(65534); push(0); push(65535);
        CHECK(j.pop(d) == JitterBuffer::Kind::Frame && d[0] == 254);
        CHECK(j.pop(d) == JitterBuffer::Kind::Frame && d[0] == 255);
        CHECK(j.pop(d) == JitterBuffer::Kind::Frame && d[0] == 0);
        push(2); CHECK(j.pop(d) == JitterBuffer::Kind::Fec && d[0] == 2); CHECK(j.lost == 1);
        CHECK(j.pop(d) == JitterBuffer::Kind::Frame && d[0] == 2);
        push(1); CHECK(j.depth() == 0);
        CHECK(j.pop(d) == JitterBuffer::Kind::Conceal);
        for (uint16_t s = 3; s < 40; ++s) push(s);
        j.pop(d); CHECK(j.depth() <= j.target() + 3);
    }
    // two phones: A is the group owner (waits), B knows A's address
    ToneStats heardA, heardB;
    Session a([&] { return std::make_unique<ToneAudio>(&heardA); }), b([&] { return std::make_unique<ToneAudio>(&heardB); });
    SessionConfig ca; ca.localPort = 47301; ca.name = "PHONE A";
    SessionConfig cb; cb.localPort = 47302; cb.peerIp = "127.0.0.1"; cb.peerPort = 47301; cb.name = "PHONE B"; cb.dropEvery = 10;
    CHECK(a.start(ca)); CHECK(b.start(cb));
    auto both = [&](Call x, Call y) { return waitFor([&] { return a.snapshot().state == x && b.snapshot().state == y; }); };
    CHECK(both(Call::Idle, Call::Idle));
    CHECK(a.snapshot().peer == "PHONE B"); CHECK(b.snapshot().peer == "PHONE A");

    b.call(); CHECK(both(Call::Incoming, Call::Outgoing));
    CHECK(heardA.frames == 0 && heardB.frames == 0);                   // no audio before the call is answered
    a.accept(); CHECK(both(Call::Active, Call::Active));
    sleepMs(2000);
    std::printf("A heard %ld/%ld loud frames, B heard %ld/%ld\n", heardA.loudFrames.load(), heardA.frames.load(), heardB.loudFrames.load(), heardB.frames.load());
    CHECK(heardA.loudFrames > 70); CHECK(heardB.loudFrames > 70);      // full duplex: both directions, despite 10% loss
    const Snapshot s = a.snapshot();
    std::printf("rtt %d ms, loss %.1f%%, %.1f kbps, buffer %d ms\n", s.rttMs, s.lossPct, s.kbps, s.bufferMs);
    CHECK(s.lossPct > 4 && s.lossPct < 20); CHECK(s.kbps > 10); CHECK(s.rttMs >= 0);

    a.setMuted(true); sleepMs(500);
    const long before = heardB.loudFrames; sleepMs(600); CHECK(heardB.loudFrames - before < 3);
    a.hangup(); CHECK(both(Call::Ended, Call::Ended));
    CHECK(both(Call::Idle, Call::Idle));

    a.call(); CHECK(both(Call::Outgoing, Call::Incoming));
    b.decline(); CHECK(waitFor([&] { return a.snapshot().note == "CALL DECLINED"; }));
    CHECK(both(Call::Idle, Call::Idle));

    a.call(); b.call();                                                // both press CALL at once
    CHECK(waitFor([&] { auto x = a.snapshot().state, y = b.snapshot().state; return (x == Call::Active && y == Call::Active) || x == Call::Incoming || y == Call::Incoming; }));
    if (a.snapshot().state == Call::Incoming) a.accept();
    if (b.snapshot().state == Call::Incoming) b.accept();
    CHECK(both(Call::Active, Call::Active));

    b.stop();                                                          // the other phone leaves mid-call
    CHECK(waitFor([&] { return a.snapshot().state != Call::Active; }));
    a.stop();
    std::printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
