#pragma once
/**
 * @file RFB.h
 * @brief Constants and basic types of the RFB protocol (RFC 6143). Used by the
 * server and prepared for the client.
 */
#include <stddef.h>
#include <stdint.h>

namespace tinyvnc {

/// Security types
enum class RFBSecurity : uint8_t { kInvalid = 0, kNone = 1, kVNCAuth = 2 };

/// Messages from the client to the server
enum class RFBClientMessage : uint8_t {
  kSetPixelFormat = 0,
  kSetEncodings = 2,
  kFramebufferUpdateRequest = 3,
  kKeyEvent = 4,
  kPointerEvent = 5,
  kClientCutText = 6,
};

/// Messages from the server to the client
enum class RFBServerMessage : uint8_t {
  kFramebufferUpdate = 0,
  kSetColourMapEntries = 1,
  kBell = 2,
  kServerCutText = 3,
};

/// Encodings and pseudo encodings
enum class RFBEncoding : int32_t {
  kRaw = 0,
  kHextile = 5,
  kDesktopSize = -223,
  kCursor = -239,
};

/// Subencoding mask of a hextile tile
enum RFBHextile : uint8_t {
  kHextileRaw = 1,
  kHextileBackground = 2,
  kHextileForeground = 4,
  kHextileAnySubrects = 8,
  kHextileSubrectsColoured = 16,
};

/// Bits of the button mask of a pointer event
enum RFBButton : uint8_t {
  kButtonLeft = 1,
  kButtonMiddle = 2,
  kButtonRight = 4,
  kButtonWheelUp = 8,
  kButtonWheelDown = 16,
};

/// The X11 keysyms (see key events) of the most common special keys.
/// Printable Latin-1 characters have their character code as keysym.
enum RFBKey : uint32_t {
  kKeyBackspace = 0xff08,
  kKeyTab = 0xff09,
  kKeyReturn = 0xff0d,
  kKeyEscape = 0xff1b,
  kKeyHome = 0xff50,
  kKeyLeft = 0xff51,
  kKeyUp = 0xff52,
  kKeyRight = 0xff53,
  kKeyDown = 0xff54,
  kKeyPageUp = 0xff55,
  kKeyPageDown = 0xff56,
  kKeyEnd = 0xff57,
  kKeyInsert = 0xff63,
  kKeyKeypadEnter = 0xff8d,
  kKeyF1 = 0xffbe,  // F2 = kKeyF1 + 1, ...
  kKeyShiftLeft = 0xffe1,
  kKeyShiftRight = 0xffe2,
  kKeyControlLeft = 0xffe3,
  kKeyControlRight = 0xffe4,
  kKeyMetaLeft = 0xffe7,
  kKeyMetaRight = 0xffe8,
  kKeyAltLeft = 0xffe9,
  kKeyAltRight = 0xffea,
  kKeySuperLeft = 0xffeb,
  kKeySuperRight = 0xffec,
  kKeyDelete = 0xffff,
};

/// Big endian access
inline uint16_t getU16(const uint8_t* p) {
  return static_cast<uint16_t>((p[0] << 8) | p[1]);
}
inline uint32_t getU32(const uint8_t* p) {
  return (static_cast<uint32_t>(p[0]) << 24) |
         (static_cast<uint32_t>(p[1]) << 16) |
         (static_cast<uint32_t>(p[2]) << 8) | p[3];
}
inline void putU16(uint8_t* p, uint16_t v) {
  p[0] = static_cast<uint8_t>(v >> 8);
  p[1] = static_cast<uint8_t>(v);
}
inline void putU32(uint8_t* p, uint32_t v) {
  putU16(p, static_cast<uint16_t>(v >> 16));
  putU16(p + 2, static_cast<uint16_t>(v));
}

/// How the pixels are represented on the wire (16 bytes in the protocol).
struct RFBPixelFormat {
  static constexpr size_t kSize = 16;

  // The default is how tinygpu::RGB565 is stored in memory: big endian RGB565
  uint8_t bitsPerPixel = 16;
  uint8_t depth = 16;
  bool bigEndian = true;
  bool trueColour = true;
  uint16_t redMax = 31;
  uint16_t greenMax = 63;
  uint16_t blueMax = 31;
  uint8_t redShift = 11;
  uint8_t greenShift = 5;
  uint8_t blueShift = 0;

  size_t bytesPerPixel() const { return bitsPerPixel / 8; }

  bool isValid() const {
    return (bitsPerPixel == 8 || bitsPerPixel == 16 || bitsPerPixel == 32) &&
           trueColour && redShift < bitsPerPixel && greenShift < bitsPerPixel &&
           blueShift < bitsPerPixel;
  }

  void read(const uint8_t* p) {
    bitsPerPixel = p[0];
    depth = p[1];
    bigEndian = p[2] != 0;
    trueColour = p[3] != 0;
    redMax = getU16(p + 4);
    greenMax = getU16(p + 6);
    blueMax = getU16(p + 8);
    redShift = p[10];
    greenShift = p[11];
    blueShift = p[12];
  }

  void write(uint8_t* p) const {
    p[0] = bitsPerPixel;
    p[1] = depth;
    p[2] = bigEndian ? 1 : 0;
    p[3] = trueColour ? 1 : 0;
    putU16(p + 4, redMax);
    putU16(p + 6, greenMax);
    putU16(p + 8, blueMax);
    p[10] = redShift;
    p[11] = greenShift;
    p[12] = blueShift;
    p[13] = p[14] = p[15] = 0;
  }
};

}  // namespace tinyvnc
