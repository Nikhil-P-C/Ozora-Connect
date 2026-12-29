// Core tests: wire format, jitter buffer, and two real Sessions calling each other over UDP on this machine.
#include <algorithm>
#include <cstdio>
#include <thread>
#include "audio/ToneAudio.h"
#include "net/Session.h"
#include "image/stb/stb_image_write.h"       // declarations only; Image.cpp (linked in) provides the implementation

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
    SessionConfig ca; ca.localPort = 47301; ca.name = "PHONE A"; ca.id = "aaaa1111";
    SessionConfig cb; cb.localPort = 47302; cb.peerIp = "127.0.0.1"; cb.peerPort = 47301; cb.name = "PHONE B"; cb.id = "bbbb2222"; cb.dropEvery = 10;
    CHECK(a.start(ca)); CHECK(b.start(cb));
    auto both = [&](Call x, Call y) { return waitFor([&] { return a.snapshot().state == x && b.snapshot().state == y; }); };
    CHECK(both(Call::Idle, Call::Idle));
    CHECK(a.snapshot().peer == "PHONE B"); CHECK(b.snapshot().peer == "PHONE A");
    CHECK(a.snapshot().peerId == "bbbb2222"); CHECK(b.snapshot().peerId == "aaaa1111");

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

    {   // chat + images: reliable delivery over a lossy link (drop every 3rd reliable packet each way)
        ToneStats h1, h2;
        Session x([&] { return std::make_unique<ToneAudio>(&h1); }), y([&] { return std::make_unique<ToneAudio>(&h2); });
        SessionConfig cx; cx.localPort = 47303; cx.name = "PHONE X"; cx.id = "xxxx3333"; cx.dropReliableEvery = 3;
        SessionConfig cy; cy.localPort = 47304; cy.peerIp = "127.0.0.1"; cy.peerPort = 47303; cy.name = "PHONE Y"; cy.id = "yyyy4444"; cy.dropReliableEvery = 3;
        CHECK(x.start(cx)); CHECK(y.start(cy));
        CHECK(waitFor([&] { return x.snapshot().state == Call::Idle && y.snapshot().state == Call::Idle; }));

        x.sendChat("hello from X");
        auto drainInto = [](Session& s, std::vector<ChatItem>& all) { for (auto& it : s.drainChat()) all.push_back(it); };
        std::vector<ChatItem> yChat, xChat;
        CHECK(waitFor([&] {
            drainInto(y, yChat); drainInto(x, xChat);
            return std::any_of(yChat.begin(), yChat.end(), [](const ChatItem& i) { return !i.mine && i.text == "hello from X"; });
        }, 10));
        // the delivery ack still has to travel back to X after Y received the message, so wait for it separately
        CHECK(waitFor([&] {
            drainInto(x, xChat);
            return std::any_of(xChat.begin(), xChat.end(), [](const ChatItem& i) { return i.mine && i.kind == ChatItem::Kind::Text && i.delivered && !i.failed; });
        }, 10));

        // A real, decodable 40x40 RGBA checkerboard, PNG-encoded in memory: sendImage() re-decodes and
        // re-encodes it as a JPEG internally (image::compressForSend), so the payload must be a valid image.
        constexpr int IW = 40, IH = 40;
        std::vector<uint8_t> pixels(size_t(IW) * IH * 4);
        for (int yy = 0; yy < IH; ++yy) for (int xx = 0; xx < IW; ++xx) {
            uint8_t* px = &pixels[(size_t(yy) * IW + xx) * 4];
            const uint8_t v = ((xx / 5) + (yy / 5)) % 2 ? 230 : 20;
            px[0] = v; px[1] = uint8_t(xx * 6); px[2] = uint8_t(yy * 6); px[3] = 255;
        }
        std::vector<uint8_t> png;
        stbi_write_png_to_func([](void* ctx, void* data, int size) {
            auto* out = static_cast<std::vector<uint8_t>*>(ctx);
            const auto* p = static_cast<const uint8_t*>(data);
            out->insert(out->end(), p, p + size);
        }, &png, IW, IH, 4, pixels.data(), IW * 4);
        CHECK(!png.empty());
        y.sendImage(png);
        std::vector<ChatItem> xChat2, yChat2;
        CHECK(waitFor([&] {
            drainInto(x, xChat2); drainInto(y, yChat2);
            return std::any_of(xChat2.begin(), xChat2.end(), [](const ChatItem& i) { return !i.mine && i.kind == ChatItem::Kind::Image && i.delivered; });
        }, 20));
        auto img = std::find_if(xChat2.begin(), xChat2.end(), [](const ChatItem& i) { return !i.mine && i.kind == ChatItem::Kind::Image; });
        CHECK(img != xChat2.end());
        if (img != xChat2.end()) CHECK(img->image.size() > 100);          // re-encoded/compressed bytes arrived, non-trivial size

        x.stop(); y.stop();
    }
    std::printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
