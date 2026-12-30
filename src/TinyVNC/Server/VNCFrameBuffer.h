#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <vector>

#if defined(ESP32)
#include <esp_heap_caps.h>
#endif

namespace tinyvnc {

/// Byte order of RGB565 pixels
enum class VNCPixelOrder : uint8_t {
  /// A regular uint16_t with red in the highest bits: LVGL, Adafruit GFX, ...
  kNative,
  /// High byte first, as sent to SPI displays: TinyGPU, ESP32 camera, TFT_eSPI
  /// sprites, ...
  kBigEndian,
};

/**
 * @brief The server's copy of the screen in RGB565, divided into tiles of
 * 16x16 pixels. Writing reports the tiles whose content really changed.
 *
 * The memory is allocated in strips of 16 lines (in PSRAM if available), so no
 * big contiguous block is needed: a classic ESP32 has often enough free heap
 * for a 320x240 screen (150 kB), but not in one piece.
 */
class VNCFrameBuffer {
 public:
  static constexpr size_t kTile = 16;

  VNCFrameBuffer() = default;
  ~VNCFrameBuffer() { end(); }
  VNCFrameBuffer(const VNCFrameBuffer&) = delete;
  VNCFrameBuffer& operator=(const VNCFrameBuffer&) = delete;

  /// Allocates a black screen. Returns false if there is not enough memory.
  /// allocateMemory = false: just defines the size.
  bool begin(size_t width, size_t height, bool allocateMemory = true) {
    if (width_ > 0 && allocateMemory == !strips_.empty() && width == width_ &&
        height == height_)
      return true;
    end();
    if (width == 0 || height == 0 || width > 0xFFFF || height > 0xFFFF)
      return false;
    width_ = width;
    height_ = height;
    if (!allocateMemory) return true;
    const size_t bytes = width * kTile * sizeof(uint16_t);
    strips_.reserve(tilesY());
    for (size_t i = 0; i < tilesY(); ++i) {
      uint16_t* strip = static_cast<uint16_t*>(allocate(bytes));
      if (strip == nullptr) {
        end();
        return false;
      }
      memset(strip, 0, bytes);
      strips_.push_back(strip);
    }
    return true;
  }

  void end() {
    for (uint16_t* strip : strips_) free(strip);
    strips_.clear();
    width_ = height_ = 0;
  }

  size_t width() const { return width_; }
  size_t height() const { return height_; }
  size_t tilesX() const { return (width_ + kTile - 1) / kTile; }
  size_t tilesY() const { return (height_ + kTile - 1) / kTile; }

  /// The pixels of a line (big endian)
  const uint16_t* line(size_t y) const { return row(y); }

  /// Copies w x h pixels to the position x, y (clipped to the screen).
  /// read(x, y, n, out) must provide n <= 16 pixels of a line of the source as
  /// big endian RGB565. Calls changed(tileX, tileY) for each tile that is
  /// different now; it may be called several times for the same tile.
  template <typename Read, typename Changed>
  void write(size_t x, size_t y, size_t w, size_t h, Read read,
             Changed changed) {
    if (strips_.empty() || x >= width_ || y >= height_) return;
    if (w > width_ - x) w = width_ - x;
    if (h > height_ - y) h = height_ - y;
    uint16_t pixels[kTile];
    for (size_t sy = 0; sy < h; ++sy) {
      uint16_t* dst = row(y + sy);
      size_t sx = 0;
      while (sx < w) {
        // up to the end of the tile
        const size_t dx = x + sx;
        size_t n = kTile - dx % kTile;
        if (n > w - sx) n = w - sx;
        read(sx, sy, n, pixels);
        if (memcmp(dst + dx, pixels, n * 2) != 0) {
          memcpy(dst + dx, pixels, n * 2);
          changed(dx / kTile, (y + sy) / kTile);
        }
        sx += n;
      }
    }
  }

 private:
  std::vector<uint16_t*> strips_;
  size_t width_ = 0;
  size_t height_ = 0;

  uint16_t* row(size_t y) const {
    return strips_[y / kTile] + (y % kTile) * width_;
  }

  static void* allocate(size_t bytes) {
#if defined(ESP32)
    void* p = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (p != nullptr) return p;
#endif
    return malloc(bytes);
  }
};

}  // namespace tinyvnc
