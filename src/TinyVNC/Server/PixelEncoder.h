#pragma once
#include <stdint.h>
#include <string.h>

#include "TinyVNC/Common/RFB.h"

namespace tinyvnc {

/**
 * @brief Converts pixels from the RGB565 of the framebuffer to the format of
 * the viewer and compresses 16x16 tiles with the hextile encoding.
 *
 * The conversion uses one table per color component, whose entries are already
 * in the byte order of the wire: a pixel is just 3 lookups for all formats.
 */
class PixelEncoder {
 public:
  PixelEncoder() { setFormat(RFBPixelFormat()); }

  void setFormat(const RFBPixelFormat& format) {
    bytes_ = format.bytesPerPixel();
    for (uint32_t i = 0; i < 32; ++i) {
      red_[i] = entry(format, i, 31, format.redMax, format.redShift);
      blue_[i] = entry(format, i, 31, format.blueMax, format.blueShift);
    }
    for (uint32_t i = 0; i < 64; ++i)
      green_[i] = entry(format, i, 63, format.greenMax, format.greenShift);
  }

  size_t bytesPerPixel() const { return bytes_; }

  /// Writes a pixel, given as big endian RGB565
  uint8_t* put(uint8_t* out, uint16_t stored) const {
    const uint16_t c = static_cast<uint16_t>((stored << 8) | (stored >> 8));
    const uint32_t v = red_[c >> 11] | green_[(c >> 5) & 63] | blue_[c & 31];
    memcpy(out, &v, bytes_);
    return out + bytes_;
  }

  /// To be called at the start of each hextile rectangle
  void beginHextile() { hasBackground_ = hasForeground_ = false; }

  /// Encodes a tile (w x h <= 16x16 pixels without gaps). Writes at most
  /// 1 + w * h * bytesPerPixel() bytes and returns the end of the data.
  uint8_t* putHextile(uint8_t* out, const uint16_t* px, size_t w, size_t h) {
    const size_t count = w * h;
    // The most frequent color is the background. Counting the first ones is
    // good enough: tiles with many colors are sent uncompressed anyway.
    uint16_t colors[kColors];
    uint16_t counts[kColors];
    size_t used = 0;
    bool more = false;
    for (size_t i = 0; i < count; ++i) {
      size_t c = 0;
      while (c < used && colors[c] != px[i]) ++c;
      if (c < used) {
        ++counts[c];
      } else if (used < kColors) {
        colors[used] = px[i];
        counts[used++] = 1;
      } else {
        more = true;
      }
    }
    size_t best = 0;
    for (size_t c = 1; c < used; ++c)
      if (counts[c] > counts[best]) best = c;
    const uint16_t background = colors[best];
    const bool twoColors = used == 2 && !more;

    const size_t maxSize = 1 + count * bytes_;
    uint8_t* const start = out++;
    uint8_t flags = 0;
    // An 1x1 tile with 1 byte per pixel etc. always fits: same size as raw
    if (!hasBackground_ || background_ != background) {
      flags |= kHextileBackground;
      out = put(out, background);
    }
    if (used > 1) {
      flags |= kHextileAnySubrects;
      if (twoColors) {
        const uint16_t foreground = colors[1 - best];
        if (!hasForeground_ || foreground_ != foreground) {
          if (size_t(out - start) + bytes_ > maxSize)
            return putRaw(start, px, count);
          flags |= kHextileForeground;
          out = put(out, foreground);
        }
        foreground_ = foreground;
        hasForeground_ = true;
      } else {
        flags |= kHextileSubrectsColoured;
        hasForeground_ = false;
      }
      if (size_t(out - start) + 1 > maxSize) return putRaw(start, px, count);
      uint8_t* const subrects = out++;
      size_t n = 0;
      const size_t subrectSize = twoColors ? 2 : 2 + bytes_;
      uint16_t done[16] = {0};  // a bit for each pixel already covered
      for (size_t y = 0; y < h; ++y) {
        for (size_t x = 0; x < w; ++x) {
          const uint16_t color = px[y * w + x];
          if (color == background || (done[y] >> x & 1)) continue;
          // extend to the right, then down
          size_t rw = 1;
          while (x + rw < w && px[y * w + x + rw] == color &&
                 !(done[y] >> (x + rw) & 1))
            ++rw;
          const uint16_t mask = static_cast<uint16_t>(((1u << rw) - 1) << x);
          size_t rh = 1;
          while (y + rh < h && !(done[y + rh] & mask) &&
                 isColor(px + (y + rh) * w + x, rw, color))
            ++rh;
          for (size_t i = 0; i < rh; ++i) done[y + i] |= mask;

          if (++n > 255 || size_t(out - start) + subrectSize > maxSize)
            return putRaw(start, px, count);
          if (!twoColors) out = put(out, color);
          *out++ = static_cast<uint8_t>(x << 4 | y);
          *out++ = static_cast<uint8_t>((rw - 1) << 4 | (rh - 1));
        }
      }
      *subrects = static_cast<uint8_t>(n);
    }
    background_ = background;
    hasBackground_ = true;
    *start = flags;
    return out;
  }

 private:
  static constexpr size_t kColors = 8;
  uint32_t red_[32];
  uint32_t green_[64];
  uint32_t blue_[32];
  size_t bytes_ = 2;
  uint16_t background_ = 0;
  uint16_t foreground_ = 0;
  bool hasBackground_ = false;
  bool hasForeground_ = false;

  static uint32_t entry(const RFBPixelFormat& f, uint32_t value, uint32_t from,
                        uint32_t to, uint8_t shift) {
    const uint32_t v = ((value * to + from / 2) / from) << shift;
    const size_t bytes = f.bytesPerPixel();
    uint8_t wire[4] = {0};
    for (size_t i = 0; i < bytes; ++i)
      wire[f.bigEndian ? bytes - 1 - i : i] = static_cast<uint8_t>(v >> 8 * i);
    uint32_t result;
    memcpy(&result, wire, sizeof(result));
    return result;
  }

  static bool isColor(const uint16_t* px, size_t n, uint16_t color) {
    for (size_t i = 0; i < n; ++i)
      if (px[i] != color) return false;
    return true;
  }

  uint8_t* putRaw(uint8_t* out, const uint16_t* px, size_t count) {
    *out++ = kHextileRaw;
    for (size_t i = 0; i < count; ++i) out = put(out, px[i]);
    // the colors are not carried over a raw tile
    hasBackground_ = hasForeground_ = false;
    return out;
  }
};

}  // namespace tinyvnc
