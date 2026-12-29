// screens/LinkScreen.cpp - linked, ringing and talking. The "reactor" reacts to both voices.
#include <cmath>
#include <cstdio>
#include "screens/Screens.h"

namespace om {
namespace { enum { ID_CALL = 1, ID_UNLINK, ID_ACCEPT, ID_DECLINE, ID_END, ID_MUTE, ID_SPEAKER, ID_SAVE, ID_CHAT }; constexpr float TAU = 6.2831853f; }
using oz::Call;

void LinkScreen::update(float dt) {
    Screen::update(dt);
    m_snap = app.session->snapshot();
    m_mic = approach(m_mic, m_snap.micLevel, 18, dt);
    m_spk = approach(m_spk, m_snap.spkLevel, 18, dt);
    if ((m_waveT += dt) > 0.04f) { m_waveT = 0; m_wave.erase(m_wave.begin()); m_wave.push_back(std::max(m_mic, m_spk)); }
}

void LinkScreen::reactor(float cx, float cy, float r, const oz::Snapshot& s) {
    Painter& p = app.painter; Look& k = app.look;
    const float t = app.time, voice = std::max(m_mic, m_spk);
    const bool ringing = s.state == Call::Incoming || s.state == Call::Outgoing;
    p.glow(Rect{cx - r * 2, cy - r * 2, r * 4, r * 4}, k.core, 0.32f + 0.18f * k.pulse + 0.3f * voice);
    auto poly = [&](int sides, float rad, float rot, Color c, float thick, float gap) {
        for (int i = 0; i < sides; ++i) {
            const float a = rot + TAU * i / sides, b = rot + TAU * (i + 1 - gap) / sides;
            p.line(cx + std::cos(a) * rad, cy + std::sin(a) * rad, cx + std::cos(b) * rad, cy + std::sin(b) * rad, thick, c);
        }
    };
    if (ringing) for (int i = 0; i < 3; ++i) {                              // ripples: outward when calling, inward when called
        float f = std::fmod(t * 0.7f + i / 3.0f, 1.0f);
        if (s.state == Call::Incoming) f = 1 - f;
        poly(64, r * (0.7f + 0.75f * f), 0, k.A(0.6f * (1 - f)), 1.5f, 0);
    }
    poly(6, r * 0.62f, t * 0.35f, k.A(0.9f), 2, 0.06f);
    poly(6, r * 0.52f, -t * 0.5f, k.C(0.8f), 1.5f, 0.3f);
    poly(3, r * 0.80f, t * 0.8f, k.A(0.35f), 3, 0.8f);
    for (size_t i = 0; i < m_wave.size(); ++i) {                            // voice history around the core
        const float a = TAU * i / m_wave.size() - TAU / 4;
        const float len = 3 + m_wave[i] * r * 0.34f, in = r * 0.9f;
        p.line(cx + std::cos(a) * in, cy + std::sin(a) * in, cx + std::cos(a) * (in + len), cy + std::sin(a) * (in + len), 2.5f, k.A(0.3f + 0.7f * m_wave[i]));
    }
    p.glow(Rect{cx - r * 0.5f, cy - r * 0.5f, r, r}, k.hot, 0.35f + 0.65f * voice);
    p.diamond(cx, cy, r * (0.14f + 0.08f * voice + 0.02f * k.pulse), k.A(1));
}

void LinkScreen::draw() {
    Painter& p = app.painter; Look& k = app.look; View& v = app.view;
    const oz::Snapshot s = m_snap;
    const float cx = v.w * 0.5f, bh = 56, by = v.h - v.safeB - bh - 18, half = (v.colW() - 16) / 2;
    const char* title = s.state == Call::Incoming ? "INCOMING CALL" : s.state == Call::Outgoing ? "CALLING" : s.state == Call::Active ? "ON AIR"
                        : s.state == Call::Offline ? "SYNCING" : s.state == Call::Ended ? "SIGNING OFF" : "LINKED";
    header(title, "DIRECT WI-FI  -  NO INTERNET");

    // Small CHAT shortcut, corner-docked so it's reachable in every call state (idle, ringing, active).
    {
        const Rect chatBtn{v.w - v.safeR - 58, v.safeT + 10, 50, 42};
        k.panel(p, chatBtn, gui.hovered(mk(ID_CHAT)) ? 0.85f : 0.3f, 0.5f);
        p.spacedCenter(chatBtn.x + chatBtn.w / 2, chatBtn.y + 13, "CHAT", font::tiny, k.accent, 0.08f);
        if (app.chatUnread > 0) k.bullet(p, chatBtn.x + chatBtn.w - 8, chatBtn.y + 7, true, 5);
        gui.region(mk(ID_CHAT), chatBtn);
    }

    const bool active = s.state == Call::Active;
    const float room = by - (v.safeT + 100) - (active ? 190 : 90);
    const float r = clampf(std::min(v.colW() * 0.36f, room * 0.34f), 56, 170);
    const float cy = v.safeT + 100 + r * 1.3f;
    reactor(cx, cy, r, s);

    float y = cy + r * 1.3f + 8;
    int saved = -1;
    const Contact who = app.linkedContact(s, saved);
    const std::string peerName = saved >= 0 ? who.name : s.peer;
    p.shadowSpaced(cx - std::min(v.colW(), p.spacedWidth(peerName, font::title, 0.12f)) / 2, y, p.ellipsize(peerName.empty() ? "PEER PHONE" : peerName, font::title, v.colW() * 0.8f), font::title, k.accent, 0.12f);
    y += 36;
    if (active) {
        char t[16]; std::snprintf(t, sizeof t, "%02d:%02d", int(s.seconds) / 60, int(s.seconds) % 60);
        p.spacedCenter(cx, y, t, font::huge, k.hot, 0.2f);
        y += 48;
        // ---- telemetry ----
        const Rect box{v.colX(), y, v.colW(), 56};
        if (box.y + box.h < by - 78) {
            k.panel(p, box, 0.25f, 0.55f);
            char a[24], b[24], c[24], d[24];
            std::snprintf(a, sizeof a, s.rttMs < 0 ? "--" : "%d MS", s.rttMs);
            std::snprintf(b, sizeof b, "%.0f%%", s.lossPct);
            std::snprintf(c, sizeof c, "%d MS", s.bufferMs);
            std::snprintf(d, sizeof d, "%.0f K", s.kbps);
            const char* vals[] = {a, b, c, d}; const char* names[] = {"PING", "LOSS", "BUFFER", "DATA/S"};
            for (int i = 0; i < 4; ++i) {
                const float x = box.x + box.w * (i + 0.5f) / 4;
                p.textCenter(x, box.y + 9, vals[i], font::row, k.accent);
                p.spacedCenter(x, box.y + 34, names[i], font::tiny, k.A(0.62f), 0.18f);
                if (i) p.fillRect(Rect{box.x + box.w * i / 4, box.y + 12, 1, box.h - 24}, k.A(0.18f));
            }
        }
        button(mk(ID_MUTE), Rect{v.colX(), by - bh - 16, half, bh}, s.muted ? "MUTED" : "MUTE", s.muted);
        button(mk(ID_SPEAKER), Rect{v.colX() + half + 16, by - bh - 16, half, bh}, app.prefs.speaker ? "SPEAKER ON" : "SPEAKER", app.prefs.speaker);
        button(mk(ID_END), Rect{v.colX(), by, v.colW(), bh}, "END CALL", true);
        return;
    }
    const std::string sub = s.state == Call::Incoming ? "WANTS TO TALK" : s.state == Call::Outgoing ? "RINGING..."
                            : s.state == Call::Offline ? (s.note.empty() ? "OPENING VOICE CHANNEL..." : s.note)
                            : s.state == Call::Ended ? s.note : "CHANNEL OPEN";
    p.spacedCenter(cx, y, sub, font::small, s.state == Call::Ended ? k.warn : k.A(0.62f), 0.2f);

    if ((s.state == Call::Idle || s.state == Call::Ended) && !s.peer.empty())
        button(mk(ID_SAVE), Rect{v.colX(), by - 68, v.colW(), 48}, saved >= 0 ? "RENAME DEVICE" : "SAVE DEVICE", false);

    if (s.state == Call::Incoming) {
        button(mk(ID_DECLINE), Rect{v.colX(), by, half, bh}, "DECLINE", false);
        button(mk(ID_ACCEPT), Rect{v.colX() + half + 16, by, half, bh}, "ACCEPT", true);
    } else if (s.state == Call::Outgoing) {
        button(mk(ID_END), Rect{v.colX(), by, v.colW(), bh}, "CANCEL", false);
    } else {
        button(mk(ID_UNLINK), Rect{v.colX(), by, half, bh}, "UNLINK", false);
        button(mk(ID_CALL), Rect{v.colX() + half + 16, by, half, bh}, "CALL", true, s.state == Call::Idle || s.state == Call::Ended);
    }
}

void LinkScreen::click(UiId id) {
    switch (kindOf(id)) {
        case ID_CALL: app.session->call(); break;
        case ID_SAVE: { int i = -1; const Contact c = app.linkedContact(m_snap, i); app.pushState(std::make_unique<DeviceScreen>(app, i, c)); } break;
        case ID_UNLINK: app.unlink(); break;
        case ID_ACCEPT: app.session->accept(); break;
        case ID_DECLINE: app.session->decline(); break;
        case ID_END: app.session->hangup(); break;
        case ID_MUTE: app.session->setMuted(!m_snap.muted); break;
        case ID_SPEAKER: app.setSpeaker(!app.prefs.speaker); break;
        case ID_CHAT: app.pushState(std::make_unique<ChatScreen>(app)); break;
    }
}

// Back never drops a live call: it only sends the app to the background (the call keeps running).
void LinkScreen::back() { SDL_MinimizeWindow(app.window()); }

} // namespace om
