// audio/AudioDevice.h - microphone and speaker as plain sample queues: 48 kHz, mono, 16-bit.
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>

namespace oz {

constexpr int RATE = 48000;
constexpr int FRAME = RATE / 50;                     // 20 ms

class AudioDevice {
public:
    virtual ~AudioDevice() = default;
    virtual bool start() = 0;                        // opens mic + speaker
    virtual void stop() = 0;
    virtual bool readFrame(int16_t* out) = 0;        // one FRAME from the mic, false if not ready
    virtual size_t queuedOut() = 0;                  // samples waiting to be played
    virtual void write(const int16_t* in, size_t n) = 0;
    virtual bool broken() { return false; }          // route changed / stream died: caller restarts
};

using AudioFactory = std::function<std::unique_ptr<AudioDevice>()>;
std::unique_ptr<AudioDevice> makeSystemAudio();      // AAudio on Android, SDL on desktop

} // namespace oz
