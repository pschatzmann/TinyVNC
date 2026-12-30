# Building on the Desktop

You can build the examples to run on the desktop using cmake (the TinyMaterialDesign examples need SDL2):

```sh
cmake -B build -S .
cmake --build build
ctest --test-dir build
./build/examples/vnc-server-drawing
```

Then connect with `vncviewer localhost`. If this fails, check that no other server uses port 5900: the Arduino-Emulator does not report this to TinyVNC.

Pass `-DFETCHCONTENT_SOURCE_DIR_TINYGPU=/path/to/local/TinyGPU` to build against a local TinyGPU checkout instead of fetching it from GitHub. The same works with `FETCHCONTENT_SOURCE_DIR_TINYMATERIALDESIGN` and `FETCHCONTENT_SOURCE_DIR_ARDUINO_EMULATOR`.
