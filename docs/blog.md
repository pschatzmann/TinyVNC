# A GUI for Your Microcontroller - Without a Display

Sooner or later most microcontroller projects need a user interface: you want to see some values, change a setting or press a button. There are quite a few ways to do this, and each of them has its price. Let's have a look at the options first, and then at one that is often forgotten: VNC.

## The Options

### Buttons, LEDs and the Serial Monitor

This is where we all start. It costs next to nothing and it is all you need for a simple device. But a button has just one meaning, an LED tells you very little, and the serial monitor needs a cable and somebody who knows the commands. A Telnet server gets rid of the cable, but it is still a command line.

### A Small Character or OLED Display

A 128x64 OLED costs little, needs only two pins for I2C, and its monochrome picture fits into 1 kB of RAM. It is perfect to show some values. Input is the weak point: you end up with a rotary encoder and nested menus.

### A Touch Display

This is the real thing: colors, buttons, sliders, and libraries such as [LVGL](https://lvgl.io/) or [TinyMaterialDesign](https://github.com/pschatzmann/TinyMaterialDesign) which provide the widgets. Boards that combine an ESP32 with a touch display have become cheap.

But each device needs its own display, it uses up a good number of pins, it needs a case with a cutout, and you must stand in front of it.

### A Web Interface

The microcontroller runs a web server, and any browser becomes the display. You need no additional hardware, and it looks as good as your HTML and CSS.

The price is that you now write two programs in different languages: the firmware in C++ and the page in HTML and JavaScript, plus the protocol between them, because the values should be updated without reloading the page. If the device has a display as well, you build the user interface twice.

### An App or a Dashboard

You can write a mobile app that talks to your device via Bluetooth or WiFi: this gives you the best integration with the phone and by far the most work. Or you send the data with MQTT to a system like Home Assistant and build a dashboard there. This is great if you have such a system anyway, but your device depends on it.

### Remote Desktop: VNC

For PCs and servers there has been another solution for decades: the program runs on one machine, and you see and operate its screen on another one. VNC does exactly this. The protocol behind it (RFB) is simple: the server sends the rectangles of the screen that have changed, and the viewer sends mouse and keyboard events.

This is simple enough for a microcontroller. You write the user interface once, in C++, with the same graphics library that you would use for a real display. And viewers are available for practically every PC, tablet and phone.

## Comparison

| | Extra hardware | Remote | You write | Main drawback |
|---|---|---|---|---|
| Buttons, LEDs, serial | (almost) none | no | C++ | very limited |
| Small OLED | display, buttons | no | C++ | awkward input |
| Touch display | display | no | C++ | cost, pins, case |
| Web interface | none | yes | C++, HTML, JavaScript | two programs |
| Mobile app | none | yes | C++ and the app | a lot of work |
| MQTT dashboard | a server | yes | C++ and configuration | needs infrastructure |
| VNC | none | yes | C++ | needs a viewer, memory and a trusted network |

## VNC on an ESP32

[TinyVNC](https://github.com/pschatzmann/TinyVNC) is a header-only Arduino library that provides a VNC server and a client. This is a complete sketch with a button:

```C++
#include <SPI.h>
#include <WiFi.h>
#include <Wire.h>
#include <TinyMaterialDesign.h>
#include <TinyVNC.h>

VNCNetwork<WiFiServer> network;
LCDBoardVNC board(network, 240, 320);
App<RGB565> app(board);
Button<RGB565> button(Bounds(20, 40, 200, 40), "Click me");

void setup() {
  Serial.begin(115200);
  VNCLogger.begin(Serial);
  WiFi.begin("ssid", "password");
  while (WiFi.status() != WL_CONNECTED) delay(100);
  WiFi.setSleep(false);  // much faster reaction
  Serial.println(WiFi.localIP());

  board.server().setPassword("secret");
  app.begin();
  button.onClick = []() { Serial.println("Clicked"); };
  app.screen().addWidget(button);
}

void loop() { app.update(); }
```

Start a viewer with the address that is printed, e.g. `vncviewer 192.168.1.33`, and click.

![The vnc-server-material-design example running on an ESP32](images/vnc-material-design.png)

The screenshot is from the [vnc-server-material-design](https://github.com/pschatzmann/TinyVNC/blob/main/examples/vnc-server-material-design/vnc-server-material-design.ino) example, running on an ESP32 that has no display at all.

The only thing that is special here is the board: `LCDBoardVNC` behaves like any other [TinyGPU](https://github.com/pschatzmann/TinyGPU) display board, but its screen and its touch panel are the VNC viewer. This has some nice consequences:

- **You can change your mind.** Replace the board with a real one, and the same user interface runs on a touch display.
- **You can have both.** `LCDBoardVNC board(network, physicalBoard);` shows the same screen on the display and in the viewer, and you can operate it from either side.
- **You are not tied to my libraries.** The server also accepts the pixels of any other graphics library, e.g. LVGL.

## What It Costs

**Memory** is the critical resource. To find out what has changed, the server keeps a copy of the screen: 240x320 pixels with 2 bytes each are 150 kB, and the application usually needs a buffer of the same size. So for this example you need an ESP32 with PSRAM: without it, only a part of the user interface was drawn on my board.

If you can calculate the pixels when they are needed, there is a way around this: you provide them with a callback, and the server needs no copy. This way even a screen with 640x480 pixels works without PSRAM.

**Security** is the other point. VNC uses only the first 8 characters of the password, and the session is not encrypted. That's fine in your home network, but don't open the port to the internet.

## The Other Direction

The library contains a client as well: an ESP32 with a touch display becomes a small viewer for a PC, a Raspberry Pi - or for another microcontroller that runs the server.

## So What Should You Use?

- Just a few values on the device itself? Take the OLED.
- A device on the wall that everybody should operate? Take a touch display.
- Many different users that should not install anything? Take the web interface.
- You want a real user interface for a device without a display, you prefer to stay in C++, or you want to operate a device with a display remotely? Give VNC a try.

You can find the library, the examples and the documentation on [GitHub](https://github.com/pschatzmann/TinyVNC).
