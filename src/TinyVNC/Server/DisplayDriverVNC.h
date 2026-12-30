#pragma once
#include "TinyGPU/Drivers/DisplayDriver.h"
#include "TinyVNC/Server/VNCServer.h"

namespace tinyvnc {

/**
 * @brief TinyGPU display driver which shows the surfaces on the connected VNC
 * viewers and optionally on a physical display as well.
 */
class DisplayDriverVNC : public tinygpu::DisplayDriver<tinygpu::RGB565> {
 public:
  using RGB565 = tinygpu::RGB565;

  /// The size of the screen is width x height
  DisplayDriverVNC(VNCServer& server, size_t width, size_t height)
      : server_(server), width_(width), height_(height) {}

  /// Everything is drawn on the physical display too, which defines the size
  DisplayDriverVNC(VNCServer& server, DisplayDriver<RGB565>& physical)
      : server_(server), physical_(&physical) {}

  /// Can be called several times
  bool begin() override {
    if (physical_ != nullptr && !physical_->begin()) {
      VNCLogger.log(VNCLoggerClass::ERROR,
                    "server not started: the physical display failed");
      return false;
    }
    return server_.begin(width(), height());
  }
  void end() override {
    server_.end();
    if (physical_ != nullptr) physical_->end();
  }

  bool writeData(tinygpu::ISurface<RGB565>& surface) override {
    return writeData(surface, 0, 0);
  }
  bool writeData(tinygpu::ISurface<RGB565>& surface, size_t x,
                 size_t y) override {
    bool ok = true;
    if (physical_ != nullptr) ok = physical_->writeData(surface, x, y);
    if (!ok && !failureLogged_)
      VNCLogger.log(VNCLoggerClass::ERROR,
                    "writing to the physical display failed");
    failureLogged_ = !ok;  // log it only once
    server_.write(surface, x, y);
    // Sketches that do not poll the touch driver: a complete frame is a good
    // moment to handle the network
    if (surface.width() >= width() && surface.height() >= height())
      server_.loop();
    return ok;
  }

  /// Rotates the physical display. Without one it has no effect.
  void setRotation(tinygpu::DisplayRotation rotation) override {
    if (physical_ == nullptr) return;
    physical_->setRotation(rotation);
    if (server_.isActive()) server_.resize(width(), height());
  }

  size_t width() const override {
    return physical_ != nullptr ? physical_->width() : width_;
  }
  size_t height() const override {
    return physical_ != nullptr ? physical_->height() : height_;
  }

 protected:
  VNCServer& server_;
  DisplayDriver<RGB565>* physical_ = nullptr;
  size_t width_ = 0;
  size_t height_ = 0;
  bool failureLogged_ = false;

  bool setAddressWindow(size_t, size_t, size_t, size_t) override {
    return true;
  }
};

}  // namespace tinyvnc
