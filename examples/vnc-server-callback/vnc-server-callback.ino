/**
 * @file vnc-server-callback.ino
 * @brief VNC server without TinyGPU and without any framebuffer: the pixels are
 * calculated by a callback when they are sent. So 640x480 is no problem for an
 * ESP32 without PSRAM. Move the ball with the mouse: press the left button.
 */
#include <WiFi.h>
#include <TinyVNCServer.h>

const char* ssid = "your-ssid";
const char* wifiPassword = "your-password";
const char* vncPassword = "secret";  // max 8 characters

const int width = 640;
const int height = 480;
const int radius = 40;
int ballX = width / 2;
int ballY = height / 2;

VNCNetwork<WiFiServer> network;
VNCServer server(network);

uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
  return (r >> 3) << 11 | (g >> 2) << 5 | b >> 3;
}

uint16_t getPixel(int x, int y) {
  const int dx = x - ballX;
  const int dy = y - ballY;
  if (dx * dx + dy * dy < radius * radius) return rgb565(230, 80, 0);
  return (x / 40 + y / 40) % 2 ? rgb565(200, 210, 220) : rgb565(240, 240, 240);
}

// provides an area of the screen
void readPixels(size_t x, size_t y, size_t w, size_t h, uint16_t* out) {
  for (size_t i = 0; i < h; ++i)
    for (size_t j = 0; j < w; ++j) *out++ = getPixel(x + j, y + i);
}

// the area of the ball must be sent again
void invalidateBall() {
  const int x = max(0, ballX - radius);
  const int y = max(0, ballY - radius);
  server.invalidate(x, y, ballX + radius - x, ballY + radius - y);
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

  server.onPointer = [](const VNCPointerEvent& event) {
    if (!(event.buttons & kButtonLeft)) return;
    invalidateBall();
    ballX = event.x;
    ballY = event.y;
    invalidateBall();
  };
  server.setName("vnc-server-callback");
  server.setPassword(vncPassword);
  server.setPixelSource(readPixels);
  if (!server.begin(width, height)) Serial.println("VNC server not started");
}

void loop() {
  server.loop();
  delay(1);
}
