// screens/DeviceScreen.cpp - name a phone and keep it, rename it or forget it.
#include <cmath>
#include "screens/Screens.h"

namespace om {
namespace { enum { ID_SAVE = 1, ID_CANCEL, ID_FORGET, ID_FIELD }; constexpr size_t MAX_CHARS = 20; }

DeviceScreen::DeviceScreen(ConnectApp& a, int index, Contact c) : Screen(a), m_index(index), m_contact(std::move(c)) {
    m_text = m_index >= 0 ? m_contact.name : m_contact.radio;
    while (length() > MAX_CHARS) m_text.erase(utf8Prev(m_text, m_text.size()));
}
size_t DeviceScreen::length() const { size_t n = 0; for (size_t i = 0; i < m_text.size(); i = utf8Next(m_text, i)) ++n; return n; }
void DeviceScreen::onEnter() { SDL_StartTextInput(app.window()); }
void DeviceScreen::onExit() { SDL_StopTextInput(app.window()); }

void DeviceScreen::save() {
    if (cleanField(m_text).empty()) return;
    m_contact.name = m_text;
    app.contacts.put(m_index, m_contact);
    app.popState();
}

bool DeviceScreen::handleEvents(SDL_Event& e) {
    if (!onTop()) return false;
    if (e.type == SDL_EVENT_TEXT_INPUT) {
        const std::string in = e.text.text;
        for (size_t i = 0; i < in.size() && length() < MAX_CHARS; i = utf8Next(in, i))
            if (static_cast<unsigned char>(in[i]) >= 32) m_text += in.substr(i, utf8Next(in, i) - i);
        return true;
    }
    if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_BACKSPACE) { if (!m_text.empty()) m_text.erase(utf8Prev(m_text, m_text.size())); return true; }
    if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_RETURN) { save(); return true; }
    return Screen::handleEvents(e);
}

void DeviceScreen::draw() {
    Painter& p = app.painter; Look& k = app.look; View& v = app.view;
    header(m_index >= 0 ? "EDIT DEVICE" : "SAVE DEVICE", "GIVE THIS PHONE A NAME");
    float y = v.safeT + 112;
    const Rect field{v.colX(), y, v.colW(), 76};
    k.panel(p, field, 0.85f, 0.6f);
    p.spaced(field.x + 18, y + 12, "NAME", font::tiny, k.hot, 0.25f);
    p.shadowText(field.x + 18, y + 40, m_text, font::title, k.accent, field.w - 40);
    if (std::fmod(app.time, 1.0f) < 0.55f)
        p.fillRect(Rect{field.x + 20 + std::min(p.textWidth(m_text, font::title), field.w - 40), y + 40, 2, 24}, k.hot);
    gui.region(mk(ID_FIELD), field);
    y += 92;
    if (!m_contact.radio.empty()) p.text(field.x, y, "Phone: " + m_contact.radio, font::textS, k.A(0.62f), v.colW());
    y += 32;
    // buttons sit high so the on-screen keyboard does not cover them
    const float half = (v.colW() - 16) / 2;
    button(mk(ID_CANCEL), Rect{v.colX(), y, half, 52}, "CANCEL", false);
    button(mk(ID_SAVE), Rect{v.colX() + half + 16, y, half, 52}, "SAVE", true, !cleanField(m_text).empty());
    if (m_index >= 0) button(mk(ID_FORGET), Rect{v.colX(), y + 68, v.colW(), 48}, "FORGET DEVICE", false);
}

void DeviceScreen::click(UiId id) {
    switch (kindOf(id)) {
        case ID_SAVE: save(); break;
        case ID_CANCEL: app.popState(); break;
        case ID_FORGET: app.contacts.erase(m_index); app.popState(); break;
        case ID_FIELD: SDL_StartTextInput(app.window()); break;       // bring a dismissed keyboard back
    }
}

} // namespace om
