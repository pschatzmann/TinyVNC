#pragma once
#include <Arduino.h>
#include <stdarg.h>
#include <stdio.h>

namespace tinyvnc {

/**
 * @brief Log messages of the library. All problems are reported:
 * - ERROR: something does not work, e.g. not enough memory
 * - WARN: a problem with a connection, or something got lost
 * - INFO: viewers that come and go
 *
 * By default the messages are written with printf(). On many boards this does
 * not reach the serial monitor (e.g. RP2040 or USB CDC of the ESP32-S3), so
 * define the output:
 * @code
 *   VNCLogger.begin(Serial);
 *   VNCLogger.begin(Serial, VNCLoggerClass::WARN);
 * @endcode
 */
class VNCLoggerClass {
 public:
  enum Level { INFO, WARN, ERROR, NONE };

  /// Defines the output, which must outlive the logger
  void begin(Print& out, Level level = INFO) {
    out_ = &out;
    level_ = level;
  }
  /// Back to printf()
  void end() { out_ = nullptr; }

  void setLevel(Level level) { level_ = level; }
  Level getLevel() const { return level_; }

#if defined(__GNUC__)
  __attribute__((format(printf, 3, 4)))
#endif
  void log(Level level, const char* fmt, ...) {
    if (level < level_ || level >= NONE) return;
    static const char* const kNames[] = {"INFO", "WARN", "ERROR"};
    char text[160];  // longer messages are truncated
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    // some texts are from the other side: no control characters
    for (char* p = text; *p != 0; ++p)
      if (uint8_t(*p) < 0x20 || *p == 0x7f) *p = '?';
    if (out_ == nullptr) {
      printf("[%s] VNC: %s\n", kNames[level], text);
      return;
    }
    out_->print("[");
    out_->print(kNames[level]);
    out_->print("] VNC: ");
    out_->println(text);
  }

 private:
  Print* out_ = nullptr;
  Level level_ = INFO;
};

inline VNCLoggerClass VNCLogger;

}  // namespace tinyvnc
