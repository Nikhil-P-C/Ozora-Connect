#include "screens/Screens.h"

namespace om {
namespace { enum { ID_QUALITY = 1, ID_SPEAKER, ID_RANGE, ID_BACK }; }

void SettingsState::draw() {
    Painter& p = app.painter; Look& k = app.look; View& v = app.view;
    header("SETTINGS", "SAVED ON THIS PHONE");
    float y = v.safeT + 112;
    auto section = [&](const std::string& s) { p.spaced(v.colX(), y, s, font::tiny, k.hot, 0.25f); y += 26; };
    auto row = [&](UiId id, const std::string& name, const std::string& note, bool on) {
        const Rect r{v.colX(), y, v.colW(), 62};
        k.panel(p, r, on || gui.hovered(id) ? 0.85f : 0.2f, 0.55f);
        k.bullet(p, r.x + 24, r.y + 31, on, 6);
        p.shadowText(r.x + 46, r.y + 12, name, font::row, k.accent);
        p.text(r.x + 46, r.y + 37, note, font::textS, k.A(0.62f), r.w - 60);
        gui.region(id, r);
        y += 72;
    };
    section("VOICE QUALITY  -  APPLIES FROM THE NEXT LINK");
    row(mk(ID_QUALITY, 0), "LOW DATA", "12 kbit/s Opus, least air time", app.prefs.quality == 0);
    row(mk(ID_QUALITY, 1), "BALANCED", "24 kbit/s Opus", app.prefs.quality == 1);
    row(mk(ID_QUALITY, 2), "CLEAR", "40 kbit/s Opus, best at short range", app.prefs.quality == 2);
    y += 10;
    section("AUDIO");
    row(mk(ID_SPEAKER), "LOUDSPEAKER", "Start calls on the speaker", app.prefs.speaker);
    row(mk(ID_RANGE), "PREFER RANGE", "Ask for 2.4 GHz when you start a link", app.prefs.range);
    button(mk(ID_BACK), Rect{v.colX(), v.h - v.safeB - 70, v.colW(), 52}, "BACK", true);
}

void SettingsState::click(UiId id) {
    switch (kindOf(id)) {
        case ID_QUALITY: app.prefs.quality = int(indexOf(id)); app.savePrefs(); break;
        case ID_SPEAKER: app.setSpeaker(!app.prefs.speaker); break;
        case ID_RANGE: app.prefs.range = !app.prefs.range; app.savePrefs(); break;
        case ID_BACK: app.popState(); break;
    }
}

} // namespace om
