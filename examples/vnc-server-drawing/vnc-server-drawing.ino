/**
 * @file vnc-server-drawing.ino
 * @brief A TinyGPU sketch without any display: draw with the mouse in the VNC
 * viewer. Press c to clear the screen.
 *
 * Connect a viewer to the address printed in the Serial Monitor.
 */
#include <SPI.h>
#include <WiFi.h>
#include <Wire.h>
#include <TinyGPU.h>
#include <TinyVNC.h>

const char* ssid = "your-ssid";
const char* wifiPassword = "your-password";
const char* vncPassword = "secret";  // max 8 characters

VNCNetwork<WiFiServer> network;
// needs 2 x width x height x 2 bytes: use e.g. 640 x 480 if you have PSRAM
LCDBoardVNC board(network, 200, 150);
Surface<RGB565> surface(board.width(), board.height(), FontRGB565);
Point last;
bool isDrawing = false;
uint32_t strokes = 0;

void clear() {
  surface.clear(RGB565(255, 255, 255));
  surface.fillRect(0, 0, surface.width(), 16, RGB565(0, 80, 160));
  surface.drawText(4, 4, "Draw with the mouse, c = clear", RGB565(255, 255, 255));
  board.display().writeData(surface);
}

void setup() {
  Serial.begin(115200);
  VNCLogger.begin(Serial);

  WiFi.begin(ssid, wifiPassword);
  while (WiFi.status() != WL_CONNECTED) delay(100);
#if defined(ESP32)
  WiFi.setSleep(false);  // much faster reaction
#endif
  Serial.print("VNC server: ");
  Serial.println(WiFi.localIP());

  board.server().setName("vnc-server-drawing");
  board.server().setPassword(vncPassword);
  board.server().onKey = [](uint32_t key, bool down) {
    if (down && key == 'c') clear();
  };
  if (!surface.begin() || !board.begin()) {
    Serial.println("not enough memory");
    while (true) delay(1000);
  }
  clear();
}

void loop() {
  // this handles the network as well
  Point p;
  if (board.touch()->isTouched() && board.touch()->getPoint(p)) {
    if (!isDrawing) {
      last = p;
      ++strokes;
    }
    const RGB565 colors[] = {RGB565(220, 0, 0), RGB565(0, 150, 0), RGB565(0, 0, 220)};
    surface.drawLine(last.x, last.y, p.x, p.y, colors[strokes % 3]);
    board.display().writeData(surface);  // only the changes are sent
    last = p;
    isDrawing = true;
  } else {
    isDrawing = false;
  }
  delay(1);
}
