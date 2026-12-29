// net/Protocol.h - the wire format. One UDP socket carries both call control and voice.
//
//   0  u32  magic "OZC1"
//   4  u8   type
//   5  u8   reserved
//   6  u16  sequence (voice frames)
//   8  u32  call id
//   12 ...  payload (name / Opus frame / ping timestamp / end reason)
// All integers are little-endian and written byte by byte, so no struct padding or alignment is involved.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace oz::proto {

constexpr uint32_t MAGIC = 0x31435A4Fu;            // "OZC1"
constexpr size_t HEADER = 12;
constexpr size_t MAX_PACKET = 1400;                // stays under one Wi-Fi frame

enum class Type : uint8_t { Hello = 1, HelloAck, Ping, Pong, Invite, Accept, Bye, Audio, Chat, ImgMeta, ImgData, Ack };
enum class Reason : uint8_t { Hangup = 0, Declined, Busy, NoAnswer, Cancelled };

constexpr size_t MAX_CHAT_BYTES = 480;             // one bubble; longer text is sent as more than one message
constexpr size_t IMG_CHUNK = MAX_PACKET - HEADER - 4;   // ImgData payload after its 4-byte image id
constexpr size_t MAX_IMAGE_BYTES = 6 * 1024 * 1024;     // refuses a declared size above this (defends the receiver)
constexpr int MAX_INFLIGHT_IMAGES = 4;

struct Header { Type type; uint16_t seq; uint32_t call; };

inline void put16(uint8_t* p, uint16_t v) { p[0] = uint8_t(v); p[1] = uint8_t(v >> 8); }
inline void put32(uint8_t* p, uint32_t v) { put16(p, uint16_t(v)); put16(p + 2, uint16_t(v >> 16)); }
inline uint16_t get16(const uint8_t* p) { return uint16_t(p[0] | (p[1] << 8)); }
inline uint32_t get32(const uint8_t* p) { return uint32_t(get16(p)) | (uint32_t(get16(p + 2)) << 16); }

inline size_t encode(uint8_t* out, const Header& h, const void* payload, size_t n) {
    if (n > MAX_PACKET - HEADER) n = MAX_PACKET - HEADER;
    put32(out, MAGIC); out[4] = uint8_t(h.type); out[5] = 0; put16(out + 6, h.seq); put32(out + 8, h.call);
    if (n) std::memcpy(out + HEADER, payload, n);
    return HEADER + n;
}
inline bool decode(const uint8_t* in, size_t len, Header& h) {
    if (len < HEADER || len > MAX_PACKET || get32(in) != MAGIC) return false;
    if (in[4] < uint8_t(Type::Hello) || in[4] > uint8_t(Type::Ack)) return false;
    h.type = Type(in[4]); h.seq = get16(in + 6); h.call = get32(in + 8);
    return true;
}

} // namespace oz::proto
