// ConnectApp.h - the application object (fw::App subclass): painter, look, radio link, call session and settings.
#pragma once
#include <memory>
#include <string>
#include "audio/AudioDevice.h"
#include "core/Contacts.h"
#include "fw/core/App.h"
#include "link/Link.h"
#include "net/Session.h"
#include "ui/Gui.h"
#include "ui/Look.h"
#include "ui/Painter.h"

namespace om {

struct Prefs { bool speaker = false; int quality = 1; bool range = true; };       // quality: 0 low data, 1 balanced, 2 clear

struct View {
    float w = 0, h = 0, safeT = 0, safeB = 0, safeL = 0, safeR = 0;
    float gutter() const { return w < 480 ? 16.0f : 24.0f; }
    float colW() const { return std::min(w - safeL - safeR - 2 * gutter(), 560.0f); }
    float colX() const { return safeL + (w - safeL - safeR - colW()) * 0.5f; }
};

struct AppOptions {
    std::string devName, shotDir = ".";
    bool fakeAudio = false;                 // tone instead of a real mic (tests)
    float scale = 0;
    std::string script;                     // automation: "frame command args" lines, see ConnectApp.cpp
};

class ConnectApp : public fw::App {
public:
    ConnectApp(const fw::AppConfig& cfg, AppOptions opts);
    ~ConnectApp() override;

    Painter painter;
    Look look;
    View view;
    std::unique_ptr<Link> link;
    std::unique_ptr<oz::Session> session;
    Prefs prefs;
    Contacts contacts;
    float time = 0;

    // The whole chat/picture history for as long as the app has been open (not saved to disk yet). A "sending..."
    // bubble is replaced in place once delivered or given up on - see applyChatUpdate(). `chatOpen` tells the app
    // not to count unread while the chat screen is the one on top.
    std::vector<oz::ChatItem> chatHistory;
    size_t chatUnread = 0;
    bool chatOpen = false;

    static int bitrate(int quality) { return quality == 0 ? 12000 : quality == 2 ? 40000 : 24000; }
    void savePrefs();
    void setSpeaker(bool on);
    void unlink();
    // the linked phone as something that can be saved; `index` is its contact or -1
    Contact linkedContact(const oz::Snapshot& s, int& index);
    std::string picturesDir() const { return dataPath("Pictures"); }   // where a received picture is saved as a file

protected:
    void onStart() override;
    void onShutdown() override;
    void onFrameBegin(float dt) override;
    bool onEvent(SDL_Event& e) override;

private:
    void runScript();
    void show(std::unique_ptr<fw::State> screen);
    void applyChatUpdate(oz::ChatItem item);
    std::string dataPath(const char* file) const;
    std::string m_id, m_chatPeerId;
    AppOptions m_opts;
    bool m_linked = false, m_refreshContact = false;
    float m_rescan = 0;
    std::vector<std::pair<int, std::string>> m_script;
};

} // namespace om
