#include "ConnectApp.h"
#include <cstdio>
#include <random>
#include "audio/ToneAudio.h"
#include "platform/Platform.h"
#include "screens/Screens.h"

namespace om {

ConnectApp::ConnectApp(const fw::AppConfig& cfg, AppOptions o) : fw::App(cfg), painter(assets()), m_opts(std::move(o)) {}
ConnectApp::~ConnectApp() = default;

std::string ConnectApp::dataPath(const char* file) const {
    char* dir = SDL_GetPrefPath("Ozora", "Connect");
    std::string p = dir ? std::string(dir) + file : "";
    SDL_free(dir);
    return p;
}
void ConnectApp::savePrefs() {
    const std::string s = std::to_string(prefs.speaker ? 1 : 0) + " " + std::to_string(prefs.quality) + " " + std::to_string(prefs.range ? 1 : 0);
    SDL_SaveFile(dataPath("prefs.txt").c_str(), s.data(), s.size());
}
void ConnectApp::setSpeaker(bool on) { prefs.speaker = on; platform::setSpeaker(on); savePrefs(); }
void ConnectApp::unlink() { session->stop(); link->disconnect(); }

// replace whatever is open (settings may be on top) with one screen
void ConnectApp::show(std::unique_ptr<fw::State> screen) {
    for (size_t i = stateCount(); i > 0; --i) popState();
    pushState(std::move(screen));
}

void ConnectApp::applyChatUpdate(oz::ChatItem item) {
    for (size_t i = chatHistory.size(); i-- > 0;) {
        oz::ChatItem& h = chatHistory[i];
        if (h.kind == item.kind && h.id == item.id && h.mine == item.mine) {
            if (item.delivered) h.delivered = true;
            if (item.failed) h.failed = true;
            return;                                       // an update to a bubble already shown, not a new one
        }
    }
    if (item.mine && (item.delivered || item.failed) && item.text.empty() && item.image.empty()) return;  // its bubble is gone; drop quietly
    if (!item.mine) {
        if (!chatOpen) ++chatUnread;
        if (item.kind == oz::ChatItem::Kind::Image && !item.image.empty()) {
            const std::string dir = picturesDir();
            SDL_CreateDirectory(dir.c_str());
            char name[96]; std::snprintf(name, sizeof name, "/received_%u_%lld.jpg", unsigned(item.id), (long long)(item.time * 1000));
            SDL_SaveFile((dir + name).c_str(), item.image.data(), item.image.size());
        }
    }
    chatHistory.push_back(std::move(item));
}

Contact ConnectApp::linkedContact(const oz::Snapshot& s, int& index) {
    Contact c{s.peerId, "", s.peer, ""};
    const auto peers = link->peers();
    for (const Peer& p : peers) if (p.joined) c.address = p.id;
    if (c.address.empty()) for (const Peer& p : peers) if (p.name == s.peer) c.address = p.id;
    index = contacts.find(c.id, c.address, c.radio);
    if (index >= 0) c.name = contacts.all()[size_t(index)].name;
    return c;
}

void ConnectApp::onStart() {
#ifndef __ANDROID__
    if (const char* base = SDL_GetBasePath()) assets().setRoot(std::string(base) + "assets/");
#endif
    size_t n = 0;
    if (char* data = static_cast<char*>(SDL_LoadFile(dataPath("prefs.txt").c_str(), &n))) {
        int sp = 0, q = 1, rg = 1;
        if (std::sscanf(data, "%d %d %d", &sp, &q, &rg) >= 2) { prefs.speaker = sp != 0; prefs.quality = clampi(q, 0, 2); prefs.range = rg != 0; }
        SDL_free(data);
    }
    contacts.load(dataPath("contacts.txt"));
    if (char* data = static_cast<char*>(SDL_LoadFile(dataPath("id.txt").c_str(), &n))) { m_id = trim(std::string(data, n)); SDL_free(data); }
    if (m_id.empty()) {
        std::random_device rd; char hexId[20];
        std::snprintf(hexId, sizeof hexId, "%08x%08x", unsigned(rd()), unsigned(rd()));
        m_id = hexId; SDL_SaveFile(dataPath("id.txt").c_str(), m_id.data(), m_id.size());
    }
    link = makeLink(m_opts.devName);
    oz::AudioFactory audio = oz::makeSystemAudio;
    if (m_opts.fakeAudio) audio = [] { return std::make_unique<oz::ToneAudio>(); };
    session = std::make_unique<oz::Session>(audio, [this](oz::Call state, const std::string& peer, const std::string& peerId) {
        platform::onCallState(state, contacts.nameFor(peerId, peer));      // session thread; Contacts locks itself
    });
    platform::setSession(session.get());                                  // lets Android's async photo-picker/share callback reach the session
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
        } else if (cmd.rfind("type ", 0) == 0) {
            SDL_Event e{}; e.type = SDL_EVENT_TEXT_INPUT; e.text.text = cmd.c_str() + 5; SDL_PushEvent(&e);
        } else if (cmd == "erase") {
            SDL_Event e{}; e.type = SDL_EVENT_KEY_DOWN; e.key.key = SDLK_BACKSPACE; e.key.down = true; SDL_PushEvent(&e);
        } else if (cmd.rfind("drop ", 0) == 0 && session) {           // automation: feed a file to sendImage() without a real file-picker dialog
            size_t n2 = 0;
            if (void* d = SDL_LoadFile(cmd.c_str() + 5, &n2)) {
                session->sendImage(std::vector<uint8_t>(static_cast<uint8_t*>(d), static_cast<uint8_t*>(d) + n2));
                SDL_free(d);
            }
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
    if (session) for (oz::ChatItem& item : session->drainChat()) applyChatUpdate(std::move(item));

    const LinkState ls = link->state();
    if (ls.connected && !m_linked) {                              // the radios are joined: open the voice channel
        oz::SessionConfig c = link->sessionConfig();
        c.bitrate = bitrate(prefs.quality);
        c.id = m_id;
        if (session->start(c)) {
            m_linked = true;
            platform::onLink(true); platform::setSpeaker(prefs.speaker);
            m_refreshContact = true;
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
    if (m_linked && m_refreshContact) {                           // remember a saved phone's latest address and name
        const oz::Snapshot s = session->snapshot();
        if (!s.peerId.empty()) {
            int i = -1; Contact c = linkedContact(s, i);
            if (i >= 0) { c.name.clear(); contacts.put(i, c); }
            if (!m_chatPeerId.empty() && m_chatPeerId != s.peerId) { chatHistory.clear(); chatUnread = 0; }
            m_chatPeerId = s.peerId;
            m_refreshContact = false;
        }
    }
    runScript();
}

bool ConnectApp::onEvent(SDL_Event& e) {
    if (e.type == SDL_EVENT_DID_ENTER_FOREGROUND && !m_linked) link->scan();
    return false;
}

} // namespace om
