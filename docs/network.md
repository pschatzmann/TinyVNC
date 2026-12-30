# Network

Include the network library of your choice and pass its server class to `VNCNetwork`. For the client pass its client class to `VNCNetworkClient`, e.g. `WiFiClient` or `EthernetClient`:

| Network | |
|---|---|
| WiFi | `#include <WiFi.h>` `VNCNetwork<WiFiServer> network;` |
| Ethernet library (W5100S, W5200, W5500) | `#include <Ethernet.h>` `VNCNetwork<EthernetServer> network;` |
| Ethernet of the ESP32 core (`ETH.h`) | `VNCNetwork<WiFiServer> network;` (covers all interfaces) |

Any other library works too if its server class has a constructor with the port, `begin()` and `accept()`. If the server class can be converted to `bool`, this is used to check that it is listening. For everything else implement `VNCListener` and `VNCConnection`.
