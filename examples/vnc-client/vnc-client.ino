/**
 * @file vnc-client.ino
 * @brief VNC viewer: shows the screen of a computer (or of a vnc-server-...
 * sketch) on the display and uses the touch screen as mouse. What you enter in
 * the Serial Monitor is typed on the remote computer.
 *
 * On the desktop the display is a SDL window.
 */
#include <SPI.h>
#include <WiFi.h>
#include <Wire.h>
#include <TinyGPU.h>
#include <TinyGPU/Boards.h>
#include <TinyVNC.h>

const char* ssid = "your-ssid";
const char* wifiPassword = "your-password";
const char* host = "192.168.1.39";  // the VNC server
const uint16_t port = 5900;
const char* vncPassword = "secret";

#if defined(ESP32)
// replace it with your board: see TinyGPU/Boards/LCDBoardsESP32.h
ESP32CheapYellowDisplay board;
#else
LCDBoardDesktopSDL board(800, 600);
#endif

VNCNetworkClient<WiFiClient> network;
VNCClient client(network, board.display());

void setup() {
  Serial.begin(115200);
  VNCLogger.begin(Serial);
  if (!board.begin()) {
    Serial.println("The display does not work");
    while (true) delay(1000);
  }

  WiFi.begin(ssid, wifiPassword);
  while (WiFi.status() != WL_CONNECTED) delay(100);
#if defined(ESP32)
  WiFi.setSleep(false);  // much faster reaction
#endif

  client.onConnect = []() {
    Serial.print("Connected to ");
    Serial.println(client.name());
  };
  client.onDisconnect = [](const char* reason) {
    Serial.print("Disconnected: ");
    Serial.println(reason);
  };
  client.setPassword(vncPassword);
  client.setTouch(board.touch());
  if (!client.begin(host, port)) Serial.println(client.error());
}

void loop() {
  client.loop();
  while (Serial.available() > 0) client.type(char(Serial.read()));
  delay(1);
}
