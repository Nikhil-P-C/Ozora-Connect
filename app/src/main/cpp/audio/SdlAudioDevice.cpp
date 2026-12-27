// audio/SdlAudioDevice.cpp - desktop development build only (the phone uses AAudioDevice.cpp).
#include <SDL3/SDL.h>
#include "audio/AudioDevice.h"

namespace oz {
namespace {

class SdlAudio : public AudioDevice {
public:
    ~SdlAudio() override { stop(); }
    bool start() override {
        if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) return false;
        m_init = true;
        const SDL_AudioSpec spec{SDL_AUDIO_S16, 1, RATE};
        m_in = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_RECORDING, &spec, nullptr, nullptr);
        m_out = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
        if (!m_in || !m_out) { stop(); return false; }
        SDL_ResumeAudioStreamDevice(m_in); SDL_ResumeAudioStreamDevice(m_out);
        return true;
    }
    void stop() override {
        if (m_in) SDL_DestroyAudioStream(m_in);
        if (m_out) SDL_DestroyAudioStream(m_out);
        m_in = m_out = nullptr;
        if (m_init) { SDL_QuitSubSystem(SDL_INIT_AUDIO); m_init = false; }
    }
    bool readFrame(int16_t* out) override {
        const int bytes = FRAME * int(sizeof(int16_t));
        if (!m_in || SDL_GetAudioStreamAvailable(m_in) < bytes) return false;
        return SDL_GetAudioStreamData(m_in, out, bytes) == bytes;
    }
    size_t queuedOut() override { return m_out ? size_t(SDL_GetAudioStreamQueued(m_out)) / sizeof(int16_t) : 0; }
    void write(const int16_t* in, size_t n) override { if (m_out) SDL_PutAudioStreamData(m_out, in, int(n * sizeof(int16_t))); }
private:
    SDL_AudioStream *m_in = nullptr, *m_out = nullptr;
    bool m_init = false;
};

} // namespace

std::unique_ptr<AudioDevice> makeSystemAudio() { return std::make_unique<SdlAudio>(); }

} // namespace oz
