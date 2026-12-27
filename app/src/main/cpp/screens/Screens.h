// screens/Screens.h - the three screens: radar (find), link (ring / talk) and settings.
#pragma once
#include <string>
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

class RadarState : public Screen {
public:
    using Screen::Screen;
private:
    void draw() override;
    void click(UiId id) override;
    void back() override { SDL_MinimizeWindow(app.window()); }
    std::vector<Peer> m_peers;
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
