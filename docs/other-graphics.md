# VNC Server without TinyGPU

The server itself does not need TinyGPU: include `TinyVNCServer.h` instead of `TinyVNC.h` and use the class `VNCServer`. There are two ways to provide the pixels (RGB565):

| | `write()` | `setPixelSource()` |
|---|---|---|
| You provide | finished areas of the screen | a callback that is asked for pixels |
| Memory in the server | width x height x 2 bytes | none |
| Changes | are detected by the server | must be reported with `invalidate()` |
| Suited for | LVGL, Adafruit GFX, sprites, camera | screens you have in memory anyway, calculated content |

In both cases call `server.loop()` frequently, from the same task that draws.

## Writing Pixels

```C++
#include <WiFi.h>
#include <TinyVNCServer.h>

VNCNetwork<WiFiServer> network;
VNCServer server(network);

// in setup(), after connecting to the WiFi
server.setPassword("secret");
server.begin(320, 240);

// whenever something was drawn
server.write(pixels, x, y, w, h);
```

E.g. the flush callback of LVGL 9 (color depth 16):

```C++
void flush(lv_display_t* display, const lv_area_t* area, uint8_t* pixels) {
  server.write((const uint16_t*)pixels, area->x1, area->y1,
               lv_area_get_width(area), lv_area_get_height(area));
  lv_display_flush_ready(display);
}
```

## Providing Pixels with a Callback

```C++
void readPixels(size_t x, size_t y, size_t w, size_t h, uint16_t* out) {
  // write w x h pixels to out, line by line
}

server.setPixelSource(readPixels);  // before begin()
server.begin(640, 480);

// whenever something has changed
server.invalidate(x, y, w, h);
```

- What you don't report with `invalidate()` stays outdated in the viewer. The complete area is sent, even if the pixels are the same.
- The callback is called later by `server.loop()`, with up to 256 pixels at once. So the pixels must still be available, and if you have drawn something new in the meantime, this is sent.
- Call `server.resize()` before you change the size of the source.

See the example [vnc-server-callback](https://github.com/pschatzmann/TinyVNC/blob/main/examples/vnc-server-callback/vnc-server-callback.ino).

## Byte Order

Both methods expect regular `uint16_t` values with red in the highest bits. Buffers which are prepared for SPI displays have the high byte first: use `VNCPixelOrder::kBigEndian` for them, e.g. for the pictures of the ESP32 camera, TFT_eSPI sprites or TinyGPU.

```C++
server.write(pixels, x, y, w, h, VNCPixelOrder::kBigEndian);
server.setPixelSource(readPixels, VNCPixelOrder::kBigEndian);
```

If the pixels are part of a bigger buffer, add the number of pixels per line as last parameter of `write()`.

## Input

`server.onPointer`, `server.onKey` and `server.onClipboard` report what the user does in the viewer:

```C++
server.onPointer = [](const VNCPointerEvent& event) {
  bool pressed = event.buttons & kButtonLeft;
  // event.x, event.y
};
server.onKey = [](uint32_t key, bool down) {
  // characters have their ASCII code, for the others see RFBKey, e.g. kKeyReturn
};
```
