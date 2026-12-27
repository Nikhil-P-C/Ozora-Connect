// audio/AAudioDevice.cpp - Android: native AAudio streams with real-time callbacks.
// The voice-communication preset asks the phone for its echo canceller and noise suppressor.
#include <aaudio/AAudio.h>
#include <android/log.h>
#include <atomic>
#include <cstring>
#include "audio/AudioDevice.h"
#include "audio/Ring.h"

namespace oz {
namespace {

class AAudioDeviceImpl : public AudioDevice {
public:
    ~AAudioDeviceImpl() override { stop(); }
    bool start() override {
        m_broken = false; m_mic.clear(); m_spk.clear();
        m_in = open(AAUDIO_DIRECTION_INPUT); m_out = open(AAUDIO_DIRECTION_OUTPUT);
        if (!m_in || !m_out || AAudioStream_requestStart(m_in) != AAUDIO_OK || AAudioStream_requestStart(m_out) != AAUDIO_OK) { stop(); return false; }
        return true;
    }
    void stop() override {
        close(m_in); close(m_out);
    }
    bool readFrame(int16_t* out) override {
        if (m_mic.size() > FRAME * 5) m_mic.skip(m_mic.size() - FRAME * 2);     // stale speech is worse than a gap
        if (m_mic.size() < FRAME) return false;
        m_mic.read(out, FRAME);
        return true;
    }
    size_t queuedOut() override { return m_spk.size(); }
    void write(const int16_t* in, size_t n) override { m_spk.write(in, n); }
    bool broken() override { return m_broken; }

private:
    AAudioStream* open(aaudio_direction_t dir) {
        AAudioStreamBuilder* b = nullptr;
        if (AAudio_createStreamBuilder(&b) != AAUDIO_OK) return nullptr;
        AAudioStreamBuilder_setDirection(b, dir);
        AAudioStreamBuilder_setSampleRate(b, RATE);
        AAudioStreamBuilder_setChannelCount(b, 1);
        AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_I16);
        AAudioStreamBuilder_setSharingMode(b, AAUDIO_SHARING_MODE_SHARED);
        AAudioStreamBuilder_setPerformanceMode(b, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
        if (dir == AAUDIO_DIRECTION_INPUT) AAudioStreamBuilder_setInputPreset(b, AAUDIO_INPUT_PRESET_VOICE_COMMUNICATION);
        else {
            AAudioStreamBuilder_setUsage(b, AAUDIO_USAGE_VOICE_COMMUNICATION);
            AAudioStreamBuilder_setContentType(b, AAUDIO_CONTENT_TYPE_SPEECH);
        }
        AAudioStreamBuilder_setDataCallback(b, &AAudioDeviceImpl::onData, this);
        AAudioStreamBuilder_setErrorCallback(b, &AAudioDeviceImpl::onError, this);
        AAudioStream* s = nullptr;
        const aaudio_result_t r = AAudioStreamBuilder_openStream(b, &s);
        AAudioStreamBuilder_delete(b);
        if (r != AAUDIO_OK) { __android_log_print(ANDROID_LOG_ERROR, "OzoraConnect", "audio open: %s", AAudio_convertResultToText(r)); return nullptr; }
        if (AAudioStream_getSampleRate(s) != RATE || AAudioStream_getChannelCount(s) != 1 || AAudioStream_getFormat(s) != AAUDIO_FORMAT_PCM_I16) { AAudioStream_close(s); return nullptr; }
        return s;
    }
    static void close(AAudioStream*& s) { if (s) { AAudioStream_requestStop(s); AAudioStream_close(s); s = nullptr; } }
    static aaudio_data_callback_result_t onData(AAudioStream* s, void* user, void* data, int32_t frames) {
        auto* self = static_cast<AAudioDeviceImpl*>(user);
        auto* pcm = static_cast<int16_t*>(data);
        if (AAudioStream_getDirection(s) == AAUDIO_DIRECTION_INPUT) self->m_mic.write(pcm, size_t(frames));
        else {
            const size_t got = self->m_spk.read(pcm, size_t(frames));
            std::memset(pcm + got, 0, (size_t(frames) - got) * sizeof(int16_t));
        }
        return AAUDIO_CALLBACK_RESULT_CONTINUE;
    }
    static void onError(AAudioStream*, void* user, aaudio_result_t) { static_cast<AAudioDeviceImpl*>(user)->m_broken = true; }

    AAudioStream *m_in = nullptr, *m_out = nullptr;
    Ring<16384> m_mic, m_spk;
    std::atomic<bool> m_broken{false};
};

} // namespace

std::unique_ptr<AudioDevice> makeSystemAudio() { return std::make_unique<AAudioDeviceImpl>(); }

} // namespace oz
