#pragma once
/**
 * @file VNCClient.h
 * @brief The client side of the RFB protocol: a VNC viewer.
 */
#include <Arduino.h>
#include <stdint.h>
#include <string.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "TinyGPU.h"
#include "TinyGPU/Drivers/DisplayDriver.h"
#include "TinyGPU/Input/TouchDriver.h"
#include "TinyVNC/Common/RFB.h"
#include "TinyVNC/Common/VNCAuth.h"
#include "TinyVNC/Common/VNCConnection.h"
#include "TinyVNC/Common/VNCLogger.h"
#include "TinyVNCConfig.h"

namespace tinyvnc {

/**
 * @brief VNC viewer (RFB protocol 3.3, 3.7 and 3.8, RFC 6143) which shows a
 * remote screen on a TinyGPU display and sends the touch input to it.
 *
 * The picture is written directly to the display in strips of up to 16 lines:
 * there is no copy of the screen, so it also works without PSRAM.
 *
 * @code
 *   VNCNetworkClient<WiFiClient> network;
 *   VNCClient client(network, board.display());
 *
 *   void setup() {
 *     // start WiFi and the board ...
 *     client.setTouch(board.touch());
 *     client.setPassword("secret");
 *     client.begin("192.168.1.39");
 *   }
 *
 *   void loop() { client.loop(); }
 * @endcode
 *
 * If the remote screen is bigger than the display it is scaled down; with
 * setScaleToFit(false) a part of it is shown in the original size: see
 * setOffset().
 *
 * loop() does not block, except while the connection is being established and
 * while a strip is written to the display.
 */
class VNCClient {
 public:
  using RGB565 = tinygpu::RGB565;

  /// The network and the display must outlive the client
  VNCClient(VNCConnector& network, tinygpu::DisplayDriver<RGB565>& display)
      : network_(network), display_(display) {}
  ~VNCClient() {
    onDisconnect = nullptr;  // the receiver might not exist any more
    end();
  }
  VNCClient(const VNCClient&) = delete;
  VNCClient& operator=(const VNCClient&) = delete;

  /// Password of the server (only the first 8 characters are relevant)
  void setPassword(const char* password) {
    password_ = password != nullptr ? password : "";
  }
  /// Touch driver used as mouse (the finger is the left button), or nullptr
  void setTouch(tinygpu::TouchDriver* touch) { touch_ = touch; }
  /// false = the other viewers of the server are disconnected (default true)
  void setShared(bool shared) { shared_ = shared; }
  /// Shrink a remote screen that is bigger than the display (default true)
  void setScaleToFit(bool scale) {
    scaleToFit_ = scale;
    changeView();
  }
  /// The remote position at the upper left corner of the display if the remote
  /// screen is not scaled and does not fit
  void setOffset(size_t x, size_t y) {
    offsetX_ = x;
    offsetY_ = y;
    changeView();
  }
  /// Time in ms after which a lost connection is established again: 0 = never.
  /// A wrong password etc. is not tried again.
  void setReconnect(uint32_t ms) { reconnectMs_ = ms; }
  /// Max. time in ms that a loop() call spends with receiving
  void setTimeBudget(uint32_t ms) { budgetMs_ = ms; }

  std::function<void()> onConnect;
  std::function<void(const char* reason)> onDisconnect;
  /// The display has been updated
  std::function<void()> onUpdate;
  std::function<void()> onBell;
  std::function<void(const char* text)> onClipboard;  // Latin-1

  /// Connects to the server. Returns false if there is no answer, but this is
  /// tried again by loop() (see setReconnect()). The login is done by loop().
  bool begin(const char* host, uint16_t port = TINYVNC_PORT) {
    end();
    if (host == nullptr || *host == 0) {
      error_ = "no host defined";
      VNCLogger.log(VNCLoggerClass::ERROR, "%s", error_.c_str());
      return false;
    }
    host_ = host;
    port_ = port;
    active_ = true;
    return connect();
  }

  void end() {
    active_ = false;
    disconnect("closed", true);
  }

  /// Handles the network and the touch screen: call it frequently
  void loop() {
    if (!active_ || inLoop_) return;
    inLoop_ = true;
    if (!connection_) {
      if (reconnectMs_ > 0 && !failed_ && millis() - since_ >= reconnectMs_)
        connect();
    } else {
      if (isConnected()) pollTouch();
      receive();
      if (connection_ && !isConnected() &&
          millis() - since_ > kHandshakeTimeoutMs)
        disconnect("handshake timeout");
    }
    inLoop_ = false;
  }

  /// True after a successful login
  bool isConnected() const {
    return connection_ != nullptr && state_ >= State::kMessage;
  }
  /// Reason why there is no connection
  const char* error() const { return error_.c_str(); }
  /// Properties of the remote screen
  const char* name() const { return name_.c_str(); }
  size_t width() const { return width_; }
  size_t height() const { return height_; }

  /// Sends a mouse event with a position on the display (see RFBButton)
  void sendPointer(int x, int y, uint8_t buttons) {
    if (!isConnected() || view_.outW == 0 || view_.outH == 0) return;
    const size_t dx = clamp(x - int(view_.x), view_.outW);
    const size_t dy = clamp(y - int(view_.y), view_.outH);
    uint8_t msg[6] = {uint8_t(RFBClientMessage::kPointerEvent), buttons};
    putU16(msg + 2, uint16_t(view_.sourceX(dx)));
    putU16(msg + 4, uint16_t(view_.sourceY(dy)));
    send(msg, sizeof(msg));
  }

  /// Sends a mouse wheel step at a position on the display
  void sendWheel(int x, int y, bool up) {
    sendPointer(x, y, up ? kButtonWheelUp : kButtonWheelDown);
    sendPointer(x, y, 0);
  }

  /// Sends that a key was pressed or released (see RFBKey)
  void sendKey(uint32_t keysym, bool down) {
    if (!isConnected()) return;
    uint8_t msg[8] = {uint8_t(RFBClientMessage::kKeyEvent), uint8_t(down)};
    putU32(msg + 4, keysym);
    send(msg, sizeof(msg));
  }

  /// Types a Latin-1 character, including new line, tab and backspace
  void type(char c) {
    uint32_t key = uint8_t(c);
    if (c == '\r') return;
    if (c == '\n') key = kKeyReturn;
    if (c == '\t') key = kKeyTab;
    if (c == '\b' || c == 0x7f) key = kKeyBackspace;
    if (c == 0x1b) key = kKeyEscape;
    sendKey(key, true);
    sendKey(key, false);
  }
  void type(const char* text) {
    while (*text != 0) type(*text++);
  }

  /// Sets the clipboard of the server (Latin-1)
  void sendClipboard(const char* text) {
    if (!isConnected() || text == nullptr) return;
    const size_t len = strlen(text);
    uint8_t msg[8] = {uint8_t(RFBClientMessage::kClientCutText)};
    putU32(msg + 4, uint32_t(len));
    send(msg, sizeof(msg));
    send(reinterpret_cast<const uint8_t*>(text), len);
  }

  /// Draws the complete screen again, e.g. after something else was shown
  void refresh() { changeView(); }

 private:
  static constexpr size_t kTile = 16;
  /// Pixels of an uncompressed line that are processed at once
  static constexpr size_t kRawPixels = 128;
  /// The biggest unit is a tile with 255 colored rectangles
  static constexpr size_t kMaxUnit = 255 * 4;
  static constexpr uint32_t kHandshakeTimeoutMs = 15000;

  enum class State : uint8_t {
    kVersion,
    kSecurity33,
    kSecurityCount,
    kSecurityTypes,
    kChallenge,
    kSecurityResult,
    kReasonLength,
    kReason,
    kServerInit,
    kName,
    // logged in from here
    kMessage,
    kUpdateHeader,
    kRectHeader,
    kRaw,
    kTileFlags,
    kTileRaw,
    kTileColors,
    kTileSubrects,
    kColourMapHeader,
    kSkip,
    kCutTextHeader,
    kCutText,
  };

  /// Which part of the remote screen is shown where: a remote pixel is shown
  /// at x + (its position - fromX) * outW / fromW
  struct View {
    size_t x = 0, y = 0;             // position on the display
    size_t outW = 0, outH = 0;       // size on the display
    size_t fromX = 0, fromY = 0;     // position on the remote screen
    size_t fromW = 0, fromH = 0;     // size on the remote screen

    size_t sourceX(size_t dx) const { return fromX + dx * fromW / outW; }
    size_t sourceY(size_t dy) const { return fromY + dy * fromH / outH; }
    /// The first output pixel whose source is >= sx
    size_t outX(size_t sx) const { return out(sx, fromX, fromW, outW); }
    size_t outY(size_t sy) const { return out(sy, fromY, fromH, outH); }

   private:
    static size_t out(size_t s, size_t from, size_t fromSize, size_t outSize) {
      if (s <= from) return 0;
      if (s >= from + fromSize) return outSize;
      return ((s - from) * outSize + fromSize - 1) / fromSize;
    }
  };

  VNCConnector& network_;
  tinygpu::DisplayDriver<RGB565>& display_;
  tinygpu::TouchDriver* touch_ = nullptr;
  std::unique_ptr<VNCConnection> connection_;
  std::string host_;
  uint16_t port_ = TINYVNC_PORT;
  std::string password_;
  std::string name_;
  std::string error_;
  bool shared_ = true;
  bool scaleToFit_ = true;
  size_t offsetX_ = 0;
  size_t offsetY_ = 0;
  uint32_t reconnectMs_ = 5000;
  uint32_t budgetMs_ = 20;

  bool active_ = false;
  bool inLoop_ = false;
  bool failed_ = false;  // trying again is pointless
  uint32_t since_ = 0;   // of the last attempt to connect

  // input: need bytes must be available in the buffer for the next step
  State state_ = State::kVersion;
  uint8_t rx_[kMaxUnit * 2];
  size_t rxPos_ = 0;
  size_t rxLen_ = 0;
  size_t need_ = 0;
  uint32_t remaining_ = 0;
  std::string text_;
  int minorVersion_ = 8;

  // remote screen
  size_t width_ = 0;
  size_t height_ = 0;
  View view_;
  bool viewChanged_ = false;

  // the update that is being received
  bool inUpdate_ = false;
  size_t rects_ = 0;
  size_t rectX_ = 0, rectY_ = 0, rectW_ = 0, rectH_ = 0;
  size_t x_ = 0, y_ = 0;  // position in the rectangle
  uint8_t flags_ = 0;
  uint8_t subrects_ = 0;
  uint16_t background_ = 0;
  uint16_t foreground_ = 0;
  uint16_t tile_[kTile * kTile];
  // up to 16 lines of the rectangle as shown on the display
  tinygpu::Surface<RGB565> strip_{1, 1, tinygpu::FontRGB565};
  bool memoryLogged_ = false;   // log a problem only once
  bool displayLogged_ = false;
  size_t stripX_ = 0, stripY_ = 0, stripW_ = 0, stripH_ = 0;

  // touch
  bool touched_ = false;
  tinygpu::Point point_;

  static size_t clamp(int value, size_t size) {
    return value < 0 ? 0 : size_t(value) >= size ? size - 1 : size_t(value);
  }

  // --- connection ---------------------------------------------------------

  bool connect() {
    failed_ = false;
    connection_ = network_.connect(host_.c_str(), port_);
    since_ = millis();  // after it: a failing attempt might take some time
    if (!connection_) {
      error_ = "no answer from the server";
      VNCLogger.log(
          reconnectMs_ > 0 ? VNCLoggerClass::WARN : VNCLoggerClass::ERROR,
          "%s %s:%u", error_.c_str(), host_.c_str(), unsigned(port_));
      return false;
    }
    error_.clear();
    rxPos_ = rxLen_ = 0;
    touched_ = false;
    inUpdate_ = false;
    viewChanged_ = false;
    name_.clear();
    expect(State::kVersion, 12);
    return true;
  }

  /// final: don't try to connect again
  void disconnect(const char* reason, bool final = false) {
    if (!connection_) return;
    const std::string text = reason;  // it might be in a buffer of ours
    // the application has called end(), or: is it tried again?
    const VNCLoggerClass::Level level = !active_ ? VNCLoggerClass::INFO
                                        : final  ? VNCLoggerClass::ERROR
                                                 : VNCLoggerClass::WARN;
    VNCLogger.log(level, "disconnected: %s", text.c_str());
    connection_->stop();
    connection_.reset();
    inUpdate_ = false;
    failed_ = final;
    since_ = millis();
    error_ = text;
    if (onDisconnect) onDisconnect(text.c_str());
  }

  void send(const uint8_t* data, size_t len) {
    if (connection_ && len > 0 && connection_->write(data, len) != len)
      disconnect("write failed");
  }

  void expect(State state, size_t bytes) {
    state_ = state;
    need_ = bytes;
  }

  void receive() {
    const uint32_t start = millis();
    while (connection_) {
      // process what we have
      while (connection_ && rxLen_ - rxPos_ >= need_) {
        const uint8_t* data = rx_ + rxPos_;
        rxPos_ += need_;
        process(data, need_);
      }
      if (!connection_ || millis() - start >= budgetMs_) return;
      // get more
      if (rxPos_ > 0) {
        memmove(rx_, rx_ + rxPos_, rxLen_ - rxPos_);
        rxLen_ -= rxPos_;
        rxPos_ = 0;
      }
      const int available = connection_->available();
      if (available <= 0) {
        if (!connection_->connected()) disconnect("connection lost");
        return;
      }
      size_t n = sizeof(rx_) - rxLen_;
      if (n > size_t(available)) n = size_t(available);
      const int len = connection_->read(rx_ + rxLen_, n);
      if (len <= 0) return;
      rxLen_ += size_t(len);
    }
  }

  void process(const uint8_t* p, size_t len) {
    switch (state_) {
      // login
      case State::kVersion:
        return onVersion(p);
      case State::kSecurity33: {
        const uint32_t type = getU32(p);
        if (type == 0) return expect(State::kReasonLength, 4);
        return onSecurity(type > 255 ? 0 : uint8_t(type));
      }
      case State::kSecurityCount:
        if (p[0] == 0) return expect(State::kReasonLength, 4);
        return expect(State::kSecurityTypes, p[0]);
      case State::kSecurityTypes:
        return onSecurityTypes(p, len);
      case State::kChallenge:
        return onChallenge(p);
      case State::kSecurityResult:
        if (getU32(p) == 0) return sendClientInit();
        if (minorVersion_ >= 8) return expect(State::kReasonLength, 4);
        return disconnect("wrong password", true);
      case State::kReasonLength:
        text_.clear();
        remaining_ = getU32(p);
        if (remaining_ == 0)
          return disconnect("rejected by the server", true);
        return expectText(State::kReason);
      case State::kReason:
        if (collectText(p, len, 100)) return disconnect(text_.c_str(), true);
        return expectText(State::kReason);
      case State::kServerInit:
        width_ = getU16(p);
        height_ = getU16(p + 2);
        remaining_ = getU32(p + 20);
        text_.clear();
        if (width_ == 0 || height_ == 0)
          return disconnect("the remote screen is empty", true);
        if (remaining_ == 0) return onLogin();
        return expectText(State::kName);
      case State::kName:
        if (collectText(p, len, 100)) return onLogin();
        return expectText(State::kName);

      // messages
      case State::kMessage:
        return onMessage(RFBServerMessage(p[0]));
      case State::kUpdateHeader:
        rects_ = getU16(p + 1);
        inUpdate_ = true;
        return nextRect();
      case State::kRectHeader:
        return onRect(p);
      case State::kRaw:
        return onRaw(p, len);
      case State::kTileFlags:
        return onTileFlags(p[0]);
      case State::kTileRaw:
        memcpy(tile_, p, len);
        return endTile();
      case State::kTileColors:
        return onTileColors(p);
      case State::kTileSubrects:
        return onTileSubrects(p);
      case State::kColourMapHeader:  // not used with true color
        remaining_ = uint32_t(getU16(p + 3)) * 6;
        return skip();
      case State::kSkip:
        remaining_ -= uint32_t(len);
        return skip();
      case State::kCutTextHeader:
        remaining_ = getU32(p + 3);
        text_.clear();
        if (remaining_ > TINYVNC_MAX_CLIPBOARD && onClipboard)
          VNCLogger.log(VNCLoggerClass::WARN,
                        "clipboard truncated from %lu to %u characters",
                        static_cast<unsigned long>(remaining_),
                        unsigned(TINYVNC_MAX_CLIPBOARD));
        if (remaining_ > 0) return expectText(State::kCutText);
        return endCutText();
      case State::kCutText:
        if (collectText(p, len, TINYVNC_MAX_CLIPBOARD)) return endCutText();
        return expectText(State::kCutText);
    }
  }

  // Text of any length is processed in pieces, and only its start is kept
  void expectText(State state) {
    expect(state, remaining_ < 64 ? remaining_ : 64);
  }
  bool collectText(const uint8_t* p, size_t len, size_t max) {
    for (size_t i = 0; i < len && text_.size() < max; ++i) text_ += char(p[i]);
    remaining_ -= uint32_t(len);
    return remaining_ == 0;
  }

  void skip() {
    if (remaining_ == 0) return expect(State::kMessage, 1);
    expect(State::kSkip, remaining_ < 512 ? remaining_ : 512);
  }

  // --- login --------------------------------------------------------------

  void onVersion(const uint8_t* p) {
    if (memcmp(p, "RFB ", 4) != 0 || p[7] != '.')
      return disconnect("not a VNC server", true);
    // Some servers announce higher versions, e.g. 3.889 (Apple) or 5.0
    // (RealVNC): they all support 3.8
    const int version = number(p + 4) * 1000 + number(p + 8);
    minorVersion_ = version >= 3008 ? 8 : version == 3007 ? 7 : 3;
    char reply[] = "RFB 003.00x\n";
    reply[10] = char('0' + minorVersion_);
    send(reinterpret_cast<const uint8_t*>(reply), 12);
    if (minorVersion_ == 3) {
      expect(State::kSecurity33, 4);
    } else {
      expect(State::kSecurityCount, 1);
    }
  }

  static int number(const uint8_t* p) {
    return (p[0] - '0') * 100 + (p[1] - '0') * 10 + (p[2] - '0');
  }

  void onSecurityTypes(const uint8_t* types, size_t count) {
    uint8_t type = 0;
    for (size_t i = 0; i < count; ++i) {
      if (types[i] == uint8_t(RFBSecurity::kNone)) type = types[i];
      if (types[i] == uint8_t(RFBSecurity::kVNCAuth) && type == 0)
        type = types[i];
    }
    if (type != 0) send(&type, 1);
    onSecurity(type);
  }

  void onSecurity(uint8_t type) {
    if (type == uint8_t(RFBSecurity::kNone)) {
      if (minorVersion_ < 8) return sendClientInit();
      return expect(State::kSecurityResult, 4);
    }
    if (type != uint8_t(RFBSecurity::kVNCAuth))
      return disconnect("the server requires an unsupported security type",
                        true);
    if (password_.empty()) return disconnect("password required", true);
    expect(State::kChallenge, 16);
  }

  void onChallenge(const uint8_t* challenge) {
    uint8_t response[16];
    vncAuthResponse(password_.c_str(), challenge, response);
    send(response, sizeof(response));
    expect(State::kSecurityResult, 4);
  }

  void sendClientInit() {
    const uint8_t shared = shared_ ? 1 : 0;
    send(&shared, 1);
    expect(State::kServerInit, 24);
  }

  void onLogin() {
    name_ = text_;
    // The default is the format in which RGB565 is stored: no conversion
    uint8_t format[4 + RFBPixelFormat::kSize] = {
        uint8_t(RFBClientMessage::kSetPixelFormat)};
    RFBPixelFormat().write(format + 4);
    send(format, sizeof(format));

    // CopyRect would need a copy of the screen. Cursor is not in the list, so
    // the server draws the mouse pointer.
    const RFBEncoding encodings[] = {RFBEncoding::kHextile, RFBEncoding::kRaw,
                                     RFBEncoding::kDesktopSize};
    constexpr size_t kCount = sizeof(encodings) / sizeof(encodings[0]);
    uint8_t msg[4 + 4 * kCount] = {uint8_t(RFBClientMessage::kSetEncodings)};
    putU16(msg + 2, kCount);
    for (size_t i = 0; i < kCount; ++i)
      putU32(msg + 4 + 4 * i, uint32_t(encodings[i]));
    send(msg, sizeof(msg));

    expect(State::kMessage, 1);
    updateView();
    requestUpdate(false);
    if (!connection_) return;
    VNCLogger.log(VNCLoggerClass::INFO, "connected to %s (%ux%u)", name_.c_str(),
                               unsigned(width_), unsigned(height_));
    if (onConnect) onConnect();
  }

  // --- screen -------------------------------------------------------------

  /// Uses the changed settings: at once or after the current update
  void changeView() {
    if (!isConnected()) return;
    if (inUpdate_) {
      viewChanged_ = true;
    } else {
      updateView();
      requestUpdate(false);
    }
  }

  /// Calculates which part of the remote screen is shown where
  void updateView() {
    viewChanged_ = false;
    const size_t dw = display_.width();
    const size_t dh = display_.height();
    View v;
    if (dw == 0 || dh == 0) {
      VNCLogger.log(VNCLoggerClass::ERROR,
                    "the display has no size: is it started?");
      view_ = v;
      return;
    }
    if (scaleToFit_ && (width_ > dw || height_ > dh)) {
      v.fromW = width_;
      v.fromH = height_;
      // keep the aspect ratio
      if (width_ * dh > height_ * dw) {
        v.outW = dw;
        v.outH = height_ * dw / width_;
      } else {
        v.outH = dh;
        v.outW = width_ * dh / height_;
      }
      if (v.outW == 0) v.outW = 1;
      if (v.outH == 0) v.outH = 1;
    } else {
      v.outW = v.fromW = width_ < dw ? width_ : dw;
      v.outH = v.fromH = height_ < dh ? height_ : dh;
      v.fromX = offsetX_ < width_ - v.fromW ? offsetX_ : width_ - v.fromW;
      v.fromY = offsetY_ < height_ - v.fromH ? offsetY_ : height_ - v.fromH;
    }
    v.x = (dw - v.outW) / 2;
    v.y = (dh - v.outH) / 2;
    view_ = v;
    // the border
    if (v.outW < dw || v.outH < dh)
      display_.writeColor(dw, dh, RGB565(0, 0, 0));
  }

  /// Requests the visible part
  void requestUpdate(bool incremental) {
    if (view_.fromW == 0) return;
    uint8_t msg[10] = {uint8_t(RFBClientMessage::kFramebufferUpdateRequest),
                       uint8_t(incremental)};
    putU16(msg + 2, uint16_t(view_.fromX));
    putU16(msg + 4, uint16_t(view_.fromY));
    putU16(msg + 6, uint16_t(view_.fromW));
    putU16(msg + 8, uint16_t(view_.fromH));
    send(msg, sizeof(msg));
  }

  void onMessage(RFBServerMessage type) {
    switch (type) {
      case RFBServerMessage::kFramebufferUpdate:
        return expect(State::kUpdateHeader, 3);
      case RFBServerMessage::kSetColourMapEntries:
        return expect(State::kColourMapHeader, 5);
      case RFBServerMessage::kBell:
        expect(State::kMessage, 1);
        if (onBell) onBell();
        return;
      case RFBServerMessage::kServerCutText:
        return expect(State::kCutTextHeader, 7);
    }
    disconnect("unknown message");
  }

  void endCutText() {
    expect(State::kMessage, 1);
    std::string text;
    text.swap(text_);
    if (onClipboard) onClipboard(text.c_str());
  }

  void nextRect() {
    if (rects_ > 0) {
      --rects_;
      return expect(State::kRectHeader, 12);
    }
    inUpdate_ = false;
    expect(State::kMessage, 1);
    const bool full = viewChanged_;
    if (full) updateView();
    requestUpdate(!full);
    if (connection_ && onUpdate) onUpdate();
  }

  void onRect(const uint8_t* p) {
    rectX_ = getU16(p);
    rectY_ = getU16(p + 2);
    rectW_ = getU16(p + 4);
    rectH_ = getU16(p + 6);
    const RFBEncoding encoding = RFBEncoding(int32_t(getU32(p + 8)));
    if (encoding == RFBEncoding::kDesktopSize) {
      if (rectW_ == 0 || rectH_ == 0)
        return disconnect("the remote screen is empty");
      width_ = rectW_;
      height_ = rectH_;
      viewChanged_ = true;
      return nextRect();
    }
    if (encoding != RFBEncoding::kRaw && encoding != RFBEncoding::kHextile)
      return disconnect("unknown encoding");
    if (rectX_ + rectW_ > width_ || rectY_ + rectH_ > height_)
      return disconnect("invalid rectangle");
    if (rectW_ == 0 || rectH_ == 0) return nextRect();
    x_ = y_ = 0;
    beginStrip();
    if (encoding == RFBEncoding::kRaw) {
      expectRaw();
    } else {
      expect(State::kTileFlags, 1);
    }
  }

  void expectRaw() {
    const size_t n = rectW_ - x_;
    expect(State::kRaw, (n < kRawPixels ? n : kRawPixels) * 2);
  }

  void onRaw(const uint8_t* p, size_t len) {
    const size_t n = len / 2;
    draw(p, n, 1);
    x_ += n;
    if (x_ >= rectW_) {
      x_ = 0;
      ++y_;
      if (y_ % kTile == 0 || y_ >= rectH_) {
        endStrip();
        if (y_ >= rectH_) return nextRect();
        beginStrip();
      }
    }
    expectRaw();
  }

  size_t tileWidth() const {
    return rectW_ - x_ < kTile ? rectW_ - x_ : kTile;
  }
  size_t tileHeight() const {
    return rectH_ - y_ < kTile ? rectH_ - y_ : kTile;
  }

  void onTileFlags(uint8_t flags) {
    flags_ = flags;
    if (flags & kHextileRaw)
      return expect(State::kTileRaw, tileWidth() * tileHeight() * 2);
    // might be 0 bytes: the same background as before
    expect(State::kTileColors, (flags & kHextileBackground ? 2 : 0) +
                                   (flags & kHextileForeground ? 2 : 0) +
                                   (flags & kHextileAnySubrects ? 1 : 0));
  }

  static uint16_t getPixel(const uint8_t* p) {
    uint16_t v;
    memcpy(&v, p, 2);
    return v;
  }

  void onTileColors(const uint8_t* p) {
    if (flags_ & kHextileBackground) {
      background_ = getPixel(p);
      p += 2;
    }
    if (flags_ & kHextileForeground) {
      foreground_ = getPixel(p);
      p += 2;
    }
    const size_t count = tileWidth() * tileHeight();
    for (size_t i = 0; i < count; ++i) tile_[i] = background_;
    subrects_ = flags_ & kHextileAnySubrects ? *p : 0;
    if (subrects_ == 0) return endTile();
    expect(State::kTileSubrects,
           size_t(subrects_) * (flags_ & kHextileSubrectsColoured ? 4 : 2));
  }

  void onTileSubrects(const uint8_t* p) {
    const size_t tw = tileWidth();
    const size_t th = tileHeight();
    for (size_t i = 0; i < subrects_; ++i) {
      uint16_t color = foreground_;
      if (flags_ & kHextileSubrectsColoured) {
        color = getPixel(p);
        p += 2;
      }
      const size_t x = p[0] >> 4, y = p[0] & 15;
      const size_t w = (p[1] >> 4) + 1, h = (p[1] & 15) + 1;
      p += 2;
      if (x + w > tw || y + h > th) return disconnect("invalid tile");
      for (size_t sy = y; sy < y + h; ++sy)
        for (size_t sx = x; sx < x + w; ++sx) tile_[sy * tw + sx] = color;
    }
    endTile();
  }

  void endTile() {
    const size_t h = tileHeight();
    draw(reinterpret_cast<const uint8_t*>(tile_), tileWidth(), h);
    x_ += kTile;
    if (x_ >= rectW_) {
      x_ = 0;
      y_ += h;
      endStrip();
      if (y_ >= rectH_) return nextRect();
      beginStrip();
    }
    expect(State::kTileFlags, 1);
  }

  // --- output -------------------------------------------------------------

  /// Prepares the next up to 16 lines of the rectangle, starting at y_
  void beginStrip() {
    const size_t h = tileHeight();
    stripX_ = view_.outX(rectX_);
    stripY_ = view_.outY(rectY_ + y_);
    stripW_ = view_.outX(rectX_ + rectW_) - stripX_;
    stripH_ = view_.outY(rectY_ + y_ + h) - stripY_;
    if (stripW_ == 0 || stripH_ == 0) return;  // not visible
    if (strip_.width() != stripW_ || strip_.height() != stripH_)
      strip_.resize(stripW_, stripH_);
    const bool ok = strip_.size() >= stripW_ * stripH_ * 2 || strip_.begin();
    if (!ok && !memoryLogged_)
      VNCLogger.log(VNCLoggerClass::ERROR,
                    "not enough memory: parts of the screen are missing");
    memoryLogged_ = !ok;
    if (!ok) stripW_ = 0;
  }

  /// Copies w x h pixels at the actual position to the strip
  void draw(const uint8_t* pixels, size_t w, size_t h) {
    if (stripW_ == 0 || stripH_ == 0) return;
    const size_t left = rectX_ + x_;
    const size_t top = rectY_ + y_;
    const size_t x0 = view_.outX(left), x1 = view_.outX(left + w);
    const size_t y0 = view_.outY(top), y1 = view_.outY(top + h);
    if (x0 >= x1) return;
    for (size_t y = y0; y < y1; ++y) {
      const uint8_t* line = pixels + (view_.sourceY(y) - top) * w * 2;
      RGB565* out = strip_.pixels() + (y - stripY_) * stripW_ + (x0 - stripX_);
      if (view_.outW == view_.fromW) {
        // memcpy() would do, but RGB565 is not trivial for all compilers
        const uint8_t* in = line + (view_.sourceX(x0) - left) * 2;
        for (size_t x = x0; x < x1; ++x, in += 2) *out++ = RGB565(getPixel(in));
      } else {
        for (size_t x = x0; x < x1; ++x)
          *out++ = RGB565(getPixel(line + (view_.sourceX(x) - left) * 2));
      }
    }
  }

  void endStrip() {
    if (stripW_ == 0 || stripH_ == 0) return;
    const bool ok =
        display_.writeData(strip_, view_.x + stripX_, view_.y + stripY_);
    if (!ok && !displayLogged_)
      VNCLogger.log(VNCLoggerClass::ERROR, "writing to the display failed");
    displayLogged_ = !ok;
  }

  // --- touch --------------------------------------------------------------

  void pollTouch() {
    if (touch_ == nullptr) return;
    tinygpu::Point p;
    const bool touched = touch_->isTouched() && touch_->getPoint(p);
    if (touched) {
      if (!touched_ || p != point_) sendPointer(p.x, p.y, kButtonLeft);
      point_ = p;
    } else if (touched_) {
      sendPointer(point_.x, point_.y, 0);
    }
    touched_ = touched;
  }
};

}  // namespace tinyvnc
