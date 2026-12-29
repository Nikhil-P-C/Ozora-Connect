// image/Image.h - turning a picture into something small enough to send over Wi-Fi Direct, and back.
// Uses stb_image / stb_image_write (vendor/stb, public domain, single-header C) for the JPEG codec itself; the
// resizing and the "shrink until it fits" loop are ours.
#pragma once
#include <cstdint>
#include <vector>

namespace oz::image {

struct Decoded { int w = 0, h = 0; std::vector<uint8_t> rgba; };   // rgba.size() == w*h*4, or w==0 on failure

// Downscales to at most `maxSide` on the long edge and re-encodes as JPEG, trying lower quality until the
// result is under `capBytes` (or quality bottoms out). Returns an empty vector if the source can't be read.
std::vector<uint8_t> compressForSend(const uint8_t* data, size_t len, int maxSide = 1280, size_t capBytes = 700000);

Decoded decode(const std::vector<uint8_t>& jpegOrPng);

} // namespace oz::image
