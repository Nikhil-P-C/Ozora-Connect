#include "screens/Screens.h"
#include "fw/input/Pointer.h"

namespace om {

bool Screen::handleEvents(SDL_Event& e) {
    if (!onTop()) return false;
    if (e.type == SDL_EVENT_KEY_DOWN && fw::input::IsBackKey(e)) { if (!e.key.repeat) back(); return true; }
    return gui.handle(e);
}
void Screen::update(float dt) {
    gui.update(dt);
    UiEvent ev;
    while (gui.pop(ev)) if (onTop()) click(ev.id);
}
void Screen::render(SDL_Renderer*) {
    if (!onTop()) return;
    app.look.backdrop(app.painter);
    gui.beginFrame();
    draw();
}

void Screen::button(UiId id, Rect r, const std::string& label, bool primary, bool enabled) {
    Painter& p = app.painter; Look& k = app.look;
    k.button(p, r, label, primary, enabled && (gui.hovered(id) || gui.pressed(id)), false, enabled);
    const float c = 10;                                                     // corner brackets: the HUD accent
    const Color a = k.A(enabled ? 0.9f : 0.3f);
    for (int sx : {0, 1}) for (int sy : {0, 1}) {
        const float x = r.x + sx * r.w + (sx ? 4 : -4), y = r.y + sy * r.h + (sy ? 4 : -4);
        p.fillRect(Rect{sx ? x - c : x, y - 1, c, 2}, a);
        p.fillRect(Rect{x - 1, sy ? y - c : y, 2, c}, a);
    }
    if (enabled) gui.region(id, r);
}

void Screen::header(const std::string& title, const std::string& sub) {
    Painter& p = app.painter; Look& k = app.look; View& v = app.view;
    const float cx = v.w * 0.5f;
    k.title(p, cx, v.safeT + 22, title, v.w < 400 ? font::title : font::huge);
    p.spacedCenter(cx, v.safeT + 66, sub, font::tiny, k.A(0.62f), 0.25f);
    p.hfade(Rect{v.colX(), v.safeT + 88, v.colW() * 0.5f, 1}, k.A(0), k.A(0.5f));
    p.hfade(Rect{v.colX() + v.colW() * 0.5f, v.safeT + 88, v.colW() * 0.5f, 1}, k.A(0.5f), k.A(0));
    p.diamond(cx, v.safeT + 88.5f, 3.5f, k.A(1));
}

} // namespace om
