#pragma once
#include "TinyGPU/Input/TouchDriver.h"
#include "TinyVNC/Server/VNCServer.h"

namespace tinyvnc {

/**
 * @brief TinyGPU touch driver: the left mouse button of the viewer is the
 * finger. A physical touch screen can be used at the same time.
 *
 * isTouched() handles the network (VNCServer::loop()), so an application that
 * polls the touch driver, as all of them do, needs no other call.
 */
class TouchDriverVNC : public tinygpu::TouchDriver, public VNCEventHandler {
 public:
  explicit TouchDriverVNC(VNCServer& server) : server_(server) {
    server_.addHandler(*this);
  }

  /// Touch screen that is used while the mouse button is not pressed
  void setPhysical(tinygpu::TouchDriver* touch) { physical_ = touch; }

  bool begin() override { return true; }

  /// Call it once per loop()
  bool isTouched() override {
    server_.loop();
    // One state per call: a click that was pressed and released since the last
    // call is still seen as pressed first
    if (count_ > 0) {
      current_ = queue_[0];
      --count_;
      for (size_t i = 0; i < count_; ++i) queue_[i] = queue_[i + 1];
    }
    if (current_.down) return true;
    return physical_ != nullptr && physical_->isTouched();
  }

  bool getPoint(tinygpu::Point& out) override {
    if (current_.down) {
      out.x = current_.x;
      out.y = current_.y;
      out.pressure = 255;
      return true;
    }
    return physical_ != nullptr && physical_->getPoint(out);
  }

  bool getSecondPoint(tinygpu::Point& out) override {
    return !current_.down && physical_ != nullptr &&
           physical_->getSecondPoint(out);
  }

  void onPointer(const VNCPointerEvent& event) override {
    State next;
    next.x = static_cast<int16_t>(event.x);
    next.y = static_cast<int16_t>(event.y);
    next.down = (event.buttons & kButtonLeft) != 0;
    const bool lastDown = count_ > 0 ? queue_[count_ - 1].down : current_.down;
    if (!next.down && !lastDown) return;  // just moving around
    // Only the last position of a movement is relevant, but the position where
    // the button was pressed must be kept
    const bool beforeDown = count_ > 1 ? queue_[count_ - 2].down : current_.down;
    const bool isMove = count_ > 0 && lastDown == next.down &&
                        beforeDown == next.down;
    const bool full = !isMove && count_ == kQueueSize;
    if (full && !fullLogged_) {
      fullLogged_ = true;
      VNCLogger.log(VNCLoggerClass::WARN,
                    "clicks lost: isTouched() is not called often enough");
    }
    if (isMove || full) {
      queue_[count_ - 1] = next;
    } else {
      queue_[count_++] = next;
      fullLogged_ = false;
    }
  }

 private:
  struct State {
    int16_t x = 0;
    int16_t y = 0;
    bool down = false;
  };
  static constexpr size_t kQueueSize = 16;

  VNCServer& server_;
  tinygpu::TouchDriver* physical_ = nullptr;
  State queue_[kQueueSize];
  size_t count_ = 0;
  bool fullLogged_ = false;
  State current_;
};

}  // namespace tinyvnc
