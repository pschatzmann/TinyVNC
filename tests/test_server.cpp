#include "TestClient.h"

using Surface = tinygpu::Surface<RGB565>;

// a mixture of areas, text and noise; the size is no multiple of the tile size
const size_t kWidth = 213, kHeight = 101;

static void paint(Surface& s) {
  s.clear(RGB565(20, 40, 200));
  s.fillRect(10, 10, 100, 40, RGB565(250, 250, 250));
  s.fillCircle(150, 50, 30, RGB565(200, 0, 0));
  s.drawText(12, 14, "Hello VNC", RGB565(0, 0, 0));
  s.drawText(120, 45, "colors", RGB565(0, 255, 0));
  for (size_t y = 60; y < 99; ++y)
    for (size_t x = 5; x < 60; ++x)
      s.setPixel(x, y, RGB565(uint8_t(rand()), uint8_t(rand()), uint8_t(rand())));
}

static RFBPixelFormat makeFormat(int bpp, bool bigEndian, int r, int g, int b,
                                 int rs, int gs, int bs) {
  RFBPixelFormat f;
  f.bitsPerPixel = uint8_t(bpp);
  f.depth = uint8_t(bpp == 32 ? 24 : bpp);
  f.bigEndian = bigEndian;
  f.redMax = uint16_t(r);
  f.greenMax = uint16_t(g);
  f.blueMax = uint16_t(b);
  f.redShift = uint8_t(rs);
  f.greenShift = uint8_t(gs);
  f.blueShift = uint8_t(bs);
  return f;
}

static void testEncodings() {
  const RFBPixelFormat formats[] = {
      RFBPixelFormat(),
      makeFormat(16, false, 31, 63, 31, 11, 5, 0),
      makeFormat(32, false, 255, 255, 255, 16, 8, 0),
      makeFormat(32, true, 255, 255, 255, 0, 8, 16),
      makeFormat(8, false, 7, 7, 3, 0, 3, 6),
      makeFormat(8, false, 3, 3, 3, 4, 2, 0),
  };
  for (const RFBPixelFormat& format : formats) {
    for (int32_t encoding : {0, 5}) {
      for (size_t window : {size_t(1), size_t(100000)}) {
        TestListener listener;
        VNCServer server(listener);
        CHECK(server.begin(kWidth, kHeight));
        Surface surface(kWidth, kHeight, tinygpu::FontRGB565);
        CHECK(surface.begin());
        paint(surface);
        server.write(surface);
        TestClient client(server, listener);
        client.connect();
        client.wire->window = window;
        client.setFormat(format);
        client.setEncodings({16, encoding});
        client.request(false);
        client.receive();
        CHECK(client.matches(surface));
        const size_t all = client.received;
        if (encoding == 0) CHECK(all >= kWidth * kHeight * format.bytesPerPixel());

        // only what has changed
        client.request(true);
        server.loop();
        CHECK(!client.has(1));
        server.write(surface);
        server.loop();
        CHECK(!client.has(1));
        for (int i = 0; i < 20; ++i) {
          surface.fillRect(rand() % 200, rand() % 90, 1 + rand() % 40,
                           1 + rand() % 20,
                           RGB565(uint8_t(rand()), uint8_t(rand()), 0));
          server.write(surface);
          client.receive();
          CHECK(client.matches(surface));
          CHECK(client.received < all);
          client.request(true);
        }
        // a small sprite at a position
        Surface sprite(7, 5, tinygpu::FontRGB565);
        sprite.begin();
        sprite.clear(RGB565(1, 200, 3));
        server.write(sprite, 210, 98);  // clipped
        surface.fillRect(210, 98, 3, 3, RGB565(1, 200, 3));
        client.receive();
        CHECK(client.rectangles == 1);
        CHECK(client.matches(surface));
      }
    }
  }
}

static void testManyRects() {
  // more separate changes than rectangles in one update
  TestListener listener;
  VNCServer server(listener);
  CHECK(server.begin(640, 480));
  Surface surface(640, 480, tinygpu::FontRGB565);
  surface.begin();
  TestClient client(server, listener);
  client.connect();
  client.setEncodings({5});
  client.request(false);
  client.receive();
  CHECK(client.received < 2500);  // black
  for (size_t y = 0; y < 480; y += 16)
    for (size_t x = (y / 16) % 2 * 16; x < 640; x += 32)
      surface.setPixel(x, y, RGB565(255, 255, 255));
  server.write(surface);
  int updates = 0;
  while (true) {
    client.request(true);
    if (!client.has(1)) break;
    client.receive();
    CHECK(client.rectangles <= TINYVNC_MAX_RECTS);
    CHECK(++updates < 100);
  }
  CHECK(updates > 1);
  CHECK(client.matches(surface));
}

static void testArea() {
  TestListener listener;
  VNCServer server(listener);
  CHECK(server.begin(64, 64));
  Surface surface(64, 64, tinygpu::FontRGB565);
  surface.begin();
  TestClient client(server, listener);
  client.connect();
  client.request(false);
  client.receive();
  surface.setPixel(1, 1, RGB565(255, 0, 0));
  surface.setPixel(40, 40, RGB565(255, 0, 0));
  server.write(surface);
  client.request(true, 32, 32, 16, 16);
  client.receive();
  CHECK(client.rectangles == 1);
  CHECK(!client.matches(surface));
  client.request(true);
  client.receive();
  CHECK(client.matches(surface));
}

static void testAuth() {
  // reference values of DES and of a well known VNC password file
  const uint8_t key[8] = {0x13, 0x34, 0x57, 0x79, 0x9B, 0xBC, 0xDF, 0xF1};
  const uint8_t in[8] = {0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF};
  const uint8_t expected[8] = {0x85, 0xE8, 0x13, 0x54, 0x0F, 0x0A, 0xB4, 0x05};
  uint8_t out[8];
  DES(key).encrypt(in, out);
  CHECK(memcmp(out, expected, 8) == 0);

  TestListener listener;
  VNCServer server(listener);
  server.setPassword("secret");
  server.setName("test");
  CHECK(server.begin(32, 32));
  for (const char* version :
       {"RFB 003.003\n", "RFB 003.007\n", "RFB 003.008\n", "RFB 003.889\n"}) {
    for (const char* password : {"secret", "wrong"}) {
      TestClient client(server, listener);
      client.text(12);
      client.sendText(version);
      if (version[10] == '3') {
        CHECK(client.u32() == 2);
      } else {
        CHECK(client.u8() == 1 && client.u8() == 2);
        client.send({2});
      }
      uint8_t challenge[16];
      for (uint8_t& b : challenge) b = client.u8();
      std::vector<uint8_t> response(16);
      vncAuthResponse(password, challenge, response.data());
      client.send(response);
      if (password[0] == 's') {
        CHECK(client.u32() == 0);
        client.init();
        CHECK(client.name == "test" && client.width == 32);
        CHECK(server.clients() == 1);
        client.wire->open = false;
        server.loop();
        CHECK(server.clients() == 0);
      } else {
        CHECK(client.u32() == 1);
        if (version[10] >= '8')
          CHECK(client.text(client.u32()) == "Wrong password");
        CHECK(!client.wire->open);
      }
    }
  }
  // choosing another security type than offered must not help
  {
    TestClient client(server, listener);
    client.text(12);
    client.sendText("RFB 003.008\n");
    client.send({1});
    CHECK(!client.wire->open);
  }
  // guessing gets blocked after 5 failures: we had one above
  for (int i = 0; i < 4; ++i) {
    TestClient client(server, listener);
    client.text(12);
    client.sendText("RFB 003.008\n");
    client.send({2});
    client.send(std::vector<uint8_t>(16, 0));
    CHECK(!client.wire->open);
  }
  TestClient client(server, listener);
  CHECK(!client.wire->open && !client.has(1));
}

static void testInput() {
  TestListener listener;
  LCDBoardVNC board(listener, 100, 80);
  CHECK(board.begin());
  tinygpu::TouchDriver& touch = *board.touch();
  std::vector<uint32_t> keys;
  std::string clipboard;
  board.server().onKey = [&](uint32_t key, bool down) {
    if (down) keys.push_back(key);
  };
  board.server().onClipboard = [&](const char* text) { clipboard = text; };

  TestClient client(board.server(), listener);
  client.connect();
  tinygpu::Point p;
  CHECK(!touch.isTouched());
  // everything has been received before the application looks at it
  client.pointer(1, 1, 0);
  client.pointer(10, 11, 1);
  client.pointer(15, 16, 1);
  client.pointer(500, 21, 1);
  client.pointer(500, 21, 0);
  client.pointer(30, 31, 0);
  client.pointer(30, 31, 1);
  client.pointer(30, 31, 0);
  CHECK(touch.isTouched() && touch.getPoint(p) && p.x == 10 && p.y == 11);
  CHECK(touch.isTouched() && touch.getPoint(p) && p.x == 99 && p.y == 21);
  CHECK(!touch.isTouched() && !touch.getPoint(p));
  CHECK(touch.isTouched() && touch.getPoint(p) && p.x == 30);
  CHECK(!touch.isTouched());

  client.key('a', true);
  client.key('a', false);
  client.key(kKeyReturn, true);
  CHECK((keys == std::vector<uint32_t>{'a', kKeyReturn}));
  // byte by byte
  const std::vector<uint8_t> bytes = {6, 0, 0, 0, 0, 0, 0, 3, 'x', 'y', 'z', 4, 1, 0, 0, 0, 0, 0, 'b'};
  for (uint8_t b : bytes) client.send({b});
  CHECK(clipboard == "xyz");
  CHECK(keys.back() == 'b');

  board.server().bell();
  board.server().setClipboard("hello");
  client.receive();
  client.receive();
  CHECK(client.bells == 1 && client.clipboard == "hello");

  // the button is released if the viewer disappears
  client.pointer(5, 5, 1);
  CHECK(touch.isTouched());
  client.wire->open = false;
  touch.isTouched();
  CHECK(!touch.isTouched());

  // view only
  board.server().setViewOnly(true);
  TestClient watcher(board.server(), listener);
  watcher.connect();
  const size_t before = keys.size();
  watcher.key('c', true);
  watcher.pointer(5, 5, 1);
  CHECK(!touch.isTouched() && keys.size() == before);
}

static void testClients() {
  TestListener listener;
  VNCServer server(listener);
  size_t count = 0;
  server.onClients = [&](size_t n) { count = n; };
  CHECK(server.begin(32, 32));
  TestClient a(server, listener), b(server, listener);
  a.connect(true);
  b.connect(true);
  CHECK(count == 2);
  // too many
  TestClient c(server, listener);
  c.connect(true);
  CHECK(!c.wire->open && server.clients() == 2);
  // replaces the others
  TestClient d(server, listener);
  d.connect(false);
  CHECK(d.wire->open && !a.wire->open && !b.wire->open);
  CHECK(server.clients() == 1 && count == 1);
  // connections that don't log in can't block the others
  TestClient e(server, listener), f(server, listener), g(server, listener);
  g.connect(true);
  CHECK(g.wire->open && server.clients() == 2);
  // garbage
  g.send({99});
  CHECK(!g.wire->open && server.clients() == 1);
}

static void testResizeAndCursor() {
  TestListener listener;
  VNCServer server(listener);
  CHECK(server.begin(64, 32));
  TestClient client(server, listener);
  client.connect();
  client.setEncodings({5, 0, -223, -239});
  client.request(false);
  client.receive();
  CHECK(client.cursors == 1);
  // in the middle of an update
  client.wire->window = 1;
  Surface noise(64, 32, tinygpu::FontRGB565);
  noise.begin();
  for (size_t i = 0; i < 64 * 32; ++i)
    noise.setPixel(i % 64, i / 64, RGB565(uint16_t(rand())));
  server.write(noise);
  client.request(true);
  CHECK(client.has(1));
  CHECK(server.resize(32, 64));
  Surface surface(32, 64, tinygpu::FontRGB565);
  surface.begin();
  surface.clear(RGB565(9, 99, 200));
  server.write(surface);
  client.receive();
  CHECK(client.matches(noise));
  client.request(true);
  client.receive();
  CHECK(client.width == 32 && client.height == 64);
  client.request(true);
  client.receive();
  CHECK(client.matches(surface));
  // not supported by the viewer
  client.setEncodings({5});
  CHECK(server.resize(64, 32));
  server.loop();
  CHECK(!client.wire->open);
}

static void testPixels() {
  // plain buffers: both byte orders, an area of a bigger buffer, clipping
  TestListener listener;
  VNCServer server(listener);
  const size_t w = 70, h = 50;
  CHECK(server.begin(w, h));
  TestClient client(server, listener);
  client.connect();
  client.setEncodings({5});
  Surface expected(w, h, tinygpu::FontRGB565);
  expected.begin();
  std::vector<uint16_t> native(100 * 60), swapped(100 * 60);
  for (size_t i = 0; i < native.size(); ++i) {
    native[i] = uint16_t(rand());
    swapped[i] = RGB565::swapBytes(native[i]);
  }
  auto check = [&](size_t x, size_t y, size_t cw, size_t ch, size_t stride) {
    for (size_t i = 0; i < ch; ++i)
      for (size_t j = 0; j < cw; ++j)
        expected.setPixel(x + j, y + i, RGB565(swapped[i * stride + j]));
    client.request(true);
    client.receive();
    CHECK(client.matches(expected));
  };
  server.write(native.data(), 3, 5, 40, 30);
  check(3, 5, 40, 30, 40);
  server.write(swapped.data(), 20, 10, 30, 20, VNCPixelOrder::kBigEndian, 100);
  check(20, 10, 30, 20, 100);
  server.write(native.data(), 60, 40, 100, 60);
  check(60, 40, 100, 60, 100);
  server.write(native.data(), 70, 0, 10, 10);  // outside
  server.write(native.data(), 60, 40, 100, 60);  // no change
  client.request(true);
  server.loop();
  CHECK(!client.has(1));
  // sent again on request
  server.invalidate(0, 0, 1, 1);
  client.receive();
  CHECK(client.rectangles == 1 && client.matches(expected));
}

static void testSource() {
  const size_t w = 70, h = 50;
  Surface screen(w, h, tinygpu::FontRGB565);
  screen.begin();
  for (size_t i = 0; i < w * h; ++i)
    screen.setPixel(i % w, i / w, RGB565(uint16_t(rand())));
  for (auto order : {VNCPixelOrder::kNative, VNCPixelOrder::kBigEndian}) {
    for (int32_t encoding : {0, 5}) {
      TestListener listener;
      VNCServer server(listener);
      size_t calls = 0;
      server.setPixelSource(
          [&](size_t x, size_t y, size_t cw, size_t ch, uint16_t* out) {
            ++calls;
            CHECK(cw > 0 && ch > 0 && cw * ch <= 256);
            CHECK(x + cw <= screen.width() && y + ch <= screen.height());
            for (size_t i = 0; i < cw * ch; ++i) {
              const RGB565 c = screen.getPixel(x + i % cw, y + i / cw);
              out[i] = order == VNCPixelOrder::kNative ? c.getValueSwapped()
                                                       : c.getValue();
            }
          },
          order);
      CHECK(server.begin(w, h));
      TestClient client(server, listener);
      client.connect();
      client.setEncodings({encoding, -223});
      client.request(false);
      client.receive();
      CHECK(client.matches(screen));
      // only the reported area is read and sent
      calls = 0;
      client.request(true);
      server.loop();
      CHECK(calls == 0 && !client.has(1));
      screen.fillRect(30, 30, 10, 10, RGB565(9, 99, 200));
      server.invalidate(30, 30, 10, 10);
      client.receive();
      CHECK(client.rectangles == 1 && client.matches(screen));
      // nothing happens outside of the screen, but the rest is clipped
      server.invalidate(w, 0, 5, 5);
      server.invalidate(0, h, 5, 5);
      server.invalidate(5, 5, 0, 5);
      client.request(true);
      server.loop();
      CHECK(!client.has(1));
      screen.setPixel(w - 1, h - 1, RGB565(1, 2, 3));
      server.invalidate(w - 1, h - 1, SIZE_MAX, SIZE_MAX);
      client.receive();
      CHECK(client.matches(screen));
      // write() reports the change only
      screen.setPixel(0, 0, RGB565(255, 0, 0));
      server.write(screen);
      client.request(true);
      client.receive();
      CHECK(client.matches(screen));
      // another size
      CHECK(server.resize(w / 2, h / 2));
      Surface old(w, h, tinygpu::FontRGB565);
      old.begin();
      for (size_t i = 0; i < w * h; ++i)
        old.setPixel(i % w, i / w, screen.getPixel(i % w, i / w));
      screen.resize(w / 2, h / 2);
      client.request(true);
      client.receive();
      CHECK(client.width == w / 2);
      client.request(true);
      client.receive();
      CHECK(client.matches(screen));
      screen.resize(w, h);
      for (size_t i = 0; i < w * h; ++i)
        screen.setPixel(i % w, i / w, old.getPixel(i % w, i / w));
    }
  }
}

/// A server class as provided by the network libraries
struct FakeNetworkServer {
  explicit FakeNetworkServer(uint16_t) {}
  void begin() {}
  WiFiClient accept() { return WiFiClient(); }
  explicit operator bool() { return listening; }
  bool listening = false;
};

class BrokenDisplay : public tinygpu::DisplayDriver<RGB565> {
 public:
  bool works = false;
  bool begin() override { return works; }
  bool writeData(tinygpu::ISurface<RGB565>&) override { return false; }
  bool writeData(tinygpu::ISurface<RGB565>&, size_t, size_t) override {
    return false;
  }
  size_t width() const override { return 32; }
  size_t height() const override { return 32; }

 protected:
  bool setAddressWindow(size_t, size_t, size_t, size_t) override {
    return true;
  }
};

static void testLog() {
  TestLog log;
  TestListener listener;
  VNCServer server(listener);
  server.setPassword("secret");
  // start
  const uint16_t pixel = 0;
  server.write(&pixel, 0, 0, 1, 1);
  server.invalidate();
  CHECK(log.take("[WARN] VNC: output ignored") == 1);
  CHECK(!server.begin(0, 10));
  CHECK(log.take("[ERROR] VNC: invalid screen size: 0x10") == 1);
  listener.works = false;
  CHECK(!server.begin(32, 32) && !server.isActive());
  CHECK(log.take("[ERROR] VNC: server not started") == 1);
  listener.works = true;
  CHECK(server.begin(32, 32));
  server.setPixelSource(nullptr);
  CHECK(log.take("[ERROR] VNC: setPixelSource() ignored") == 1);
  VNCNetwork<FakeNetworkServer> network;
  CHECK(!network.begin());
  network.server().listening = true;
  CHECK(network.begin());

  // login
  { TestClient lost(server, listener); lost.wire->open = false; server.loop(); }
  CHECK(log.take("[WARN] VNC: connection closed: disconnected before") == 1);
  {
    TestClient web(server, listener);
    web.sendText("GET / HTTP/1");
  }
  CHECK(log.take("[WARN] VNC: connection closed: not a VNC viewer") == 1);
  for (int i = 0; i < 5; ++i) {
    TestClient client(server, listener);
    client.sendText("RFB 003.008\n");
    client.send({2});
    client.send(std::vector<uint8_t>(16, 0));
  }
  CHECK(log.take("[WARN] VNC: connection closed: wrong password") == 5);
  for (int i = 0; i < 3; ++i) TestClient client(server, listener);
  CHECK(log.take("[WARN] VNC: connections rejected") == 1);

  // viewers
  TestListener listener2;
  VNCServer open(listener2);
  open.onClipboard = [](const char*) {};
  CHECK(open.begin(32, 32));
  CHECK(log.take("no password defined") == 1);
  TestClient a(open, listener2);
  a.connect(true);
  CHECK(log.text.empty());
  std::vector<uint8_t> cut(8 + 5000, 'x');
  cut[0] = 6;
  putU32(&cut[4], 5000);
  a.send(cut);
  CHECK(log.take("[WARN] VNC: clipboard truncated from 5000") == 1);
  CHECK(!open.resize(0, 0));
  CHECK(log.take("[ERROR] VNC: invalid screen size: 0x0") == 1);
  CHECK(open.resize(32, 32));

  // a regular end is no problem
  TestClient b(open, listener2);
  b.connect(true);
  b.wire->open = false;
  open.loop();
  CHECK(log.text.empty());

  // physical display
  BrokenDisplay physical;
  TestListener listener3;
  VNCServer server3(listener3);
  DisplayDriverVNC display(server3, physical);
  CHECK(!display.begin());
  CHECK(log.take("the physical display failed") == 1);
  physical.works = true;
  CHECK(display.begin());
  Surface surface(32, 32, tinygpu::FontRGB565);
  surface.begin();
  for (int i = 0; i < 3; ++i) display.writeData(surface);
  CHECK(log.take("writing to the physical display failed") == 1);

  // too many clicks
  TouchDriverVNC touch(server3);
  VNCPointerEvent event{};
  for (int i = 0; i < 100; ++i) {
    event.buttons = i % 2 == 0 ? kButtonLeft : 0;
    touch.onPointer(event);
  }
  CHECK(log.take("[WARN] VNC: clicks lost") == 1);

  // no control characters from the other side
  VNCLogger.log(VNCLoggerClass::WARN, "%s", "a\n\x1b[31mb");
  CHECK(log.take("a??[31mb") == 1);
  VNCLogger.log(VNCLoggerClass::WARN, "%s", std::string(500, 'y').c_str());
  CHECK(log.text.size() < 200);
}

int main() {
  // the emulator does not support arguments
  const char* selected = getenv("TVNC_TEST");
  VNCLogger.setLevel(VNCLoggerClass::ERROR);
  const struct {
    const char* name;
    void (*run)();
  } tests[] = {
      {"encodings", testEncodings}, {"rects", testManyRects},
      {"area", testArea},           {"auth", testAuth},
      {"input", testInput},         {"clients", testClients},
      {"resize", testResizeAndCursor},
      {"pixels", testPixels},       {"source", testSource},
      {"log", testLog},
  };
  // all or just the one named by TVNC_TEST
  int count = 0;
  for (auto& test : tests) {
    if (selected != nullptr && strcmp(selected, test.name) != 0) continue;
    test.run();
    printf("%s: ok\n", test.name);
    ++count;
  }
  return count > 0 ? 0 : 1;
}
