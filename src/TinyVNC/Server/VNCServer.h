#pragma once
/**
 * @file VNCServer.h
 * @brief The server side of the RFB protocol.
 */
#include <Arduino.h>
#include <stdint.h>
#include <string.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "TinyVNC/Common/RFB.h"
#include "TinyVNC/Common/VNCAuth.h"
#include "TinyVNC/Common/VNCConnection.h"
#include "TinyVNC/Common/VNCLogger.h"
#include "TinyVNC/Server/PixelEncoder.h"
#include "TinyVNC/Server/VNCFrameBuffer.h"
#include "TinyVNCConfig.h"

#if defined(ESP32)
#include <esp_random.h>
#elif !defined(ARDUINO)
#include <random>
#endif

namespace tinyvnc {

/// Mouse position and pressed buttons (see RFBButton)
struct VNCPointerEvent {
  uint16_t x = 0;
  uint16_t y = 0;
  uint8_t buttons = 0;
};

/**
 * @brief Receives the input of the viewers: see VNCServer::addHandler(). Called
 * from VNCServer::loop().
 */
class VNCEventHandler {
 public:
  virtual ~VNCEventHandler() = default;
  virtual void onPointer(const VNCPointerEvent& event) { (void)event; }
  /// Mouse wheel: steps is 1 (up) or -1 (down)
  virtual void onWheel(uint16_t x, uint16_t y, int steps) {
    (void)x;
    (void)y;
    (void)steps;
  }
  /// keysym: see RFBKey
  virtual void onKey(uint32_t keysym, bool down) {
    (void)keysym;
    (void)down;
  }
  /// The number of connected (and authenticated) viewers has changed
  virtual void onClients(size_t count) { (void)count; }
};

/**
 * @brief VNC server (RFB protocol 3.3, 3.7 and 3.8, RFC 6143).
 *
 * With TinyGPU you usually don't use this class directly, but via LCDBoardVNC.
 * The class itself does not need TinyGPU. There are two ways to provide the
 * screen:
 * - write(): copies the pixels of any graphics library to the server, which
 *   finds out what has changed.
 * - setPixelSource(): the server has no copy of the screen, but reads the
 *   pixels with a callback when it sends them. Changes must be reported with
 *   invalidate().
 *
 * Everything happens in loop(), which must be called frequently from the same
 * task that writes the screen. It does not block: incoming messages are
 * processed as far as they have been received, and a screen update is sent in
 * slices, which end when the time budget is used up or the network is busy.
 *
 * Only the 16x16 tiles that have changed are sent, hextile compressed if the
 * viewer supports it (practically all do).
 */
class VNCServer {
 public:
  /// The listener must outlive the server
  explicit VNCServer(VNCListener& listener) : listener_(listener) {}
  ~VNCServer() {
    // the receivers of the events might not exist any more
    handlers_.clear();
    onPointer = nullptr;
    onKey = nullptr;
    onClipboard = nullptr;
    onClients = nullptr;
    source_ = nullptr;
    end();
  }
  VNCServer(const VNCServer&) = delete;
  VNCServer& operator=(const VNCServer&) = delete;

  /// Password for the viewers (only the first 8 characters are relevant);
  /// nullptr or "" = no password. The session itself is never encrypted: use
  /// it only in trusted networks.
  void setPassword(const char* password) {
    password_ = password != nullptr ? password : "";
  }
  /// Name of the desktop: the title of the viewer's window
  void setName(const char* name) { name_ = name != nullptr ? name : ""; }
  /// Ignore the input of the viewers
  void setViewOnly(bool viewOnly) { viewOnly_ = viewOnly; }
  /// By default a new viewer which does not ask for a shared session
  /// disconnects the others, as defined by the protocol. true = never.
  void setAlwaysShared(bool shared) { alwaysShared_ = shared; }
  /// Max. number of viewers
  void setMaxClients(size_t count) { maxClients_ = count > 0 ? count : 1; }
  /// Max. time in ms that a loop() call spends with sending the screen
  void setTimeBudget(uint32_t ms) { budgetMs_ = ms; }

  /// Callbacks for sketches
  std::function<void(const VNCPointerEvent& event)> onPointer;
  std::function<void(uint32_t keysym, bool down)> onKey;
  std::function<void(const char* text)> onClipboard;  // Latin-1
  std::function<void(size_t count)> onClients;

  /// Adds a receiver of the input, which must outlive the server.
  void addHandler(VNCEventHandler& handler) { handlers_.push_back(&handler); }

  /// Reads w x h pixels at the position x, y (always inside of the screen) to
  /// out, line by line without gaps
  using PixelSource =
      std::function<void(size_t x, size_t y, size_t w, size_t h, uint16_t* out)>;

  /// Reads the screen with a callback instead of keeping a copy of it, which
  /// saves width x height x 2 bytes. To be called before begin(). The callback
  /// is called by loop() with areas of up to 256 pixels. Report changes with
  /// invalidate().
  void setPixelSource(PixelSource source,
                      VNCPixelOrder order = VNCPixelOrder::kNative) {
    if (active_) {
      VNCLogger.log(VNCLoggerClass::ERROR,
                    "setPixelSource() ignored: call it before begin()");
      return;
    }
    source_ = source;
    sourceOrder_ = order;
  }

  /// Allocates the screen and starts to listen
  bool begin(size_t width, size_t height) {
    if (active_) return resize(width, height);
    if (!allocate(width, height)) return false;
    if (!listener_.begin()) {
      VNCLogger.log(VNCLoggerClass::ERROR,
                    "server not started: the network does not listen");
      frame_.end();
      return false;
    }
    if (password_.empty())
      VNCLogger.log(VNCLoggerClass::WARN, "no password defined");
    active_ = true;
    inactiveLogged_ = false;
    return true;
  }

  void end() {
    if (!active_) return;
    for (auto& s : sessions_) close(*s, "server stopped", VNCLoggerClass::INFO);
    if (!inLoop_) removeClosed();
    listener_.end();
    frame_.end();
    active_ = false;
  }

  bool isActive() const { return active_; }

  /// Changes the size of the screen, which is black afterwards. Viewers that
  /// do not support this are disconnected. If there is a pixel source, call
  /// this before the source changes: a running update is completed first.
  bool resize(size_t width, size_t height) {
    if (width == frame_.width() && height == frame_.height()) return true;
    for (auto& s : sessions_) {
      // the update that is just being sent has still the old size
      while (s->updating && !s->closed) {
        if (sizeof(tx_) - txLen_ < kMaxUnit) flush(*s);
        putUnit(*s);
      }
      flush(*s);
      if (s->state >= State::kMessage && !s->canResize)
        close(*s, "screen size changed");
      s->resized = true;
    }
    const bool ok = allocate(width, height);
    for (auto& s : sessions_) {
      if (!ok) close(*s, "no screen", VNCLoggerClass::ERROR);
      s->markAll(frame_);
    }
    return ok;
  }

  size_t width() const { return frame_.width(); }
  size_t height() const { return frame_.height(); }

  /// Number of connected (and authenticated) viewers
  size_t clients() const {
    size_t n = 0;
    for (auto& s : sessions_)
      if (!s->closed && s->state >= State::kMessage) ++n;
    return n;
  }

  /// Copies RGB565 pixels to the position x, y of the screen (clipped): only
  /// what is different is sent by loop(). stride is the number of pixels from
  /// one line to the next: 0 = w.
  void write(const uint16_t* pixels, size_t x, size_t y, size_t w, size_t h,
             VNCPixelOrder order = VNCPixelOrder::kNative, size_t stride = 0) {
    if (stride == 0) stride = w;
    writeArea(x, y, w, h,
              [=](size_t sx, size_t sy, size_t n, uint16_t* out) {
                memcpy(out, pixels + sy * stride + sx, n * 2);
                toBigEndian(out, n, order);
              });
  }

  /// Copies a TinyGPU surface (any ISurface<RGB565>) to the screen
  template <typename Surface>
  void write(const Surface& surface, size_t x = 0, size_t y = 0) {
    const size_t w = surface.width();
    const size_t h = surface.height();
    // views (e.g. WindowedSurface) have no data of their own
    const uint8_t* data = surface.data();
    if (surface.size() < w * h * 2) data = nullptr;
    writeArea(x, y, w, h,
              [&](size_t sx, size_t sy, size_t n, uint16_t* out) {
                if (data != nullptr) {
                  memcpy(out, data + (sy * w + sx) * 2, n * 2);
                } else {
                  for (size_t i = 0; i < n; ++i)
                    out[i] = surface.getPixel(sx + i, sy).getValue();
                }
              });
  }

  /// Sends the area (clipped to the screen) again: needed after each change if
  /// there is a pixel source
  void invalidate(size_t x, size_t y, size_t w, size_t h) {
    if (!checkActive()) return;
    if (w == 0 || h == 0 || x >= width() || y >= height()) return;
    if (w > width() - x) w = width() - x;
    if (h > height() - y) h = height() - y;
    for (size_t ty = y / kTile; ty <= (y + h - 1) / kTile; ++ty)
      for (size_t tx = x / kTile; tx <= (x + w - 1) / kTile; ++tx)
        markTile(tx, ty);
  }
  /// Sends the complete screen again
  void invalidate() { invalidate(0, 0, width(), height()); }

  /// Rings the bell of the viewers
  void bell() {
    for (auto& s : sessions_) s->bell = true;
  }

  /// Sets the clipboard of the viewers (Latin-1)
  void setClipboard(const char* text) {
    for (auto& s : sessions_) {
      s->clipboard = text != nullptr ? text : "";
      s->hasClipboard = true;
    }
  }

  /// Handles the network: call it frequently
  void loop() {
    // a callback might draw and by this call us again
    if (!active_ || inLoop_) return;
    inLoop_ = true;
    accept();
    // by index: resilient against changes by callbacks
    for (size_t i = 0; i < sessions_.size(); ++i) {
      Session& s = *sessions_[i];
      if (!s.closed && !s.connection->connected()) {
        if (s.state >= State::kMessage) {
          close(s, "disconnected", VNCLoggerClass::INFO);
        } else {
          close(s, "disconnected before the login was complete");
        }
      }
      if (!s.closed) receive(s);
      if (!s.closed && s.state >= State::kMessage) send(s);
      if (!s.closed && s.state < State::kMessage &&
          millis() - s.since > kHandshakeTimeoutMs)
        close(s, "handshake timeout");
    }
    removeClosed();
    inLoop_ = false;
  }

 private:
  static constexpr size_t kTile = VNCFrameBuffer::kTile;
  static constexpr size_t kRectHeader = 12;
  /// The biggest unit that is written at once: a rectangle header and a raw
  /// tile with 32 bits per pixel
  static constexpr size_t kMaxUnit = kRectHeader + 1 + kTile * kTile * 4;
  static_assert(TINYVNC_TX_BUFFER_SIZE >= kMaxUnit,
                "TINYVNC_TX_BUFFER_SIZE is too small");
  /// Long enough to enter the password
  static constexpr uint32_t kHandshakeTimeoutMs = 120000;
  static constexpr int kMaxAuthFailures = 5;
  static constexpr size_t kMinFreeBlock = 20000;
  static constexpr uint32_t kAuthBlockMs = 10000;

  enum class State : uint8_t {
    kVersion,
    kSecurity,
    kAuth,
    kClientInit,
    // normal operation from here
    kMessage,
    kMessageBody,
    kEncodings,
    kCutText,
  };

  /// Area in tiles
  struct Rect {
    uint16_t x, y, w, h;
  };

  struct Session {
    std::unique_ptr<VNCConnection> connection;
    State state = State::kVersion;
    bool closed = false;
    uint32_t since = 0;
    int minorVersion = 8;
    uint8_t challenge[16];

    // input
    uint8_t rx[24];
    size_t have = 0;
    size_t need = 0;
    uint32_t remaining = 0;  // encodings or clipboard bytes
    std::string cutText;
    uint8_t buttons = 0;
    VNCPointerEvent pointer;

    // properties of the viewer. Changes are applied with the next update.
    RFBPixelFormat format;
    bool newFormat = false;
    bool hextile = false;
    bool encodingFound = false;
    bool canResize = false;
    bool canCursor = false;

    // output that is waiting
    std::vector<uint8_t> dirty;  // a bit for each tile
    bool requested = false;
    Rect requestedArea = {0, 0, 0, 0};
    bool sendCursor = false;
    bool resized = false;
    bool bell = false;
    bool hasClipboard = false;
    std::string clipboard;

    // the update that is being sent
    bool updating = false;
    bool useHextile = false;
    PixelEncoder encoder;
    Rect rects[TINYVNC_MAX_RECTS];
    size_t rectCount = 0;
    size_t rect = 0;
    size_t x = 0, y = 0;  // pixel position in the rectangle

    void mark(const VNCFrameBuffer& frame, size_t tx, size_t ty) {
      const size_t i = ty * frame.tilesX() + tx;
      if (i / 8 < dirty.size()) dirty[i / 8] |= uint8_t(1 << (i % 8));
    }
    bool isMarked(const VNCFrameBuffer& frame, size_t tx, size_t ty) const {
      const size_t i = ty * frame.tilesX() + tx;
      return dirty[i / 8] >> (i % 8) & 1;
    }
    void unmark(const VNCFrameBuffer& frame, size_t tx, size_t ty) {
      const size_t i = ty * frame.tilesX() + tx;
      dirty[i / 8] &= uint8_t(~(1 << (i % 8)));
    }
    void markAll(const VNCFrameBuffer& frame) {
      dirty.assign((frame.tilesX() * frame.tilesY() + 7) / 8, 0xFF);
    }
    void expect(State next, size_t bytes) {
      state = next;
      have = 0;
      need = bytes;
    }
  };

  VNCListener& listener_;
  VNCFrameBuffer frame_;
  PixelSource source_;
  VNCPixelOrder sourceOrder_ = VNCPixelOrder::kNative;
  std::string password_;
  std::string name_ = "TinyVNC";
  std::vector<std::unique_ptr<Session>> sessions_;
  std::vector<VNCEventHandler*> handlers_;
  size_t maxClients_ = TINYVNC_MAX_CLIENTS;
  uint32_t budgetMs_ = 20;
  bool viewOnly_ = false;
  bool alwaysShared_ = false;
  bool active_ = false;
  bool inLoop_ = false;
  bool inactiveLogged_ = false;
  bool blockLogged_ = false;
  int authFailures_ = 0;
  uint32_t blockedSince_ = 0;
  // Shared by all sessions: it is always flushed before the next one is
  // processed
  uint8_t tx_[TINYVNC_TX_BUFFER_SIZE];
  size_t txLen_ = 0;

  // --- pixels --------------------------------------------------------------

  static void toBigEndian(uint16_t* pixels, size_t n, VNCPixelOrder order) {
    if (order == VNCPixelOrder::kBigEndian) return;
    for (size_t i = 0; i < n; ++i)
      putU16(reinterpret_cast<uint8_t*>(pixels + i), pixels[i]);
  }

  bool allocate(size_t width, size_t height) {
    if (frame_.begin(width, height, !source_)) {
#if defined(ESP32)
      // the application and the network need memory as well
      const size_t block = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
      if (block < kMinFreeBlock)
        VNCLogger.log(VNCLoggerClass::WARN,
                      "only %u bytes of memory left (max block %u): use PSRAM "
                      "or a smaller screen",
                      unsigned(heap_caps_get_free_size(MALLOC_CAP_8BIT)),
                      unsigned(block));
#endif
      return true;
    }
    const bool valid =
        width > 0 && height > 0 && width <= 0xFFFF && height <= 0xFFFF;
    VNCLogger.log(VNCLoggerClass::ERROR, "%s: %ux%u",
                  valid ? "not enough memory for the screen"
                        : "invalid screen size",
                  unsigned(width), unsigned(height));
    return false;
  }

  /// Logs only once that the output gets lost
  bool checkActive() {
    if (!active_ && !inactiveLogged_) {
      inactiveLogged_ = true;
      VNCLogger.log(VNCLoggerClass::WARN,
                    "output ignored: the server is not started");
    }
    return active_;
  }

  void markTile(size_t tx, size_t ty) {
    for (auto& s : sessions_) s->mark(frame_, tx, ty);
  }

  template <typename Read>
  void writeArea(size_t x, size_t y, size_t w, size_t h, Read read) {
    if (!checkActive()) return;
    if (source_) {
      // the callback provides the pixels later
      invalidate(x, y, w, h);
    } else {
      frame_.write(x, y, w, h, read,
                   [this](size_t tx, size_t ty) { markTile(tx, ty); });
    }
  }

  /// Provides an area of the screen as big endian RGB565
  void readPixels(size_t x, size_t y, size_t w, size_t h, uint16_t* out) {
    if (source_) {
      source_(x, y, w, h, out);
      toBigEndian(out, w * h, sourceOrder_);
    } else {
      for (size_t i = 0; i < h; ++i)
        memcpy(out + i * w, frame_.line(y + i) + x, w * 2);
    }
  }

  // --- connections --------------------------------------------------------

  void accept() {
    std::unique_ptr<VNCConnection> connection = listener_.accept();
    if (!connection) return;
    if (authFailures_ >= kMaxAuthFailures) {
      // slow down the guessing of passwords
      if (millis() - blockedSince_ < kAuthBlockMs) {
        if (!blockLogged_)
          VNCLogger.log(VNCLoggerClass::WARN,
                        "connections rejected for %u s: too many wrong "
                        "passwords",
                        unsigned(kAuthBlockMs / 1000));
        blockLogged_ = true;
        connection->stop();
        return;
      }
      authFailures_ = 0;
      blockLogged_ = false;
    }
    if (sessions_.size() >= maxClients_ && !dropUnauthenticated()) {
      // A viewer that requests an exclusive session replaces the others, but
      // we know this only later: so accept one more for the handshake
      if (sessions_.size() > maxClients_) {
        VNCLogger.log(VNCLoggerClass::WARN,
                      "connection rejected: too many viewers");
        connection->stop();
        return;
      }
    }
    std::unique_ptr<Session> s(new Session());
    s->connection = std::move(connection);
    s->since = millis();
    s->markAll(frame_);
    s->expect(State::kVersion, 12);
    putText("RFB 003.008\n");
    flush(*s);
    sessions_.push_back(std::move(s));
  }

  /// Makes room by closing the oldest connection that did not log in
  bool dropUnauthenticated() {
    for (auto it = sessions_.begin(); it != sessions_.end(); ++it) {
      if ((*it)->state < State::kMessage) {
        close(**it, "replaced by a new connection");
        sessions_.erase(it);
        return true;
      }
    }
    return false;
  }

  void close(Session& s, const char* reason,
             VNCLoggerClass::Level level = VNCLoggerClass::WARN) {
    if (s.closed) return;
    VNCLogger.log(level, "connection closed: %s", reason);
    s.connection->stop();
    s.closed = true;
    s.updating = false;
    if (s.state >= State::kMessage) {
      // nothing stays pressed
      if (s.buttons != 0) {
        s.pointer.buttons = 0;
        notifyPointer(s.pointer);
      }
      notifyClients();
    }
  }

  void removeClosed() {
    for (size_t i = sessions_.size(); i-- > 0;)
      if (sessions_[i]->closed) sessions_.erase(sessions_.begin() + i);
  }

  void notifyClients() {
    const size_t count = clients();
    for (VNCEventHandler* handler : handlers_) handler->onClients(count);
    if (onClients) onClients(count);
  }

  void notifyPointer(const VNCPointerEvent& event) {
    for (VNCEventHandler* handler : handlers_) handler->onPointer(event);
    if (onPointer) onPointer(event);
  }

  // --- input --------------------------------------------------------------

  void receive(Session& s) {
    // limited, so that a flood of messages can't block the application
    for (int i = 0; i < 256 && !s.closed; ++i) {
      const int available = s.connection->available();
      if (available <= 0) return;
      if (s.state == State::kCutText) {
        uint8_t text[64];
        size_t n = size_t(available);
        if (n > sizeof(text)) n = sizeof(text);
        if (n > s.remaining) n = s.remaining;
        const int len = s.connection->read(text, n);
        if (len <= 0) return;
        for (int j = 0; j < len && s.cutText.size() < TINYVNC_MAX_CLIPBOARD;
             ++j)
          s.cutText += char(text[j]);
        s.remaining -= uint32_t(len);
        if (s.remaining == 0) endCutText(s);
        continue;
      }
      size_t n = s.need - s.have;
      if (n > size_t(available)) n = size_t(available);
      const int len = s.connection->read(s.rx + s.have, n);
      if (len <= 0) return;
      s.have += size_t(len);
      if (s.have == s.need) process(s);
    }
  }

  void process(Session& s) {
    switch (s.state) {
      case State::kVersion:
        onVersion(s);
        break;
      case State::kSecurity:
        if (s.rx[0] != uint8_t(security())) {
          close(s, "security type not supported");
        } else {
          beginSecurity(s);
        }
        break;
      case State::kAuth:
        onAuth(s);
        break;
      case State::kClientInit:
        onClientInit(s);
        break;
      case State::kMessage:
        onMessage(s);
        break;
      case State::kMessageBody:
        onMessageBody(s);
        break;
      case State::kEncodings:
        onEncoding(s, static_cast<int32_t>(getU32(s.rx)));
        break;
      case State::kCutText:
        break;  // see receive()
    }
  }

  RFBSecurity security() const {
    return password_.empty() ? RFBSecurity::kNone : RFBSecurity::kVNCAuth;
  }

  void onVersion(Session& s) {
    if (memcmp(s.rx, "RFB 003.", 8) != 0) {
      close(s, "not a VNC viewer");
      return;
    }
    // anything else than 3.7 and 3.8 must be handled like 3.3; the Apple
    // viewer announces 3.889, which is a 3.8
    const int minor = (s.rx[8] - '0') * 100 + (s.rx[9] - '0') * 10 +
                      (s.rx[10] - '0');
    s.minorVersion = minor >= 8 ? 8 : minor == 7 ? 7 : 3;
    if (s.minorVersion == 3) {
      putU32Tx(uint32_t(security()));  // decided by the server
      beginSecurity(s);
    } else {
      put(1);
      put(uint8_t(security()));
      s.expect(State::kSecurity, 1);
      flush(s);
    }
  }

  void beginSecurity(Session& s) {
    if (security() == RFBSecurity::kNone) {
      if (s.minorVersion >= 8) putU32Tx(0);  // result: ok
      s.expect(State::kClientInit, 1);
    } else {
      fillRandom(s.challenge, sizeof(s.challenge));
      putBytes(s.challenge, sizeof(s.challenge));
      s.expect(State::kAuth, 16);
    }
    flush(s);
  }

  void onAuth(Session& s) {
    uint8_t expected[16];
    vncAuthResponse(password_.c_str(), s.challenge, expected);
    uint8_t diff = 0;
    for (size_t i = 0; i < sizeof(expected); ++i) diff |= expected[i] ^ s.rx[i];
    if (diff == 0) {
      authFailures_ = 0;
      putU32Tx(0);
      s.expect(State::kClientInit, 1);
      flush(s);
      return;
    }
    if (++authFailures_ >= kMaxAuthFailures) blockedSince_ = millis();
    putU32Tx(1);
    if (s.minorVersion >= 8) {
      const char* reason = "Wrong password";
      putU32Tx(uint32_t(strlen(reason)));
      putText(reason);
    }
    flush(s);
    close(s, "wrong password");
  }

  void onClientInit(Session& s) {
    const bool shared = s.rx[0] != 0 || alwaysShared_;
    if (!shared) {
      for (auto& other : sessions_)
        if (other.get() != &s && other->state >= State::kMessage)
          close(*other, "replaced by an exclusive viewer",
                VNCLoggerClass::INFO);
    } else if (clients() >= maxClients_) {
      close(s, "too many viewers");
      return;
    }
    uint8_t init[4 + RFBPixelFormat::kSize];
    putU16(init, uint16_t(frame_.width()));
    putU16(init + 2, uint16_t(frame_.height()));
    s.format.write(init + 4);
    putBytes(init, sizeof(init));
    size_t len = name_.size();
    if (len > 255) len = 255;
    putU32Tx(uint32_t(len));
    putBytes(reinterpret_cast<const uint8_t*>(name_.data()), len);
    s.resized = false;  // it got the actual size
    s.expect(State::kMessage, 1);
    flush(s);
    if (s.closed) return;
    VNCLogger.log(VNCLoggerClass::INFO, "viewer connected");
    notifyClients();
  }

  void onMessage(Session& s) {
    // the type has been received: get the rest
    switch (RFBClientMessage(s.rx[0])) {
      case RFBClientMessage::kSetPixelFormat:
        return expectBody(s, 20);
      case RFBClientMessage::kSetEncodings:
        return expectBody(s, 4);
      case RFBClientMessage::kFramebufferUpdateRequest:
        return expectBody(s, 10);
      case RFBClientMessage::kKeyEvent:
        return expectBody(s, 8);
      case RFBClientMessage::kPointerEvent:
        return expectBody(s, 6);
      case RFBClientMessage::kClientCutText:
        return expectBody(s, 8);
    }
    close(s, "unknown message");
  }

  /// size includes the message type that we already have
  void expectBody(Session& s, size_t size) {
    s.state = State::kMessageBody;
    s.need = size;
  }

  void onMessageBody(Session& s) {
    const uint8_t* p = s.rx;
    const RFBClientMessage type = RFBClientMessage(p[0]);
    // the callbacks below might close the session
    switch (type) {
      case RFBClientMessage::kSetPixelFormat: {
        RFBPixelFormat format;
        format.read(p + 4);
        if (!format.isValid()) {
          close(s, "pixel format not supported");
          return;
        }
        s.format = format;
        s.newFormat = true;
        s.sendCursor = s.canCursor;
        break;
      }
      case RFBClientMessage::kSetEncodings:
        s.remaining = getU16(p + 2);
        s.hextile = s.encodingFound = s.canResize = s.canCursor = false;
        if (s.remaining > 0) {
          s.expect(State::kEncodings, 4);
          return;
        }
        break;
      case RFBClientMessage::kFramebufferUpdateRequest:
        onUpdateRequest(s);
        break;
      case RFBClientMessage::kKeyEvent: {
        const bool down = p[1] != 0;
        const uint32_t keysym = getU32(p + 4);
        s.expect(State::kMessage, 1);
        if (viewOnly_) return;
        for (VNCEventHandler* handler : handlers_) handler->onKey(keysym, down);
        if (onKey) onKey(keysym, down);
        return;
      }
      case RFBClientMessage::kPointerEvent:
        onPointerMessage(s);
        break;
      case RFBClientMessage::kClientCutText:
        s.remaining = getU32(p + 4);
        s.cutText.clear();
        if (s.remaining > TINYVNC_MAX_CLIPBOARD && !viewOnly_ && onClipboard)
          VNCLogger.log(VNCLoggerClass::WARN,
                        "clipboard truncated from %lu to %u characters",
                        static_cast<unsigned long>(s.remaining),
                        unsigned(TINYVNC_MAX_CLIPBOARD));
        if (s.remaining > 0) {
          s.expect(State::kCutText, 0);
        } else {
          endCutText(s);
        }
        return;
    }
    s.expect(State::kMessage, 1);
  }

  void onEncoding(Session& s, int32_t encoding) {
    switch (RFBEncoding(encoding)) {
      // the viewer lists the encodings in the order of its preference, but
      // raw is only used if there is nothing better
      case RFBEncoding::kRaw:
        break;
      case RFBEncoding::kHextile:
        s.hextile = true;
        break;
      case RFBEncoding::kDesktopSize:
        s.canResize = true;
        break;
      case RFBEncoding::kCursor:
        s.canCursor = s.sendCursor = true;
        break;
    }
    if (--s.remaining > 0) {
      s.expect(State::kEncodings, 4);
    } else {
      s.expect(State::kMessage, 1);
    }
  }

  void onUpdateRequest(Session& s) {
    const bool incremental = s.rx[1] != 0;
    size_t x0 = getU16(s.rx + 2);
    size_t y0 = getU16(s.rx + 4);
    size_t x1 = x0 + getU16(s.rx + 6);
    size_t y1 = y0 + getU16(s.rx + 8);
    if (x1 > frame_.width()) x1 = frame_.width();
    if (y1 > frame_.height()) y1 = frame_.height();
    Rect area = {0, 0, 0, 0};
    if (x0 < x1 && y0 < y1) {
      area.x = uint16_t(x0 / kTile);
      area.y = uint16_t(y0 / kTile);
      area.w = uint16_t((x1 - 1) / kTile + 1 - area.x);
      area.h = uint16_t((y1 - 1) / kTile + 1 - area.y);
    }
    if (!incremental) {
      for (size_t ty = area.y; ty < size_t(area.y + area.h); ++ty)
        for (size_t tx = area.x; tx < size_t(area.x + area.w); ++tx)
          s.mark(frame_, tx, ty);
    }
    if (s.requested && s.requestedArea.w > 0 && area.w > 0) {
      // not answered yet: extend the area
      const Rect& r = s.requestedArea;
      const uint16_t right = max16(r.x + r.w, area.x + area.w);
      const uint16_t bottom = max16(r.y + r.h, area.y + area.h);
      if (r.x < area.x) area.x = r.x;
      if (r.y < area.y) area.y = r.y;
      area.w = uint16_t(right - area.x);
      area.h = uint16_t(bottom - area.y);
    } else if (area.w == 0 && s.requested) {
      area = s.requestedArea;
    }
    s.requestedArea = area;
    s.requested = true;
  }

  static uint16_t max16(int a, int b) { return uint16_t(a > b ? a : b); }

  void onPointerMessage(Session& s) {
    if (viewOnly_ || frame_.width() == 0) return;
    const uint8_t before = s.buttons;
    s.buttons = s.rx[1];
    size_t x = getU16(s.rx + 2);
    size_t y = getU16(s.rx + 4);
    if (x >= frame_.width()) x = frame_.width() - 1;
    if (y >= frame_.height()) y = frame_.height() - 1;
    s.pointer.x = uint16_t(x);
    s.pointer.y = uint16_t(y);
    s.pointer.buttons = s.buttons;
    const VNCPointerEvent event = s.pointer;
    // each step of the wheel is a click of a button
    const uint8_t pressed = uint8_t(s.buttons & ~before);
    notifyPointer(event);
    if (pressed & (kButtonWheelUp | kButtonWheelDown)) {
      for (VNCEventHandler* handler : handlers_)
        handler->onWheel(event.x, event.y, pressed & kButtonWheelUp ? 1 : -1);
    }
  }

  void endCutText(Session& s) {
    s.expect(State::kMessage, 1);
    if (!viewOnly_ && onClipboard) onClipboard(s.cutText.c_str());
    s.cutText = std::string();
  }

  // --- output -------------------------------------------------------------

  void send(Session& s) {
    if (!s.connection->writable()) return;
    const uint32_t start = millis();
    // other messages are not possible in the middle of an update
    if (!s.updating) {
      sendMessages(s);
      if (s.closed || !s.requested) return;
      if (!beginUpdate(s)) return;
    }
    while (s.updating && !s.closed) {
      if (sizeof(tx_) - txLen_ < kMaxUnit) {
        flush(s);
        if (s.closed || millis() - start >= budgetMs_ ||
            !s.connection->writable())
          break;
      }
      putUnit(s);
    }
    flush(s);
  }

  void sendMessages(Session& s) {
    if (s.bell) {
      s.bell = false;
      put(uint8_t(RFBServerMessage::kBell));
      flush(s);
    }
    if (s.hasClipboard) {
      s.hasClipboard = false;
      uint8_t header[8] = {uint8_t(RFBServerMessage::kServerCutText)};
      putU32(header + 4, uint32_t(s.clipboard.size()));
      putBytes(header, sizeof(header));
      flush(s);
      if (!s.closed && !s.clipboard.empty() &&
          s.connection->write(
              reinterpret_cast<const uint8_t*>(s.clipboard.data()),
              s.clipboard.size()) != s.clipboard.size())
        close(s, "write failed");
      s.clipboard = std::string();
    }
  }

  /// Starts an update if there is something to send
  bool beginUpdate(Session& s) {
    if (s.resized) {
      // on its own: the viewer must allocate the new screen first
      s.resized = false;
      s.requested = false;
      s.markAll(frame_);
      putUpdateHeader(1);
      putRectHeader(0, 0, frame_.width(), frame_.height(),
                    RFBEncoding::kDesktopSize);
      flush(s);
      return false;
    }
    collectRects(s);
    if (s.rectCount == 0 && !s.sendCursor) return false;
    if (s.newFormat) {
      s.encoder.setFormat(s.format);
      s.newFormat = false;
    }
    s.useHextile = s.hextile;
    s.requested = false;
    s.requestedArea = {0, 0, 0, 0};
    putUpdateHeader(s.rectCount + (s.sendCursor ? 1 : 0));
    if (s.sendCursor) putCursor(s);
    s.sendCursor = false;
    s.rect = s.x = s.y = 0;
    s.updating = s.rectCount > 0;
    return true;
  }

  /// Combines the changed tiles of the requested area to rectangles
  void collectRects(Session& s) {
    s.rectCount = 0;
    const Rect area = s.requestedArea;
    size_t right = area.x + area.w;
    size_t bottom = area.y + area.h;
    // the screen might have become smaller
    if (right > frame_.tilesX()) right = frame_.tilesX();
    if (bottom > frame_.tilesY()) bottom = frame_.tilesY();
    for (size_t ty = area.y; ty < bottom; ++ty) {
      for (size_t tx = area.x; tx < right; ++tx) {
        if (!s.isMarked(frame_, tx, ty)) continue;
        size_t w = 1;
        while (tx + w < right && s.isMarked(frame_, tx + w, ty)) ++w;
        if (addRun(s, tx, ty, w)) {
          for (size_t i = 0; i < w; ++i) s.unmark(frame_, tx + i, ty);
        }
        tx += w;
      }
    }
  }

  bool addRun(Session& s, size_t tx, size_t ty, size_t w) {
    // continues a rectangle that ends in the line above?
    for (size_t i = s.rectCount; i-- > 0;) {
      Rect& r = s.rects[i];
      if (r.x == tx && r.w == w && size_t(r.y + r.h) == ty) {
        ++r.h;
        return true;
      }
    }
    if (s.rectCount >= TINYVNC_MAX_RECTS) return false;  // next update
    s.rects[s.rectCount++] = {uint16_t(tx), uint16_t(ty), uint16_t(w), 1};
    return true;
  }

  /// Sends the next piece of the current rectangle: a tile (hextile) or a part
  /// of a line (raw). There is room for kMaxUnit bytes.
  void putUnit(Session& s) {
    const Rect& r = s.rects[s.rect];
    const size_t left = r.x * kTile;
    const size_t top = r.y * kTile;
    size_t width = r.w * kTile;
    size_t height = r.h * kTile;
    if (left + width > frame_.width()) width = frame_.width() - left;
    if (top + height > frame_.height()) height = frame_.height() - top;
    if (s.x == 0 && s.y == 0) {
      putRectHeader(left, top, width, height,
                    s.useHextile ? RFBEncoding::kHextile : RFBEncoding::kRaw);
      s.encoder.beginHextile();
    }
    size_t w = s.useHextile ? kTile : kTile * kTile;
    size_t h = s.useHextile ? kTile : 1;
    if (w > width - s.x) w = width - s.x;
    if (h > height - s.y) h = height - s.y;

    uint16_t pixels[kTile * kTile];
    readPixels(left + s.x, top + s.y, w, h, pixels);
    uint8_t* out = tx_ + txLen_;
    if (s.useHextile) {
      out = s.encoder.putHextile(out, pixels, w, h);
    } else {
      for (size_t i = 0; i < w; ++i) out = s.encoder.put(out, pixels[i]);
    }
    txLen_ = size_t(out - tx_);

    s.x += w;
    if (s.x < width) return;
    s.x = 0;
    s.y += h;
    if (s.y < height) return;
    s.y = 0;
    if (++s.rect == s.rectCount) s.updating = false;
  }

  /// An arrow: without it many viewers show no pointer or just a dot
  void putCursor(Session& s) {
    static const char* const kArrow[] = {
        "X          ", "XX         ", "X.X        ", "X..X       ",
        "X...X      ", "X....X     ", "X.....X    ", "X......X   ",
        "X.......X  ", "X........X ", "X.....XXXXX", "X..X..X    ",
        "X.X X..X   ", "XX  X..X   ", "X    X..X  ", "     X..X  ",
        "      XX   "};
    constexpr size_t kW = 11;
    constexpr size_t kH = sizeof(kArrow) / sizeof(kArrow[0]);
    static_assert(kW * kH * 4 + 2 * kH + kRectHeader + 4 <= kMaxUnit,
                  "cursor does not fit into the transmit buffer");
    putRectHeader(0, 0, kW, kH, RFBEncoding::kCursor);
    uint8_t* out = tx_ + txLen_;
    for (size_t y = 0; y < kH; ++y)
      for (size_t x = 0; x < kW; ++x)
        out = s.encoder.put(out, kArrow[y][x] == '.' ? 0xFFFF : 0);
    for (size_t y = 0; y < kH; ++y) {
      uint16_t mask = 0;
      for (size_t x = 0; x < kW; ++x)
        if (kArrow[y][x] != ' ') mask |= uint16_t(0x8000 >> x);
      putU16(out, mask);
      out += 2;
    }
    txLen_ = size_t(out - tx_);
  }

  void putUpdateHeader(size_t rects) {
    uint8_t header[4] = {uint8_t(RFBServerMessage::kFramebufferUpdate), 0};
    putU16(header + 2, uint16_t(rects));
    putBytes(header, sizeof(header));
  }

  void putRectHeader(size_t x, size_t y, size_t w, size_t h,
                     RFBEncoding encoding) {
    uint8_t header[kRectHeader];
    putU16(header, uint16_t(x));
    putU16(header + 2, uint16_t(y));
    putU16(header + 4, uint16_t(w));
    putU16(header + 6, uint16_t(h));
    putU32(header + 8, uint32_t(encoding));
    putBytes(header, sizeof(header));
  }

  // The transmit buffer: all messages above are small enough
  void put(uint8_t value) { putBytes(&value, 1); }
  void putU32Tx(uint32_t value) {
    uint8_t data[4];
    putU32(data, value);
    putBytes(data, sizeof(data));
  }
  void putText(const char* text) {
    putBytes(reinterpret_cast<const uint8_t*>(text), strlen(text));
  }
  void putBytes(const uint8_t* data, size_t len) {
    if (len > sizeof(tx_) - txLen_) {
      VNCLogger.log(VNCLoggerClass::ERROR, "transmit buffer overflow");
      return;
    }
    memcpy(tx_ + txLen_, data, len);
    txLen_ += len;
  }

  void flush(Session& s) {
    const size_t len = txLen_;
    txLen_ = 0;
    if (len == 0 || s.closed) return;
    if (s.connection->write(tx_, len) != len) close(s, "write failed");
  }

  static void fillRandom(uint8_t* data, size_t len) {
#if defined(ESP32)
    esp_fill_random(data, len);
#elif !defined(ARDUINO)
    std::random_device device;
    for (size_t i = 0; i < len; ++i) data[i] = uint8_t(device());
#else
    // not predictable from the sequence of random() alone
    for (size_t i = 0; i < len; ++i)
      data[i] = uint8_t(::random(256) ^ micros());
#endif
  }
};

}  // namespace tinyvnc
