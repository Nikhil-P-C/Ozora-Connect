// main.cpp - Ozora Connect entry point (desktop and Android share it).
#include <SDL3/SDL_main.h>
#include <cstdio>
#include <cstdlib>
#include <string>
#include "ConnectApp.h"

int main(int argc, char** argv) {
    om::AppOptions opts;
    fw::AppConfig cfg;
    cfg.title = "Ozora Connect";
    cfg.windowW = 412; cfg.windowH = 860;
    cfg.highPixelDensity = true;
    cfg.presentation = SDL_LOGICAL_PRESENTATION_DISABLED;
    cfg.initAudio = false; cfg.initAudioHelper = false;       // voice goes through oz::AudioDevice, not the game mixer
    cfg.openGamepads = false;
    cfg.clearColor = SDL_Color{0, 0, 0, 255};

    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&]() -> const char* { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--name") opts.devName = next();
        else if (a == "--fake-audio") opts.fakeAudio = true;
        else if (a == "--script") opts.script = next();
        else if (a == "--out") opts.shotDir = next();
        else if (a == "--scale") opts.scale = float(std::atof(next()));
        else if (a == "--size") std::sscanf(next(), "%dx%d", &cfg.windowW, &cfg.windowH);
    }
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
    om::ConnectApp app(cfg, opts);
    if (!app.init()) { std::fprintf(stderr, "Ozora Connect: init failed: %s\n", SDL_GetError()); return 1; }
    return app.run();
}
