# VNC Client

```C++
ESP32CheapYellowDisplay board;           // any TinyGPU board
VNCNetworkClient<WiFiClient> network;
VNCClient client(network, board.display());

void setup() {
  board.begin();
  // ... connect to the WiFi
  client.setPassword("secret");
  client.setTouch(board.touch());
  client.begin("192.168.1.39");
}

void loop() { client.loop(); }
```

- **Size:** a bigger remote screen is scaled down. This is fast but simple, so small text gets hard to read: with `setScaleToFit(false)` a part of the screen is shown in the original size, which you select with `setOffset(x, y)`.
- **Input:** besides the touch screen you can use `sendPointer()`, `sendWheel()`, `sendKey()`, `type()` and `sendClipboard()`.
- **Connection:** a lost connection is established again after 5 seconds: see `setReconnect()`. `error()` and `onDisconnect` provide the reason of a problem.
- **Other callbacks:** `onConnect`, `onUpdate`, `onBell` and `onClipboard`.

See also [Network](network.md), [Security](security.md) and [Logging](logging.md).
