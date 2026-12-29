// screens/Screens.h - the three screens: radar (find), link (ring / talk) and settings.
#pragma once
#include <string>
#include <unordered_map>
#include <vector>
#include "ConnectApp.h"

namespace om {

class Screen : public fw::State {
public:
    explicit Screen(ConnectApp& a) : app(a), gui(a.painter) {}
    bool handleEvents(SDL_Event& e) override;
    void update(float dt) override;
    void render(SDL_Renderer*) override;
protected:
    virtual void draw() = 0;
    virtual void click(UiId id) = 0;
    virtual void back() {}
    bool onTop() const { return app.top() == this; }
    void button(UiId id, Rect r, const std::string& label, bool primary, bool enabled = true);
    void header(const std::string& title, const std::string& sub);
    ConnectApp& app;
    Gui gui;
};

class DeviceScreen : public Screen {
public:
    DeviceScreen(ConnectApp& a, int index, Contact c);      // index < 0: not saved yet
    void onEnter() override;
    void onExit() override;
    bool handleEvents(SDL_Event& e) override;
private:
    void draw() override;
    void click(UiId id) override;
    void back() override { app.popState(); }
    void save();
    size_t length() const;
    int m_index;
    Contact m_contact;
    std::string m_text;
};

class RadarState : public Screen {
public:
    using Screen::Screen;
private:
    void draw() override;
    void click(UiId id) override;
    void back() override { SDL_MinimizeWindow(app.window()); }
    struct Row { Peer peer; int contact = -1; bool nearby = false; std::string title; };
    void buildRows();
    std::vector<Peer> m_peers;
    std::vector<Row> m_rows;
    ScrollView m_scroll;
};

class LinkScreen : public Screen {
public:
    using Screen::Screen;
    void update(float dt) override;
private:
    void draw() override;
    void click(UiId id) override;
    void back() override;
    void reactor(float cx, float cy, float r, const oz::Snapshot& s);
    oz::Snapshot m_snap;
    float m_mic = 0, m_spk = 0;
    std::vector<float> m_wave = std::vector<float>(72, 0.0f);
    float m_waveT = 0;
};

// Full-screen picture, tap or back to close. Decodes its own texture and owns it.
struct ImageViewer : fw::State {
    ImageViewer(ConnectApp& a, std::vector<uint8_t> jpeg) : app(a), bytes(std::move(jpeg)) {}
    ~ImageViewer() override { if (tex) SDL_DestroyTexture(tex); }
    void onEnter() override;
    void render(SDL_Renderer*) override;
    bool handleEvents(SDL_Event& e) override;
    ConnectApp& app;
    std::vector<uint8_t> bytes;
    SDL_Texture* tex = nullptr;
    int w = 0, h = 0;
};

// Text and picture chat with the linked phone. Works whenever two phones are linked, call or no call.
class ChatScreen : public Screen {
public:
    using Screen::Screen;
    ~ChatScreen() override;
    void onEnter() override { app.chatOpen = true; app.chatUnread = 0; SDL_StartTextInput(app.window()); }
    void onExit() override { app.chatOpen = false; SDL_StopTextInput(app.window()); }
    bool handleEvents(SDL_Event& e) override;
private:
    void draw() override;
    void click(UiId id) override;
    void back() override { app.popState(); }
    void send();
    void retry(const oz::ChatItem& item);
    SDL_Texture* textureFor(const oz::ChatItem& item);
    static uint64_t keyFor(const oz::ChatItem& item) { return (uint64_t(item.kind) << 40) | (uint64_t(item.mine) << 32) | item.id; }
    std::string m_text;
    ScrollView m_scroll;
    std::unordered_map<uint64_t, SDL_Texture*> m_textures;
    std::unordered_map<uint64_t, std::pair<int, int>> m_textureSize;
    size_t m_lastCount = 0;
};

class SettingsState : public Screen {
public:
    using Screen::Screen;
private:
    void draw() override;
    void click(UiId id) override;
    void back() override { app.popState(); }
};

struct ShotOverlay : fw::State {
    ShotOverlay(ConnectApp& a, std::string p) : app(a), path(std::move(p)) {}
    void render(SDL_Renderer* r) override {
        if (done) return;
        done = true;
        if (SDL_Surface* s = SDL_RenderReadPixels(r, nullptr)) { SDL_SaveBMP(s, path.c_str()); SDL_DestroySurface(s); }
        app.popOverlay();
    }
    ConnectApp& app; std::string path; bool done = false;
};

} // namespace om
