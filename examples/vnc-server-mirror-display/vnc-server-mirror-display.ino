/**
 * @file vnc-server-mirror-display.ino
 * @brief Remote control of a board with a physical display: the touch screen
 * and the VNC viewer show and operate the same user interface.
 *
 * DefaultBoard (TinyMaterialDesign) is the Guition ESP32 2.4" board on an ESP32
 * and a SDL window on the desktop: replace it with your board from
 * TinyGPU/Boards/LCDBoardsESP32.h.
 */
#include <SPI.h>
#include <WiFi.h>
#include <Wire.h>
#include <TinyMaterialDesign.h>
#include <TinyVNC.h>

const char* ssid = "your-ssid";
const char* wifiPassword = "your-password";
const char* vncPassword = "secret";  // max 8 characters

VNCNetwork<WiFiServer> network;
LCDBoardVNC board(network, DefaultBoard);
App<RGB565> app(board);

Switch<RGB565> toggle(Bounds(20, 40, 52, 32));
Slider<RGB565> slider(Bounds(20, 100, app.width() - 40, 32), 0.0f, 100.0f, 40.0f);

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

  board.server().setPassword(vncPassword);
  board.server().onClients = [](size_t count) {
    Serial.print("Viewers: ");
    Serial.println(static_cast<int>(count));
  };
  app.begin();
  app.screen().addWidget(toggle);
  app.screen().addWidget(slider);
}

void loop() {
  app.update();
  delay(1);
}
