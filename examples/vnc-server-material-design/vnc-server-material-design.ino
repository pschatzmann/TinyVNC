/**
 * @file vnc-server-material-design.ino
 * @brief A TinyMaterialDesign user interface without any display: it is
 * operated with a VNC viewer, including its keyboard and mouse wheel.
 *
 * Needs PSRAM (Arduino IDE: Tools -> PSRAM): without it there is not enough
 * memory for this screen size.
 */
#include <SPI.h>
#include <WiFi.h>
#include <Wire.h>
#include <TinyMaterialDesign.h>
#include <TinyVNC.h>
#include <TinyVNC/Integrations/MaterialDesignInput.h>

const char* ssid = "your-ssid";
const char* wifiPassword = "your-password";
const char* vncPassword = "secret";  // max 8 characters

VNCNetwork<WiFiServer> network;
LCDBoardVNC board(network, 240, 320);
App<RGB565> app(board);
MaterialDesignInput<RGB565> input(board.server());

Label<RGB565> title(Bounds(16, 12, 208, 20), "TinyVNC", TypographyRole::kTitle);
Button<RGB565> button(Bounds(16, 44, 208, 40), "Click me");
Switch<RGB565> toggle(Bounds(16, 96, 52, 32));
Slider<RGB565> slider(Bounds(84, 96, 140, 32), 0.0f, 100.0f, 30.0f);
Keyboard<RGB565> keyboard;
TextField<RGB565> text(Bounds(16, 140, 208, 48), "Name", "Your name");
int clicks = 0;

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

  board.server().setName("TinyMaterialDesign");
  board.server().setPassword(vncPassword);
  app.begin();
  app.addInput(input);

  button.onClick = []() {
    static char msg[32];
    snprintf(msg, sizeof(msg), "Clicked: %d", ++clicks);
    title.setText(msg);
    app.screen().invalidate();
  };
  keyboard.bounds = Bounds(0, 192, 240, 128);
  keyboard.visible = false;  // shown when the text field is clicked
  keyboard.manage(text);

  app.screen().addWidget(title);
  app.screen().addWidget(button);
  app.screen().addWidget(toggle);
  app.screen().addWidget(slider);
  app.screen().addWidget(text);
  app.screen().addFixedWidget(keyboard);
}

void loop() {
  app.update();
  delay(1);
}
