// screens/RadarState.cpp - nearby phones on a sweeping scope and in a list.
#include <cmath>
#include "screens/Screens.h"

namespace om {
namespace { enum { ID_PEER = 1, ID_SCAN, ID_SETTINGS, ID_CANCEL, ID_FIX, ID_NAME }; constexpr float TAU = 6.2831853f; }

// saved phones first (in range or not), then everything else that was found
void RadarState::buildRows() {
    const std::vector<Contact> saved = app.contacts.all();
    std::vector<Row> found;
    std::vector<bool> used(saved.size(), false);
    for (const Peer& peer : m_peers) {
        int same = 0;
        for (const Peer& o : m_peers) same += o.name == peer.name;
        const int c = app.contacts.find("", peer.id, peer.name, same == 1);
        const bool match = c >= 0 && c < int(saved.size()) && !used[size_t(c)];
        if (match) used[size_t(c)] = true;
        found.push_back({peer, match ? c : -1, true, match ? saved[size_t(c)].name : peer.name});
    }
    m_rows.clear();
    for (const Row& r : found) if (r.contact >= 0) m_rows.push_back(r);
    for (size_t i = 0; i < saved.size(); ++i)
        if (!used[i]) m_rows.push_back({Peer{saved[i].address, saved[i].radio}, int(i), false, saved[i].name});
    for (const Row& r : found) if (r.contact < 0) m_rows.push_back(r);
}

void RadarState::draw() {
    Painter& p = app.painter; Look& k = app.look; View& v = app.view;
    const LinkState ls = app.link->state();
    m_peers = app.link->peers();
    buildRows();
    header("OZORA CONNECT", "OFFLINE VOICE LINK  -  1.28FF");

    const float bh = 52, by = v.h - v.safeB - bh - 18;
    // ---- scope ----
    const float top = v.safeT + 100;
    const float R = std::max(70.0f, std::min(v.colW() * 0.40f, (by - top) * 0.27f));
    const float cx = v.w * 0.5f, cy = top + R + 8;
    p.glow(Rect{cx - R * 1.5f, cy - R * 1.5f, R * 3, R * 3}, k.core, 0.28f + 0.14f * k.pulse);
    auto ring = [&](float r, Color c) {
        for (int i = 0; i < 72; ++i) p.line(cx + std::cos(TAU * i / 72) * r, cy + std::sin(TAU * i / 72) * r,
                                            cx + std::cos(TAU * (i + 1) / 72) * r, cy + std::sin(TAU * (i + 1) / 72) * r, 1, c);
    };
    ring(R, k.A(0.55f)); ring(R * 0.66f, k.A(0.22f)); ring(R * 0.33f, k.A(0.22f));
    p.line(cx - R, cy, cx + R, cy, 1, k.A(0.12f)); p.line(cx, cy - R, cx, cy + R, 1, k.A(0.12f));
    for (int i = 0; i < 48; ++i) {
        const float a = TAU * i / 48, in = i % 4 ? R + 4 : R + 2, out = i % 4 ? R + 7 : R + 11;
        p.line(cx + std::cos(a) * in, cy + std::sin(a) * in, cx + std::cos(a) * out, cy + std::sin(a) * out, 1, k.A(0.3f));
    }
    const float sweep = app.time * 1.7f;
    if (ls.ready) for (int i = 0; i < 40; ++i) {
        const float a = sweep - i * 0.025f;
        p.line(cx, cy, cx + std::cos(a) * R, cy + std::sin(a) * R, 2.2f, k.C(0.55f * (1 - i / 40.0f)));
    }
    p.diamond(cx, cy, 6, k.A(1));
    for (const Peer& peer : m_peers) {                     // placed by id: a scope marker, not a real bearing
        const uint32_t h = fnv1a(peer.id);
        const float a = (h % 628) / 100.0f, d = R * (0.4f + (h / 628 % 50) / 100.0f);
        const float x = cx + std::cos(a) * d, y = cy + std::sin(a) * d;
        const float since = std::fmod(sweep - a + TAU * 1000, TAU);
        const float lit = std::max(0.25f, 1 - since / 3.5f);
        p.glow(Rect{x - 18, y - 18, 36, 36}, k.hot, lit);
        p.diamond(x, y, 5, k.A(0.4f + 0.6f * lit));
    }

    // ---- status ----
    float y = cy + R + 24;
    std::string status = !ls.error.empty() ? ls.error : !ls.ready ? "RADIO NOT READY" : ls.connecting ? "LINKING - ACCEPT ON THE OTHER PHONE"
                         : m_peers.empty() ? "SCANNING FOR PHONES..." : std::to_string(m_peers.size()) + " IN RANGE - TAP TO LINK";
    const bool bad = !ls.ready || !ls.error.empty();
    for (const std::string& line : p.wrap(status, font::tiny, v.colW() * 0.72f, 3)) {
        p.spacedCenter(cx, y, line, font::tiny, bad ? k.warn : k.hot, 0.14f); y += 17;
    }
    p.spacedCenter(cx, y + 2, "THIS PHONE: " + app.link->selfName(), font::tiny, k.A(0.62f), 0.1f);
    y += 28;

    // ---- list ----
    const Rect area{v.colX(), y, v.colW(), std::max(0.0f, by - 14 - y)};
    const float rowH = 64;
    m_scroll.setSizes(m_rows.size() * (rowH + 10), area.h);
    gui.scrollRegion(area, m_scroll);
    p.pushClip(area);
    for (size_t i = 0; i < m_rows.size(); ++i) {
        const Row& row = m_rows[i];
        const Peer& peer = row.peer;
        const bool usable = row.nearby && !peer.busy && !ls.connecting;
        const UiId id = mk(ID_PEER, uint32_t(i)), nameId = mk(ID_NAME, uint32_t(i));
        const Rect r{area.x, area.y + i * (rowH + 10) - m_scroll.offset, area.w, rowH};
        const Rect edit{r.x + r.w - 68, r.y + 14, 56, rowH - 28};
        const bool hot = gui.hovered(id) || gui.pressed(id);
        k.panel(p, r, hot ? 0.9f : 0.25f, 0.55f);
        p.fillRect(Rect{r.x, r.y, 3, r.h}, row.contact >= 0 ? k.hot : k.C(1));
        k.bullet(p, r.x + 24, r.y + rowH / 2, row.nearby && !peer.busy, 6);
        p.shadowText(r.x + 44, r.y + 14, row.title.empty() ? "UNNAMED PHONE" : row.title, font::row, row.nearby ? k.accent : k.A(0.55f), r.w - 190);
        const std::string state = !row.nearby ? "OUT OF RANGE" : peer.invited ? "INVITED" : peer.busy ? "BUSY" : "READY";
        p.spaced(r.x + 44, r.y + 39, row.contact >= 0 ? "SAVED - " + state : state, font::tiny, k.A(0.62f), 0.14f);
        if (usable) { p.textRight(edit.x - 14, r.y + 24, "LINK >", font::small, k.hot); gui.region(id, r); }
        k.panel(p, edit, gui.hovered(nameId) || gui.pressed(nameId) ? 0.9f : 0.35f, 0.4f);
        p.textCenter(edit.x + edit.w / 2, edit.y + 10, row.contact >= 0 ? "EDIT" : "SAVE", font::small, k.accent);
        gui.region(nameId, edit);                       // registered after the row, so it wins the tap
    }
    p.popClip();

    const float half = (v.colW() - 16) / 2;
    if (ls.connecting) button(mk(ID_CANCEL), Rect{v.colX(), by, half, bh}, "CANCEL", false);
    else if (!ls.ready) button(mk(ID_FIX), Rect{v.colX(), by, half, bh}, "ALLOW", true);
    else button(mk(ID_SCAN), Rect{v.colX(), by, half, bh}, "RESCAN", true);
    button(mk(ID_SETTINGS), Rect{v.colX() + half + 16, by, half, bh}, "SETTINGS", false);
}

void RadarState::click(UiId id) {
    switch (kindOf(id)) {
        case ID_PEER: if (indexOf(id) < m_rows.size()) app.link->connect(m_rows[indexOf(id)].peer.id, app.prefs.range); break;
        case ID_NAME: if (indexOf(id) < m_rows.size()) {
            const Row& row = m_rows[indexOf(id)];
            Contact c{"", row.nearby ? row.peer.id : "", row.peer.name, row.contact >= 0 ? row.title : ""};
            app.pushState(std::make_unique<DeviceScreen>(app, row.contact, c));
        } break;
        case ID_SCAN: app.link->scan(); break;
        case ID_CANCEL: app.link->disconnect(); break;
        case ID_FIX: app.link->fixPermissions(); break;
        case ID_SETTINGS: app.pushState(std::make_unique<SettingsState>(app)); break;
    }
}

} // namespace om
