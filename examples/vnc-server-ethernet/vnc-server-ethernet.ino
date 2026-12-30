/**
 * @file vnc-server-ethernet.ino
 * @brief VNC via a W5100S/W5200/W5500 module and the Arduino Ethernet library:
 * an animated screen that is just watched. If you use the Ethernet support of
 * the ESP32 core (ETH.h) instead, take VNCNetwork<WiFiServer>: it covers all
 * interfaces of the core.
 */
#include <SPI.h>
#include <Ethernet.h>
#include <Wire.h>
#include <TinyGPU.h>
#include <TinyVNC.h>

const int csPin = 5;  // chip select of the module
byte mac[] = {0x02, 0xAD, 0xBE, 0xEF, 0xFE, 0x01};

VNCNetwork<EthernetServer> network;
LCDBoardVNC board(network, 240, 160);
Surface<RGB565> surface(board.width(), board.height(), FontRGB565);
int x = 20, y = 30, dx = 2, dy = 1;

void setup() {
  Serial.begin(115200);
  VNCLogger.begin(Serial);
  Ethernet.init(csPin);
  if (Ethernet.begin(mac) == 0) {
    Serial.println("DHCP failed");
    while (true) delay(1000);
  }
  Serial.print("VNC server: ");
  Serial.println(Ethernet.localIP());

  board.server().setPassword("secret");
  board.server().setViewOnly(true);
  if (!surface.begin() || !board.begin()) {
    Serial.println("not enough memory");
    while (true) delay(1000);
  }
}

void loop() {
  Ethernet.maintain();
  static uint32_t next = 0;
  if (millis() >= next) {
    next = millis() + 40;
    x += dx;
    y += dy;
    if (x < 12 || x > int(surface.width()) - 13) dx = -dx;
    if (y < 12 || y > int(surface.height()) - 13) dy = -dy;
    surface.clear(RGB565(0, 0, 40));
    surface.fillCircle(x, y, 10, RGB565(255, 160, 0));
    board.display().writeData(surface);
  }
  board.loop();  // there is no touch driver polled here
}
