#pragma once
/**
 * @file TinyVNCConfig.h
 * @brief Compile time settings: define them before including TinyVNC.h (or as
 * build flags) to change them.
 */

/// Default TCP port of the server (display :0).
#ifndef TINYVNC_PORT
#define TINYVNC_PORT 5900
#endif

/// Size of the transmit buffer in bytes (one per server). At least 1100: the
/// biggest unit written at once is an uncompressed 16x16 tile with 32 bits per
/// pixel.
#ifndef TINYVNC_TX_BUFFER_SIZE
#define TINYVNC_TX_BUFFER_SIZE 2048
#endif

/// Max number of rectangles in one framebuffer update. What does not fit is
/// sent with the next update.
#ifndef TINYVNC_MAX_RECTS
#define TINYVNC_MAX_RECTS 64
#endif

/// Max number of viewers that can be connected at the same time.
#ifndef TINYVNC_MAX_CLIENTS
#define TINYVNC_MAX_CLIENTS 2
#endif

/// Max number of clipboard bytes that are accepted from a viewer: the rest is
/// ignored.
#ifndef TINYVNC_MAX_CLIPBOARD
#define TINYVNC_MAX_CLIPBOARD 1024
#endif
