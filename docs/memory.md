# Memory

The server needs a copy of the screen: width x height x 2 bytes, e.g. 150 kB for 320x240. It is allocated in small strips, in PSRAM if available. The application usually needs its own buffer of the same size, so PSRAM is recommended for bigger screens: activate it in the Arduino IDE with Tools -> PSRAM.

## ESP32 without PSRAM

After WiFi was started, about 170 kB are left, and the biggest block has 108 kB (measured on an ESP32-D0WD with core 4.0.0). The server and the application share this:

| Screen | Server | Application | Without PSRAM |
|---|---|---|---|
| 200x150 | 59 kB | 59 kB | should fit |
| 240x320 | 150 kB | 150 kB | no |
| 640x480 with a [callback](other-graphics.md) | - | - | yes |

TinyMaterialDesign can draw without its own buffer, but it still needs a block of memory for each widget, e.g. 16 kB for a button with 208x40 pixels.

If there is not enough memory, parts of the screen are missing and you find these messages in the [log](logging.md):

```
[WARN] VNC: only 15584 bytes of memory left (max block 6132): use PSRAM or a smaller screen
[ERROR] not enough memory for a surface: 16640 bytes
```

The second one is from TinyGPU, which always logs with `printf()`.

## Without a Copy of the Screen

The server can do without the copy if you provide the pixels with a callback: see [VNC Server without TinyGPU](other-graphics.md).

## Client

The client writes directly to the display and needs no copy of the screen, just a buffer for 16 lines.
