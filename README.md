# TinyVNC

[![Arduino Library](https://img.shields.io/badge/Arduino-Library-blue.svg)](https://www.arduino.cc/reference/en/libraries/)
[![Build with CMake](https://img.shields.io/badge/Build-CMake-064F8C.svg?logo=cmake)](https://cmake.org/)
[![License: Apache](https://img.shields.io/badge/License-Apache-yellow.svg)](https://opensource.org/licenses/Apache-2.0)

A header-only __Virtual Network Computing__ (VNC) server and client for Arduino.

The **[server](docs/server.md)** shows the user interface of your microcontroller in any VNC viewer and uses the viewer's mouse and keyboard as input, so you need no display. It works with all [TinyGPU](https://github.com/pschatzmann/TinyGPU) and [TinyMaterialDesign](https://github.com/pschatzmann/TinyMaterialDesign) sketches, but also [without TinyGPU](docs/other-graphics.md), e.g. with LVGL.

The **[client](docs/client.md)** shows the screen of a remote computer or of another microcontroller on a TinyGPU display and uses the touch screen as mouse.

## Documentation

- [VNC Server](docs/server.md)
- [VNC Server without TinyGPU](docs/other-graphics.md): LVGL, other graphics libraries and callbacks
- [VNC Client](docs/client.md)
- [Examples](docs/examples.md)
- [Network](docs/network.md): WiFi, Ethernet and others
- [Memory](docs/memory.md)
- [Security](docs/security.md)
- [Logging](docs/logging.md): error messages and how to see them
- [Protocol](docs/protocol.md): supported versions, encodings and pixel formats
- [Class Documentation](https://pschatzmann.github.io/TinyVNC/annotated.html)
- [Building on the Desktop](docs/desktop.md): examples and automatic tests

## Installation

For Arduino, you can download the library as zip and call include Library -> zip library. Or you can git clone this project - and [TinyGPU](https://github.com/pschatzmann/TinyGPU), which is needed by everything except the [server without TinyGPU](docs/other-graphics.md) - into the Arduino libraries folder e.g. with

```
cd  ~/Documents/Arduino/libraries
git clone https://github.com/pschatzmann/TinyGPU.git
git clone https://github.com/pschatzmann/TinyVNC.git
```

The user interface examples need [TinyMaterialDesign](https://github.com/pschatzmann/TinyMaterialDesign) as well:

```
git clone https://github.com/pschatzmann/TinyMaterialDesign.git
```

I recommend to use git because you can easily update to the latest version just by executing the ```git pull``` command in the project folder.

For CMake-based projects (desktop), `CMakeLists.txt` provides a `TinyVNC` INTERFACE target that fetches TinyGPU and the [Arduino-Emulator](https://github.com/pschatzmann/Arduino-Emulator) via `FetchContent` - see [Building on the Desktop](docs/desktop.md).
