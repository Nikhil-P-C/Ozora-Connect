#include "ConnectApp.h"
#include <cstdio>
#include "audio/ToneAudio.h"
#include "platform/Platform.h"
#include "screens/Screens.h"

namespace om {

ConnectApp::ConnectApp(const fw::AppConfig& cfg, AppOptions o) : fw::App(cfg), painter(assets()), m_opts(std::move(o)) {}
ConnectApp::~ConnectApp() = default;

std::string ConnectApp::prefsPath() const {
    char* dir = SDL_GetPrefPath("Ozora", "Connect");
    std::string p = dir ? std::string(dir) + "prefs.txt" : "";
    SDL_free(dir);
    return p;
}
void ConnectApp::savePrefs() {
    const std::string s = std::to_string(prefs.speaker ? 1 : 0) + " " + std::to_string(prefs.quality);
    SDL_SaveFile(prefsPath().c_str(), s.data(), s.size());
}
void ConnectApp::setSpeaker(bool on) { prefs.speaker = on; platform::setSpeaker(on); savePrefs(); }
void ConnectApp::unlink() { session->stop(); link->disconnect(); }

// replace whatever is open (settings may be on top) with one screen
void ConnectApp::show(std::unique_ptr<fw::State> screen) {
    for (size_t i = stateCount(); i > 0; --i) popState();
    pushState(std::move(screen));
}

void ConnectApp::onStart() {
#ifndef __ANDROID__
    if (const char* base = SDL_GetBasePath()) assets().setRoot(std::string(base) + "assets/");
#endif
    size_t n = 0;
    if (char* data = static_cast<char*>(SDL_LoadFile(prefsPath().c_str(), &n))) {
        int sp = 0, q = 1;
        if (std::sscanf(data, "%d %d", &sp, &q) == 2) { prefs.speaker = sp != 0; prefs.quality = clampi(q, 0, 2); }
        SDL_free(data);
    }
    link = makeLink(m_opts.devName);
    oz::AudioFactory audio = oz::makeSystemAudio;
    if (m_opts.fakeAudio) audio = [] { return std::make_unique<oz::ToneAudio>(); };
    session = std::make_unique<oz::Session>(audio, platform::onCallState);
    link->scan();
    pushState(std::make_unique<RadarState>(*this));

    if (!m_opts.script.empty())
        if (char* d = static_cast<char*>(SDL_LoadFile(m_opts.script.c_str(), &n))) {
            for (const std::string& line : split(std::string(d, n), '\n')) {
                int frame = 0; char rest[128] = {0};
                if (std::sscanf(line.c_str(), "%d %127[^\n]", &frame, rest) == 2) m_script.push_back({frame, rest});
            }
            SDL_free(d);
        }
}

void ConnectApp::onShutdown() { if (session) session->stop(); if (link) link->disconnect(); platform::onLink(false); }

// automation for tests and screenshots:  "<frame> tap X Y" (dp) | "<frame> shot NAME" | "<frame> quit"
void ConnectApp::runScript() {
    for (auto& [frame, cmd] : m_script) {
        if (frame != frameCount()) continue;
        float x = 0, y = 0; char name[64] = {0};
        if (std::sscanf(cmd.c_str(), "tap %f %f", &x, &y) == 2) {
            SDL_Event e{}; e.type = SDL_EVENT_MOUSE_BUTTON_DOWN; e.button.button = SDL_BUTTON_LEFT; e.button.which = 1;
            e.button.x = x * painter.scale(); e.button.y = y * painter.scale(); e.button.down = true;
            SDL_PushEvent(&e); e.type = SDL_EVENT_MOUSE_BUTTON_UP; e.button.down = false; SDL_PushEvent(&e);
        } else if (std::sscanf(cmd.c_str(), "shot %63s", name) == 1) {
            pushOverlay(std::make_unique<ShotOverlay>(*this, m_opts.shotDir + "/" + name + ".bmp"));
        } else if (cmd == "quit") quit();
    }
}

void ConnectApp::onFrameBegin(float dt) {
    time += dt;
    int pw = 0, ph = 0; SDL_GetRenderOutputSize(renderer(), &pw, &ph);
    float scale = m_opts.scale > 0 ? m_opts.scale : std::max(1.0f, SDL_GetWindowDisplayScale(window()));
    fw::Settings::get().logicalW = pw; fw::Settings::get().logicalH = ph;
    painter.beginFrame(renderer(), scale, pw, ph);
    view.w = pw / scale; view.h = ph / scale;
    view.safeT = view.safeB = view.safeL = view.safeR = 0;
    SDL_Rect sa{}; int ww = 0, wh = 0; SDL_GetWindowSize(window(), &ww, &wh);
    if (m_opts.scale <= 0 && SDL_GetWindowSafeArea(window(), &sa) && sa.w > 0 && ww > 0) {
        const float k = float(pw) / ww / scale;
        view.safeL = sa.x * k; view.safeT = sa.y * k; view.safeR = (ww - sa.x - sa.w) * k; view.safeB = (wh - sa.y - sa.h) * k;
    }
    look.update(dt);
    link->update(dt);

    const LinkState ls = link->state();
    if (ls.connected && !m_linked) {                              // the radios are joined: open the voice channel
        oz::SessionConfig c = link->sessionConfig();
        c.bitrate = bitrate(prefs.quality);
        if (session->start(c)) {
            m_linked = true;
            platform::onLink(true); platform::setSpeaker(prefs.speaker);
            show(std::make_unique<LinkScreen>(*this));
        } else link->disconnect();
    } else if (!ls.connected && m_linked) {
        m_linked = false; session->stop(); platform::onLink(false);
        show(std::make_unique<RadarState>(*this));
        link->scan();
    }
    if (!m_linked && ls.ready && !ls.connecting) {                // Android discovery times out: keep it alive
        if ((m_rescan += dt) > 20) { m_rescan = 0; link->scan(); }
    }
    runScript();
}

bool ConnectApp::onEvent(SDL_Event& e) {
    if (e.type == SDL_EVENT_DID_ENTER_FOREGROUND && !m_linked) link->scan();
    return false;
}

} // namespace om
