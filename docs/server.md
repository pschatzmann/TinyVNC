# VNC Server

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
  WiFi.setSleep(false);  // ESP32: much faster reaction
  Serial.println(WiFi.localIP());

  board.server().setPassword("secret");
  app.begin();
  app.screen().addWidget(button);
}

void loop() { app.update(); }
```

Then connect with a viewer, e.g. `vncviewer 192.168.1.39`.

## Usage

- **Physical display:** `LCDBoardVNC board(network, physicalBoard);` shows the same on both. The touch screen and the mouse can both be used.
- **Keyboard and mouse wheel** in TinyMaterialDesign: see `TinyVNC/Integrations/MaterialDesignInput.h`. In other sketches use `board.server().onKey`.
- **Server settings:** `board.server()` provides `setPassword()`, `setName()`, `setViewOnly()`, `setMaxClients()`, `setAlwaysShared()`, `setTimeBudget()`, `bell()`, `setClipboard()` and the callbacks `onKey`, `onPointer`, `onClipboard` and `onClients`.
- **Processing:** the network is handled when the touch driver is polled or a complete frame is written. If your sketch does neither regularly, call `board.loop()`. Use everything from the same task.
- **A new viewer replaces the connected one** if it does not ask for a shared session, as defined by the protocol. Use `setAlwaysShared(true)` to prevent this.

See also [VNC Server without TinyGPU](other-graphics.md), [Network](network.md), [Memory](memory.md), [Security](security.md) and [Logging](logging.md).
