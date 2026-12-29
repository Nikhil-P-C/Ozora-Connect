#include "image/Image.h"
#include <algorithm>
#include <cstdio>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#include "stb/stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb/stb_image_write.h"

namespace oz::image {
namespace {

// Box filter downscale (averages the source pixels each destination pixel covers). No external dependency,
// good enough for a chat thumbnail; not meant to rival a real resampler.
std::vector<uint8_t> boxDownscale(const uint8_t* src, int sw, int sh, int dw, int dh) {
    std::vector<uint8_t> out(size_t(dw) * dh * 4);
    for (int y = 0; y < dh; ++y) {
        const int y0 = y * sh / dh, y1 = std::max(y0 + 1, (y + 1) * sh / dh);
        for (int x = 0; x < dw; ++x) {
            const int x0 = x * sw / dw, x1 = std::max(x0 + 1, (x + 1) * sw / dw);
            long sum[4] = {0, 0, 0, 0}; int n = 0;
            for (int yy = y0; yy < y1; ++yy)
                for (int xx = x0; xx < x1; ++xx, ++n)
                    for (int c = 0; c < 4; ++c) sum[c] += src[(size_t(yy) * sw + xx) * 4 + c];
            uint8_t* o = &out[(size_t(y) * dw + x) * 4];
            for (int c = 0; c < 4; ++c) o[c] = uint8_t(n ? sum[c] / n : 0);
        }
    }
    return out;
}

struct Buf { std::vector<uint8_t> v; };
void writeCb(void* ctx, void* data, int size) {
    auto* b = static_cast<Buf*>(ctx);
    const uint8_t* p = static_cast<const uint8_t*>(data);
    b->v.insert(b->v.end(), p, p + size);
}

} // namespace

std::vector<uint8_t> compressForSend(const uint8_t* data, size_t len, int maxSide, size_t capBytes) {
    int w = 0, h = 0, ch = 0;
    uint8_t* pix = stbi_load_from_memory(data, int(len), &w, &h, &ch, 4);
    if (!pix || w <= 0 || h <= 0) { if (pix) stbi_image_free(pix); return {}; }

    std::vector<uint8_t> rgba(pix, pix + size_t(w) * h * 4);
    stbi_image_free(pix);
    const int longSide = std::max(w, h);
    if (longSide > maxSide) {
        const int dw = std::max(1, w * maxSide / longSide), dh = std::max(1, h * maxSide / longSide);
        rgba = boxDownscale(rgba.data(), w, h, dw, dh);
        w = dw; h = dh;
    }
    for (int quality : {85, 70, 55, 40, 28}) {
        Buf out;
        if (!stbi_write_jpg_to_func(&writeCb, &out, w, h, 4, rgba.data(), quality)) continue;
        if (out.v.size() <= capBytes || quality == 28) return out.v;
    }
    return {};
}

Decoded decode(const std::vector<uint8_t>& bytes) {
    Decoded d;
    int ch = 0;
    uint8_t* pix = stbi_load_from_memory(bytes.data(), int(bytes.size()), &d.w, &d.h, &ch, 4);
    if (!pix || d.w <= 0 || d.h <= 0) { d.w = d.h = 0; if (pix) stbi_image_free(pix); return d; }
    d.rgba.assign(pix, pix + size_t(d.w) * d.h * 4);
    stbi_image_free(pix);
    return d;
}

} // namespace oz::image
