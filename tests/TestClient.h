#pragma once
// A VNC viewer in memory: just enough of the client side of the protocol to
// check what the server sends.
#include <TinyGPU.h>
#include <TinyVNC.h>

#include <cstdio>
#include <cstdlib>
#include <deque>
#include <memory>
#include <string>
#include <vector>

#define CHECK(cond)                                             \
  do {                                                          \
    if (!(cond)) {                                              \
      printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #cond); \
      exit(1);                                                  \
    }                                                           \
  } while (0)

using namespace tinyvnc;
using tinygpu::RGB565;

/// Collects the log messages
class TestLog : public Print {
 public:
  explicit TestLog(VNCLoggerClass::Level level = VNCLoggerClass::WARN)
      : level_(VNCLogger.getLevel()) {
    VNCLogger.begin(*this, level);
  }
  ~TestLog() {
    VNCLogger.end();
    VNCLogger.setLevel(level_);
  }
  size_t write(uint8_t c) override {
    text += char(c);
    return 1;
  }
  /// Number of messages that contain the text; forgets all
  int take(const std::string& part) {
    int n = 0;
    for (size_t p = 0; (p = text.find(part, p)) != std::string::npos; ++p) ++n;
    if (n == 0) printf("log: %s\n", text.c_str());
    text.clear();
    return n;
  }
  std::string text;

 private:
  VNCLoggerClass::Level level_;
};

/// The data in flight between both sides
struct TestLink {
  std::deque<uint8_t> toServer;
  std::deque<uint8_t> toClient;
  bool open = true;
  size_t window = SIZE_MAX;  // simulates a slow network
};

class TestConnection : public VNCConnection {
 public:
  explicit TestConnection(std::shared_ptr<TestLink> wire) : wire_(wire) {}
  bool connected() override { return wire_->open; }
  int available() override { return int(wire_->toServer.size()); }
  int read(uint8_t* data, size_t len) override {
    size_t n = 0;
    while (n < len && !wire_->toServer.empty()) {
      data[n++] = wire_->toServer.front();
      wire_->toServer.pop_front();
    }
    return int(n);
  }
  size_t write(const uint8_t* data, size_t len) override {
    if (!wire_->open) return 0;
    wire_->toClient.insert(wire_->toClient.end(), data, data + len);
    return len;
  }
  bool writable() override { return wire_->toClient.size() < wire_->window; }
  void stop() override { wire_->open = false; }

 private:
  std::shared_ptr<TestLink> wire_;
};

class TestListener : public VNCListener {
 public:
  bool works = true;
  bool begin() override { return works; }
  void end() override {}
  std::unique_ptr<VNCConnection> accept() override {
    if (waiting.empty()) return nullptr;
    std::unique_ptr<VNCConnection> c(new TestConnection(waiting.front()));
    waiting.pop_front();
    return c;
  }
  std::deque<std::shared_ptr<TestLink>> waiting;
};

class TestClient {
 public:
  TestClient(VNCServer& server, TestListener& listener) : server_(server) {
    wire = std::make_shared<TestLink>();
    listener.waiting.push_back(wire);
    server.loop();
  }

  std::shared_ptr<TestLink> wire;
  RFBPixelFormat format;
  size_t width = 0, height = 0;
  std::string name;
  std::vector<uint32_t> pixels;
  size_t received = 0;  // bytes of the last update
  int rectangles = 0;
  int bells = 0;
  int cursors = 0;
  std::string clipboard;

  bool has(size_t n) const { return wire->toClient.size() >= n; }
  uint8_t u8() {
    // the server sends an update in slices
    for (int i = 0; i < 100000 && wire->toClient.empty(); ++i) server_.loop();
    CHECK(!wire->toClient.empty());
    const uint8_t v = wire->toClient.front();
    wire->toClient.pop_front();
    ++received;
    return v;
  }
  uint16_t u16() {
    const uint8_t a = u8();
    return uint16_t(a << 8 | u8());
  }
  uint32_t u32() {
    const uint32_t a = u16();
    return a << 16 | u16();
  }
  std::string text(size_t n) {
    std::string s;
    while (n-- > 0) s += char(u8());
    return s;
  }
  void send(const std::vector<uint8_t>& data) {
    wire->toServer.insert(wire->toServer.end(), data.begin(), data.end());
    server_.loop();
  }
  void sendText(const char* s) {
    send(std::vector<uint8_t>(s, s + strlen(s)));
  }

  /// Handshake with protocol 3.8 without password
  void connect(bool shared = true) {
    CHECK(text(12) == "RFB 003.008\n");
    sendText("RFB 003.008\n");
    CHECK(u8() == 1 && u8() == 1);
    send({1});
    CHECK(u32() == 0);
    init(shared);
  }
  void init(bool shared = true) {
    send({uint8_t(shared)});
    if (!wire->open) return;
    width = u16();
    height = u16();
    uint8_t data[16];
    for (uint8_t& b : data) b = u8();
    format.read(data);
    CHECK(format.isValid());
    name = text(u32());
    pixels.assign(width * height, 0xDEADBEEF);
  }
  void setFormat(const RFBPixelFormat& f) {
    std::vector<uint8_t> msg(20, 0);
    f.write(msg.data() + 4);
    send(msg);
    format = f;
  }
  void setEncodings(const std::vector<int32_t>& encodings) {
    std::vector<uint8_t> msg(4 + 4 * encodings.size(), 0);
    msg[0] = 2;
    putU16(&msg[2], uint16_t(encodings.size()));
    for (size_t i = 0; i < encodings.size(); ++i)
      putU32(&msg[4 + 4 * i], uint32_t(encodings[i]));
    send(msg);
  }
  void request(bool incremental) { request(incremental, 0, 0, width, height); }
  void request(bool incremental, size_t x, size_t y, size_t w, size_t h) {
    std::vector<uint8_t> msg(10);
    msg[0] = 3;
    msg[1] = incremental;
    putU16(&msg[2], uint16_t(x));
    putU16(&msg[4], uint16_t(y));
    putU16(&msg[6], uint16_t(w));
    putU16(&msg[8], uint16_t(h));
    send(msg);
  }
  void key(uint32_t keysym, bool down) {
    std::vector<uint8_t> msg = {4, uint8_t(down), 0, 0, 0, 0, 0, 0};
    putU32(&msg[4], keysym);
    send(msg);
  }
  void pointer(uint16_t x, uint16_t y, uint8_t buttons) {
    std::vector<uint8_t> msg = {5, buttons, 0, 0, 0, 0};
    putU16(&msg[2], x);
    putU16(&msg[4], y);
    send(msg);
  }

  uint32_t pixel() {
    uint32_t v = 0;
    const size_t n = format.bytesPerPixel();
    for (size_t i = 0; i < n; ++i)
      v |= uint32_t(u8()) << 8 * (format.bigEndian ? n - 1 - i : i);
    return v;
  }

  /// Processes the next message
  void receive() {
    received = 0;
    switch (u8()) {
      case 0: {
        u8();
        rectangles = u16();
        for (int i = 0; i < rectangles; ++i) rect();
        break;
      }
      case 2:
        ++bells;
        break;
      case 3:
        text(3);
        clipboard = text(u32());
        break;
      default:
        CHECK(!"unknown message");
    }
  }

  /// Compares the received picture with the surface
  bool matches(const tinygpu::ISurface<RGB565>& surface) const {
    for (size_t y = 0; y < height; ++y)
      for (size_t x = 0; x < width; ++x) {
        const uint16_t c = surface.getPixel(x, y).getValueSwapped();
        if (pixels[y * width + x] != color(c)) {
          printf("pixel %u,%u: %08x expected %08x\n", unsigned(x), unsigned(y),
                 pixels[y * width + x], color(c));
          return false;
        }
      }
    return true;
  }

 private:
  VNCServer& server_;

  static uint32_t scale(uint32_t v, uint32_t from, uint32_t to) {
    return uint32_t(double(v) * to / from + 0.5);
  }
  uint32_t color(uint16_t c) const {
    return scale(c >> 11, 31, format.redMax) << format.redShift |
           scale(c >> 5 & 63, 63, format.greenMax) << format.greenShift |
           scale(c & 31, 31, format.blueMax) << format.blueShift;
  }

  void fill(size_t x, size_t y, size_t w, size_t h, uint32_t v) {
    CHECK(x + w <= width && y + h <= height);
    for (size_t i = y; i < y + h; ++i)
      for (size_t j = x; j < x + w; ++j) pixels[i * width + j] = v;
  }

  void rect() {
    const size_t x = u16(), y = u16(), w = u16(), h = u16();
    const int32_t encoding = int32_t(u32());
    switch (encoding) {
      case 0:
        for (size_t i = 0; i < h; ++i)
          for (size_t j = 0; j < w; ++j) fill(x + j, y + i, 1, 1, pixel());
        break;
      case 5:
        hextile(x, y, w, h);
        break;
      case -223:
        width = w;
        height = h;
        pixels.assign(w * h, 0xDEADBEEF);
        break;
      case -239:
        for (size_t i = 0; i < w * h; ++i) pixel();
        text((w + 7) / 8 * h);
        ++cursors;
        break;
      default:
        CHECK(!"unknown encoding");
    }
  }

  void hextile(size_t x0, size_t y0, size_t w, size_t h) {
    uint32_t background = 0, foreground = 0;
    bool hasBackground = false, hasForeground = false;
    for (size_t y = y0; y < y0 + h; y += 16) {
      for (size_t x = x0; x < x0 + w; x += 16) {
        const size_t tw = std::min<size_t>(16, x0 + w - x);
        const size_t th = std::min<size_t>(16, y0 + h - y);
        const uint8_t flags = u8();
        if (flags & 1) {
          for (size_t i = 0; i < th; ++i)
            for (size_t j = 0; j < tw; ++j) fill(x + j, y + i, 1, 1, pixel());
          hasBackground = hasForeground = false;
          continue;
        }
        if (flags & 2) {
          background = pixel();
          hasBackground = true;
        }
        CHECK(hasBackground);
        fill(x, y, tw, th, background);
        if (flags & 4) {
          foreground = pixel();
          hasForeground = true;
        }
        if (!(flags & 8)) continue;
        if (flags & 16) hasForeground = false;
        const int n = u8();
        for (int i = 0; i < n; ++i) {
          uint32_t c = foreground;
          if (flags & 16) {
            c = pixel();
          } else {
            CHECK(hasForeground);
          }
          const uint8_t xy = u8(), wh = u8();
          fill(x + (xy >> 4), y + (xy & 15), (wh >> 4) + 1, (wh & 15) + 1, c);
        }
      }
    }
  }
};
