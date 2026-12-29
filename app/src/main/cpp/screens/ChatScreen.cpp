// screens/ChatScreen.cpp - text and picture chat with the linked phone (works with or without an active call).
#include <chrono>
#include <cstdio>
#include "image/Image.h"
#include "platform/Platform.h"
#include "screens/Screens.h"

namespace om {
namespace {
enum { ID_SEND = 1, ID_PHOTO, ID_FIELD, ID_BUBBLE };
constexpr size_t MAX_CHARS = 460;

#ifndef __ANDROID__
// Desktop: SDL's own native file picker (a portal/zenity dialog under the hood). The callback runs later, after
// the picker closes, so `session` must still be alive then - true for as long as the app is open.
void onFileChosen(void* session, const char* const* filelist, int) {
    if (!filelist || !filelist[0]) return;
    size_t n = 0;
    if (void* d = SDL_LoadFile(filelist[0], &n)) {
        std::vector<uint8_t> bytes(static_cast<uint8_t*>(d), static_cast<uint8_t*>(d) + n);
        SDL_free(d);
        static_cast<oz::Session*>(session)->sendImage(std::move(bytes));
    }
}
#endif
} // namespace

double chatNow() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// ---- ImageViewer ----------------------------------------------------------------------------------------------
void ImageViewer::onEnter() {
    const oz::image::Decoded d = oz::image::decode(bytes);
    if (d.w <= 0) return;
    w = d.w; h = d.h;
    tex = SDL_CreateTexture(app.renderer(), SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, w, h);
    if (tex) { SDL_UpdateTexture(tex, nullptr, d.rgba.data(), w * 4); SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_LINEAR); }
}
void ImageViewer::render(SDL_Renderer* r) {
    const Rect s = app.painter.screen();
    const float scale = app.painter.scale();
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, 0, 0, 0, 235);
    SDL_FRect full{0, 0, s.w * scale, s.h * scale};
    SDL_RenderFillRect(r, &full);
    if (!tex || w <= 0 || h <= 0) {
        app.painter.spacedCenter(s.w * 0.5f, s.h * 0.5f, "COULDN'T OPEN THIS PICTURE", font::small, app.look.warn, 0.14f);
        return;
    }
    const float fit = std::min((s.w - 32) / float(w), (s.h - 32) / float(h));
    const float dw = w * fit * scale, dh = h * fit * scale;
    SDL_FRect d{(s.w * scale - dw) / 2, (s.h * scale - dh) / 2, dw, dh};
    SDL_RenderTexture(r, tex, nullptr, &d);
}
bool ImageViewer::handleEvents(SDL_Event& e) {
    if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_FINGER_DOWN ||
        (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && (e.key.key == SDLK_ESCAPE || e.key.key == SDLK_AC_BACK))) {
        app.popOverlay();
        return true;
    }
    return false;
}

// ---- ChatScreen -----------------------------------------------------------------------------------------------
ChatScreen::~ChatScreen() { for (auto& kv : m_textures) if (kv.second) SDL_DestroyTexture(kv.second); }

SDL_Texture* ChatScreen::textureFor(const oz::ChatItem& item) {
    const uint64_t key = keyFor(item);
    auto it = m_textures.find(key);
    if (it != m_textures.end()) return it->second;
    const oz::image::Decoded d = oz::image::decode(item.image);
    SDL_Texture* tex = nullptr;
    if (d.w > 0) {
        tex = SDL_CreateTexture(app.renderer(), SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, d.w, d.h);
        if (tex) { SDL_UpdateTexture(tex, nullptr, d.rgba.data(), d.w * 4); SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_LINEAR); }
    }
    m_textures.emplace(key, tex);
    m_textureSize.emplace(key, std::make_pair(d.w, d.h));
    return tex;
}

void ChatScreen::send() {
    const std::string clean = trim(m_text);
    if (!clean.empty()) app.session->sendChat(clean);
    m_text.clear();
}

void ChatScreen::retry(const oz::ChatItem& item) {
    if (item.kind == oz::ChatItem::Kind::Text) app.session->sendChat(item.text);
    else if (!item.image.empty()) app.session->sendImage(item.image);
}

bool ChatScreen::handleEvents(SDL_Event& e) {
    if (!onTop()) return false;
    if (e.type == SDL_EVENT_TEXT_INPUT) {
        const std::string in = e.text.text;
        for (size_t i = 0; i < in.size() && m_text.size() < MAX_CHARS; i = utf8Next(in, i))
            if (static_cast<unsigned char>(in[i]) >= 32) m_text += in.substr(i, utf8Next(in, i) - i);
        return true;
    }
    if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_BACKSPACE) { if (!m_text.empty()) m_text.erase(utf8Prev(m_text, m_text.size())); return true; }
    if (e.type == SDL_EVENT_KEY_DOWN && (e.key.key == SDLK_RETURN || e.key.key == SDLK_KP_ENTER) && !e.key.repeat) { send(); return true; }
    if (e.type == SDL_EVENT_DROP_FILE && e.drop.data) {                  // desktop: drag a picture onto the window
        size_t n = 0;
        if (void* d = SDL_LoadFile(e.drop.data, &n)) {
            std::vector<uint8_t> bytes(static_cast<uint8_t*>(d), static_cast<uint8_t*>(d) + n);
            SDL_free(d);
            app.session->sendImage(std::move(bytes));
        }
        return true;
    }
    return Screen::handleEvents(e);
}

void ChatScreen::draw() {
    Painter& p = app.painter; Look& k = app.look; View& v = app.view;
    int saved = -1;
    const Contact who = app.linkedContact(app.session->snapshot(), saved);
    header("CHAT", saved >= 0 ? who.name : (who.radio.empty() ? "LINKED PHONE" : who.radio));

    const float barH = 60, barY = v.h - v.safeB - barH - 14;
    const Rect area{v.colX(), v.safeT + 100, v.colW(), std::max(0.0f, barY - 10 - (v.safeT + 100))};
    const float maxBubble = area.w * 0.74f;
    const float now = float(chatNow());

    // pass 1: measure (unscrolled) so the scrollbar and the tap targets agree with what gets drawn
    struct Row { float top, h; bool image; std::vector<std::string> lines; };
    std::vector<Row> rows; rows.reserve(app.chatHistory.size());
    float y = 0;
    for (const oz::ChatItem& it : app.chatHistory) {
        Row row{}; row.top = y; row.image = it.kind == oz::ChatItem::Kind::Image;
        if (row.image) row.h = 160 + 22;
        else { row.lines = p.wrap(it.text.empty() ? " " : it.text, font::textS, maxBubble - 24); row.h = float(row.lines.size()) * p.lineHeight(font::textS) + 20 + 22; }
        rows.push_back(std::move(row));
        y += row.h + 10;
    }
    m_scroll.setSizes(y, area.h);
    if (app.chatHistory.size() != m_lastCount) { m_scroll.scrollTo(1e9f); m_lastCount = app.chatHistory.size(); }   // new message: snap to the bottom

    gui.scrollRegion(area, m_scroll);
    p.pushClip(area);
    for (size_t i = 0; i < rows.size(); ++i) {
        const oz::ChatItem& it = app.chatHistory[i];
        const Row& row = rows[i];
        const float top = area.y + row.top - m_scroll.offset;
        if (top + row.h < area.y || top > area.y + area.h) continue;          // off-screen
        const float bw = row.image ? std::min(maxBubble, 220.0f) : maxBubble;
        const float bx = it.mine ? area.x + area.w - bw : area.x;
        const Rect bubble{bx, top, bw, row.h};
        k.panel(p, bubble, it.mine ? 0.55f : 0.22f, it.mine ? 0.7f : 0.45f);
        if (it.mine) p.fillRect(Rect{bubble.x, bubble.y, 3, bubble.h}, k.C(1));

        if (row.image) {
            const Rect box = inset(bubble, 10, 10, 10, 32);
            if (SDL_Texture* tex = textureFor(it)) {
                const auto sz = m_textureSize[keyFor(it)];
                if (sz.first > 0) {
                    const float fit = std::min(box.w / float(sz.first), box.h / float(sz.second));
                    const float dw = sz.first * fit, dh = sz.second * fit;
                    const Rect d{box.x + (box.w - dw) / 2, box.y + (box.h - dh) / 2, dw, dh};
                    const Rect abs = p.toAbs(d);
                    SDL_FRect sdlr{abs.x * p.scale(), abs.y * p.scale(), abs.w * p.scale(), abs.h * p.scale()};
                    SDL_RenderTexture(app.renderer(), tex, nullptr, &sdlr);
                } else p.spacedCenter(bubble.x + bubble.w / 2, box.y + box.h / 2 - 7, "BROKEN PICTURE", font::tiny, k.warn, 0.1f);
            } else p.spacedCenter(bubble.x + bubble.w / 2, box.y + box.h / 2 - 7, "BROKEN PICTURE", font::tiny, k.warn, 0.1f);
        } else {
            float ty = bubble.y + 10;
            for (const std::string& line : row.lines) { p.text(bubble.x + 12, ty, line, font::textS, k.accent, bubble.w - 24); ty += p.lineHeight(font::textS); }
        }
        const std::string status = it.failed ? "FAILED - TAP TO RETRY" : (it.mine && !it.delivered) ? "SENDING..."
                                   : (now - float(it.time) < 60 ? "JUST NOW" : now - float(it.time) < 3600 ? std::to_string(int((now - it.time) / 60)) + "M AGO"
                                      : std::to_string(int((now - it.time) / 3600)) + "H AGO");
        p.spaced(bubble.x + 12, bubble.y + bubble.h - 18, status, font::tiny, it.failed ? k.warn : k.A(0.55f), 0.08f);

        if (it.failed || row.image) gui.region(mk(ID_BUBBLE, uint32_t(i)), bubble);
    }
    p.popClip();

    // ---- compose bar ----
    const Rect photoBtn{v.colX(), barY, 56, barH};
    const Rect sendBtn{v.colX() + v.colW() - 76, barY, 76, barH};
    const Rect field{photoBtn.x + photoBtn.w + 10, barY, sendBtn.x - 10 - (photoBtn.x + photoBtn.w + 10), barH};
    k.panel(p, field, 0.5f, 0.6f);
    const auto lines = p.wrap(m_text.empty() ? " " : m_text, font::textS, field.w - 24);
    const int maxLines = 2;
    const float lh = p.lineHeight(font::textS);
    for (int i = 0; i < int(lines.size()) && i < maxLines; ++i) {
        const int li = int(lines.size()) <= maxLines ? i : i + int(lines.size()) - maxLines;   // show the tail while typing
        p.text(field.x + 12, field.y + (field.h - std::min(int(lines.size()), maxLines) * lh) / 2 + i * lh, lines[size_t(li)], font::textS, k.accent, field.w - 24);
    }
    if (std::fmod(app.time, 1.0f) < 0.55f) {
        const float w = m_text.empty() ? 0 : p.textWidth(lines.empty() ? "" : lines.back(), font::textS);
        p.fillRect(Rect{field.x + 14 + w, field.y + field.h / 2 - 9, 2, 18}, k.hot);
    }
    gui.region(mk(ID_FIELD), field);                            // tap the field to bring the keyboard back
    k.panel(p, photoBtn, gui.hovered(mk(ID_PHOTO)) ? 0.85f : 0.3f, 0.5f);
    p.spacedCenter(photoBtn.x + photoBtn.w / 2, photoBtn.y + photoBtn.h / 2 - 7, "IMG", font::small, k.accent, 0.08f);
    gui.region(mk(ID_PHOTO), photoBtn);
    button(mk(ID_SEND), sendBtn, "SEND", true, !trim(m_text).empty());
}

void ChatScreen::click(UiId id) {
    switch (kindOf(id)) {
        case ID_SEND: send(); break;
        case ID_PHOTO:
#ifdef __ANDROID__
            platform::pickImage();          // the chosen picture comes back through ConnectApp's session later
#else
            { static SDL_DialogFileFilter filt[1] = {{"Pictures", "jpg;jpeg;png"}};
              SDL_ShowOpenFileDialog(&onFileChosen, app.session.get(), app.window(), filt, 1, nullptr, false); }
#endif
            break;
        case ID_FIELD: SDL_StartTextInput(app.window()); break;
        case ID_BUBBLE: {
            const uint32_t i = indexOf(id);
            if (i >= app.chatHistory.size()) break;
            const oz::ChatItem& it = app.chatHistory[i];
            if (it.failed) retry(it);
            else if (it.kind == oz::ChatItem::Kind::Image && !it.image.empty()) app.pushOverlay(std::make_unique<ImageViewer>(app, it.image));
            break;
        }
    }
}

} // namespace om
