#pragma once
#include "TinyGPU/Boards/LCDBoardsCommon.h"
#include "TinyVNC/Common/VNCNetwork.h"
#include "TinyVNC/Server/DisplayDriverVNC.h"
#include "TinyVNC/Server/TouchDriverVNC.h"
#include "TinyVNC/Server/VNCServer.h"

namespace tinyvnc {

/**
 * @brief A TinyGPU LCDBoard whose display and touch screen are a VNC viewer:
 * use it instead of the board of any TinyGPU or TinyMaterialDesign
 * application.
 *
 * @code
 *   #include <WiFi.h>   // or <Ethernet.h> and EthernetServer below
 *   #include <TinyVNC.h>
 *
 *   VNCNetwork<WiFiServer> network;
 *   LCDBoardVNC board(network, 320, 240);         // no display needed
 *   //LCDBoardVNC board(network, physicalBoard);  // or in addition to one
 * @endcode
 *
 * The network is handled when the application polls the touch driver or writes
 * a complete frame. If it does neither regularly, call board.loop().
 */
class LCDBoardVNC : public tinygpu::LCDBoard {
 public:
  /// Virtual screen of any size. The network must outlive the board.
  LCDBoardVNC(VNCListener& network, size_t width, size_t height)
      : server_(network), display_(server_, width, height), touch_(server_) {}

  /// Shares the screen and the input of a physical board, which must outlive
  /// this object
  LCDBoardVNC(VNCListener& network, tinygpu::LCDBoard& physical)
      : physical_(&physical),
        server_(network),
        display_(server_, physical.display()),
        touch_(server_) {}

  bool begin() override {
    if (physical_ != nullptr) {
      if (!physical_->begin()) {
        VNCLogger.log(VNCLoggerClass::ERROR,
                      "server not started: the physical board failed");
        return false;
      }
      touch_.setPhysical(physical_->touch());
    }
    // the physical display has just been started by its board
    return server_.begin(width(), height());
  }

  /// Handles the network
  void loop() { server_.loop(); }

  /// The protocol: setPassword(), setName(), onKey, ...
  VNCServer& server() { return server_; }

  size_t width() const override { return display_.width(); }
  size_t height() const override { return display_.height(); }
  DisplayDriverVNC& display() override { return display_; }
  tinygpu::TouchDriver* touch() override { return &touch_; }
  const tinygpu::I2SPins& i2s() const override {
    return physical_ != nullptr ? physical_->i2s() : i2s_;
  }
  const tinygpu::LEDPins& led() const override {
    return physical_ != nullptr ? physical_->led() : led_;
  }
  int8_t backlightPin() const override {
    return physical_ != nullptr ? physical_->backlightPin() : -1;
  }

 private:
  tinygpu::LCDBoard* physical_ = nullptr;
  VNCServer server_;
  DisplayDriverVNC display_;
  TouchDriverVNC touch_;
  tinygpu::I2SPins i2s_{};
  tinygpu::LEDPins led_{};
};

}  // namespace tinyvnc
