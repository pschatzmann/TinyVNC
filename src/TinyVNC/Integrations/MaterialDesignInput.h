#pragma once
/**
 * @file MaterialDesignInput.h
 * @brief Keyboard and mouse wheel of the VNC viewer for TinyMaterialDesign. Not
 * part of TinyVNC.h: include it after TinyMaterialDesign.h and TinyVNC.h.
 */
#include <stdint.h>

#include <functional>
#include <vector>

#include "TinyMaterialDesign/Core/InputExtension.h"
#include "TinyMaterialDesign/Core/KeyboardInputSink.h"
#include "TinyMaterialDesign/Core/Screen.h"
#include "TinyVNC/Server/VNCServer.h"

namespace tinyvnc {

/**
 * @brief Types the keys of the viewer into the text field being edited and
 * scrolls with the mouse wheel. (Clicking and dragging needs nothing but the
 * LCDBoardVNC.)
 *
 * Backspace deletes, Return or Escape finish editing, Shift+Return inserts a
 * new line: the same as with a keyboard at the desktop or via TinyHID.
 *
 * @code
 *   App<RGB565> app(board);
 *   MaterialDesignInput<RGB565> input(board.server());
 *
 *   void setup() {
 *     app.begin();
 *     app.addInput(input);
 *   }
 * @endcode
 */
template <typename RGB_T = tinygpu::RGB565>
class MaterialDesignInput : public tinymd::InputExtension<RGB_T>,
                            public VNCEventHandler {
 public:
  explicit MaterialDesignInput(VNCServer& server) { server.addHandler(*this); }

  /// Called for every pressed key (see RFBKey), e.g. for shortcuts. Return
  /// true to consume the key.
  std::function<bool(uint32_t keysym)> onKeyPressed;

  /// Pixels scrolled per step of the mouse wheel
  void setWheelStep(int16_t pixels) { wheelStep_ = pixels; }

  // --- VNCEventHandler: just stores the events

  void onKey(uint32_t keysym, bool down) override {
    if (keysym == kKeyShiftLeft || keysym == kKeyShiftRight) {
      shift_ = down;
      return;
    }
    if (keysym >= kKeyControlLeft && keysym <= kKeySuperRight) {
      // Caps and shift lock are applied by the viewer: only the modifiers of
      // shortcuts are relevant
      if (keysym == kKeyControlLeft || keysym == kKeyControlRight ||
          keysym >= kKeyMetaLeft) {
        const uint16_t bit = uint16_t(1u << (keysym - kKeyControlLeft));
        command_ = down ? command_ | bit : command_ & ~bit;
      }
      return;
    }
    if (!down) return;
    if (keys_.size() < kMaxKeys) {
      keys_.push_back({keysym, shift_, command_ != 0});
      fullLogged_ = false;
    } else if (!fullLogged_) {
      fullLogged_ = true;
      VNCLogger.log(VNCLoggerClass::WARN,
                    "keys lost: update() is not called often enough");
    }
  }

  void onWheel(uint16_t x, uint16_t y, int steps) override {
    wheelX_ = static_cast<int16_t>(x);
    wheelY_ = static_cast<int16_t>(y);
    wheel_ += steps;
  }

  void onClients(size_t count) override {
    // the release of the keys gets lost when a viewer is closed
    if (count == 0) {
      shift_ = false;
      command_ = 0;
    }
  }

  // --- InputExtension: applies them in App::update()

  bool update(uint32_t, tinymd::Screen<RGB_T>& screen, int32_t,
              int32_t) override {
    bool changed = false;
    if (wheel_ != 0) {
      scroll(screen, static_cast<int16_t>(wheel_ * wheelStep_));
      wheel_ = 0;
      changed = true;
    }
    std::vector<Key> keys;
    keys.swap(keys_);
    for (const Key& key : keys) {
      if (onKeyPressed && onKeyPressed(key.keysym)) {
        changed = true;
      } else if (!key.command) {
        changed |= type(key);
      }
    }
    return changed;
  }

  void setScreenOrigin(int32_t x, int32_t y) override {
    originX_ = x;
    originY_ = y;
  }

 private:
  struct Key {
    uint32_t keysym;
    bool shift;
    bool command;
  };
  static constexpr size_t kMaxKeys = 64;

  std::vector<Key> keys_;
  bool fullLogged_ = false;
  bool shift_ = false;
  uint16_t command_ = 0;  // a bit for each pressed Ctrl, Alt, ... key
  int wheel_ = 0;
  int16_t wheelStep_ = 24;
  int16_t wheelX_ = 0;
  int16_t wheelY_ = 0;
  int32_t originX_ = 0;
  int32_t originY_ = 0;

  static bool type(const Key& key) {
    tinymd::KeyboardInputSink* sink = tinymd::activeKeyboardInputSink();
    if (sink == nullptr) return false;
    switch (key.keysym) {
      case kKeyBackspace:
        return sink->typeBackspace();
      case kKeyReturn:
      case kKeyKeypadEnter:
        return key.shift ? sink->typeNewline() : sink->typeDone();
      case kKeyEscape:
        return sink->typeDone();
    }
    uint32_t c = key.keysym;
    // keypad: * + , - . / 0-9 have the ASCII code in the low 7 bits
    if (c >= 0xffaa && c <= 0xffb9) c &= 0x7f;
    if (c < 0x20 || c > 0x7e) return false;
    return sink->typeChar(static_cast<char>(c));
  }

  /// A short scroll gesture at the pointer, as if done with the finger
  void scroll(tinymd::Screen<RGB_T>& screen, int16_t dy) {
    tinygpu::GestureEvent e;
    e.type = tinygpu::GestureType::kScroll;
    e.point.x = static_cast<int16_t>(wheelX_ - originX_);
    e.point.y = static_cast<int16_t>(wheelY_ - originY_);
    e.startPoint = e.point;
    e.phase = tinygpu::GesturePhase::kBegan;
    screen.handleGesture(e);
    e.phase = tinygpu::GesturePhase::kChanged;
    e.deltaY = dy;
    e.stepDeltaY = dy;
    screen.handleGesture(e);
    e.phase = tinygpu::GesturePhase::kEnded;
    e.stepDeltaY = 0;
    screen.handleGesture(e);
  }
};

}  // namespace tinyvnc
