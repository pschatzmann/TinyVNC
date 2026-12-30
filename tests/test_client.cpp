// The client is tested with our server and with a scripted one
#include "TestClient.h"

using Surface = tinygpu::Surface<RGB565>;

/// The client's end of the connection
class ClientConnection : public VNCConnection {
 public:
  explicit ClientConnection(std::shared_ptr<TestLink> link) : link_(link) {}
  bool connected() override { return link_->open; }
  int available() override {
    // in small pieces, to test that messages can be split anywhere
    return int(std::min(link_->toClient.size(), size_t(1 + rand() % 50)));
  }
  int read(uint8_t* data, size_t len) override {
    size_t n = 0;
    while (n < len && !link_->toClient.empty()) {
      data[n++] = link_->toClient.front();
      link_->toClient.pop_front();
    }
    return int(n);
  }
  size_t write(const uint8_t* data, size_t len) override {
    if (!link_->open) return 0;
    link_->toServer.insert(link_->toServer.end(), data, data + len);
    return len;
  }
  void stop() override { link_->open = false; }

 private:
  std::shared_ptr<TestLink> link_;
};

class TestConnector : public VNCConnector {
 public:
  explicit TestConnector(TestListener* listener = nullptr)
      : listener_(listener) {}
  std::shared_ptr<TestLink> link;
  bool reachable = true;
  int attempts = 0;
  std::unique_ptr<VNCConnection> connect(const char*, uint16_t) override {
    ++attempts;
    if (!reachable) return nullptr;
    link = std::make_shared<TestLink>();
    if (listener_ != nullptr) listener_->waiting.push_back(link);
    return std::unique_ptr<VNCConnection>(new ClientConnection(link));
  }

 private:
  TestListener* listener_;
};

/// Display that checks the limits
class TestDisplay : public tinygpu::DisplayDriver<RGB565> {
 public:
  TestDisplay(size_t w, size_t h) : surface(w, h, tinygpu::FontRGB565) {
    surface.begin();
    surface.clear(RGB565(255, 0, 255));
  }
  Surface surface;
  int writes = 0;
  bool begin() override { return true; }
  bool writeData(tinygpu::ISurface<RGB565>& s) override {
    return writeData(s, 0, 0);
  }
  bool writeData(tinygpu::ISurface<RGB565>& s, size_t x, size_t y) override {
    CHECK(x + s.width() <= width() && y + s.height() <= height());
    CHECK(s.width() > 0 && s.height() > 0);
    ++writes;
    for (size_t i = 0; i < s.height(); ++i)
      for (size_t j = 0; j < s.width(); ++j)
        surface.setPixel(x + j, y + i, s.getPixel(j, i));
    return true;
  }
  size_t width() const override { return surface.width(); }
  size_t height() const override { return surface.height(); }

 protected:
  bool setAddressWindow(size_t, size_t, size_t, size_t) override {
    return true;
  }
};

static void paint(Surface& s) {
  s.clear(RGB565(20, 40, 200));
  s.fillRect(10, 10, 100, 40, RGB565(250, 250, 250));
  s.fillCircle(120, 60, 30, RGB565(200, 0, 0));
  s.drawText(12, 14, "Hello VNC", RGB565(0, 0, 0));
  for (size_t y = 60; y < 99; ++y)
    for (size_t x = 5; x < 60; ++x)
      s.setPixel(x, y, RGB565(uint16_t(rand())));
}

static void run(VNCServer& server, VNCClient& client, int n = 3000) {
  for (int i = 0; i < n; ++i) {
    server.loop();
    client.loop();
  }
}

/// Compares the display with the expected position of the remote pixels
static void check(TestDisplay& d, Surface& remote, size_t outW, size_t outH,
                  size_t offX = 0, size_t offY = 0, bool scaled = false) {
  const size_t x0 = (d.width() - outW) / 2, y0 = (d.height() - outH) / 2;
  for (size_t y = 0; y < d.height(); ++y)
    for (size_t x = 0; x < d.width(); ++x) {
      RGB565 expected(0, 0, 0);
      if (x >= x0 && x < x0 + outW && y >= y0 && y < y0 + outH) {
        size_t sx = x - x0 + offX, sy = y - y0 + offY;
        if (scaled) {
          sx = (x - x0) * remote.width() / outW;
          sy = (y - y0) * remote.height() / outH;
        }
        expected = remote.getPixel(sx, sy);
      }
      if (d.surface.getPixel(x, y) != expected) {
        printf("different at %u,%u\n", unsigned(x), unsigned(y));
        CHECK(false);
      }
    }
}

static void testPicture() {
  struct {
    size_t w, h;        // display
    bool scale;
    size_t outW, outH;  // expected size
    size_t offX, offY;
    size_t realX, realY;  // limited to the possible ones
  } cases[] = {
      {213, 101, true, 213, 101, 0, 0, 0, 0},   // same size
      {320, 240, true, 213, 101, 0, 0, 0, 0},   // border
      {100, 80, true, 100, 47, 0, 0, 0, 0},     // scaled by the width
      {200, 50, true, 105, 50, 0, 0, 0, 0},     // scaled by the height
      {100, 80, false, 100, 80, 0, 0, 0, 0},    // a part of it
      {100, 80, false, 100, 80, 7, 3, 7, 3},
      {100, 80, false, 100, 80, 999, 999, 113, 21},
  };
  for (auto& c : cases) {
    TestListener listener;
    VNCServer server(listener);
    CHECK(server.begin(213, 101));
    Surface remote(213, 101, tinygpu::FontRGB565);
    remote.begin();
    paint(remote);
    server.write(remote);
    TestConnector network(&listener);
    TestDisplay display(c.w, c.h);
    VNCClient client(network, display);
    client.setScaleToFit(c.scale);
    client.setOffset(c.offX, c.offY);
    CHECK(client.begin("test"));
    run(server, client);
    CHECK(client.isConnected() && client.width() == 213);
    const bool scaled = c.outW < 213 && c.scale;
    check(display, remote, c.outW, c.outH, c.realX, c.realY, scaled);
    // changes
    for (int i = 0; i < 30; ++i) {
      remote.fillRect(rand() % 200, rand() % 90, 1 + rand() % 40,
                      1 + rand() % 20, RGB565(uint16_t(rand())));
      server.write(remote);
      if (i % 3 == 0) run(server, client);
    }
    run(server, client);
    check(display, remote, c.outW, c.outH, c.realX, c.realY, scaled);
    // nothing to do
    const int writes = display.writes;
    run(server, client, 100);
    CHECK(display.writes == writes);
    // changed settings: idle and in the middle of an update
    client.setScaleToFit(false);
    client.setOffset(1, 2);
    server.loop();
    client.loop();
    client.setOffset(0, 0);
    run(server, client);
    check(display, remote, std::min<size_t>(213, c.w),
          std::min<size_t>(101, c.h));
  }
}

static void testResize() {
  TestListener listener;
  VNCServer server(listener);
  CHECK(server.begin(64, 32));
  TestConnector network(&listener);
  TestDisplay display(100, 100);
  VNCClient client(network, display);
  client.begin("test");
  run(server, client, 200);
  CHECK(server.resize(40, 90));
  Surface remote(40, 90, tinygpu::FontRGB565);
  remote.begin();
  remote.clear(RGB565(1, 200, 3));
  server.write(remote);
  run(server, client);
  CHECK(client.isConnected() && client.width() == 40 && client.height() == 90);
  check(display, remote, 40, 90);
}

class TestTouch : public tinygpu::TouchDriver {
 public:
  bool touched = false;
  int x = 0, y = 0;
  bool begin() override { return true; }
  bool isTouched() override { return touched; }
  bool getPoint(tinygpu::Point& p) override {
    p.x = int16_t(x);
    p.y = int16_t(y);
    return touched;
  }
};

static void testInput() {
  TestListener listener;
  VNCServer server(listener);
  server.setPassword("secret");
  server.setName("remote");
  CHECK(server.begin(200, 100));
  std::vector<VNCPointerEvent> events;
  std::string typed, clipboard, received;
  int bells = 0, connects = 0;
  std::string reason;
  server.onPointer = [&](const VNCPointerEvent& e) { events.push_back(e); };
  server.onKey = [&](uint32_t key, bool down) {
    if (down) typed += key == kKeyReturn ? '\n' : char(key);
  };
  server.onClipboard = [&](const char* text) { clipboard = text; };

  TestConnector network(&listener);
  TestDisplay display(100, 100);  // scaled by 2, at y = 25
  TestTouch touch;
  VNCClient client(network, display);
  client.setPassword("secret");
  client.setTouch(&touch);
  client.setReconnect(1);
  client.onBell = [&]() { ++bells; };
  client.onClipboard = [&](const char* text) { received = text; };
  client.onConnect = [&]() { ++connects; };
  client.onDisconnect = [&](const char* text) { reason = text; };
  client.begin("test");
  run(server, client, 300);
  CHECK(connects == 1 && std::string(client.name()) == "remote");

  touch.touched = true;
  touch.x = 10;
  touch.y = 35;
  run(server, client, 5);
  touch.x = 99;
  touch.y = 99;  // below the picture
  run(server, client, 5);
  touch.touched = false;
  run(server, client, 5);
  CHECK(events.size() == 3);
  CHECK(events[0].x == 20 && events[0].y == 20 && events[0].buttons == 1);
  CHECK(events[1].x == 198 && events[1].y == 98 && events[1].buttons == 1);
  CHECK(events[2].x == 198 && events[2].buttons == 0);

  client.type("Hi!\n");
  client.sendClipboard("from client");
  server.bell();
  server.setClipboard("from server");
  run(server, client, 300);
  CHECK(typed == "Hi!\n" && clipboard == "from client");
  CHECK(bells == 1 && received == "from server");

  // connects again
  network.link->open = false;
  client.loop();
  CHECK(!client.isConnected() && reason == "connection lost");
  delay(3);
  run(server, client, 300);
  CHECK(client.isConnected() && connects == 2);
  // but not after end()
  client.end();
  delay(3);
  const int attempts = network.attempts;
  run(server, client, 10);
  CHECK(!client.isConnected() && network.attempts == attempts);

  // a wrong password is not tried again: the server would block us
  client.setPassword("wrong");
  client.begin("test");
  run(server, client, 100);
  CHECK(reason == "Wrong password" && !client.isConnected());
  delay(3);
  run(server, client, 10);
  CHECK(network.attempts == attempts + 1);
}

/// Plays the server
struct Script {
  TestConnector network;
  TestDisplay display{32, 32};
  VNCClient client{network, display};
  std::string reason;

  Script() {
    client.onDisconnect = [this](const char* text) { reason = text; };
    client.begin("test");
  }
  void send(const std::vector<uint8_t>& data) {
    auto& to = network.link->toClient;
    to.insert(to.end(), data.begin(), data.end());
    for (int i = 0; i < 500; ++i) client.loop();
  }
  void text(const std::string& s) {
    send(std::vector<uint8_t>(s.begin(), s.end()));
  }
  std::vector<uint8_t> get() {
    auto& from = network.link->toServer;
    std::vector<uint8_t> data(from.begin(), from.end());
    from.clear();
    return data;
  }
  void init(uint16_t w, uint16_t h) {
    std::vector<uint8_t> msg(24, 0);
    putU16(&msg[0], w);
    putU16(&msg[2], h);
    send(msg);
  }
  void login() {
    text("RFB 003.008\n");
    send({1, 1});
    send({0, 0, 0, 0});
    init(32, 32);
    CHECK(client.isConnected());
    get();
  }
  void rect(int x, int y, int w, int h, int32_t encoding) {
    std::vector<uint8_t> msg(16, 0);
    msg[3] = 1;
    putU16(&msg[4], uint16_t(x));
    putU16(&msg[6], uint16_t(y));
    putU16(&msg[8], uint16_t(w));
    putU16(&msg[10], uint16_t(h));
    putU32(&msg[12], uint32_t(encoding));
    send(msg);
  }
};

static void testLogin() {
  using Bytes = std::vector<uint8_t>;
  {  // 3.3: the server decides
    Script s;
    s.text("RFB 003.003\n");
    s.send({0, 0, 0, 1});
    const Bytes data = s.get();
    CHECK(std::string(data.begin(), data.end() - 1) == "RFB 003.003\n");
    CHECK(data.back() == 1);
    s.init(8, 8);
    CHECK(s.client.isConnected());
  }
  {  // 3.7: no result
    Script s;
    s.text("RFB 003.007\n");
    s.get();
    s.send({2, 16, 1});
    CHECK((s.get() == Bytes{1, 1}));
    s.init(8, 8);
    CHECK(s.client.isConnected());
  }
  // higher versions
  for (const char* version : {"RFB 003.889\n", "RFB 004.001\n", "RFB 005.000\n"}) {
    Script s;
    s.text(version);
    const Bytes data = s.get();
    CHECK(std::string(data.begin(), data.end()) == "RFB 003.008\n");
  }
  const struct {
    Bytes data;
    const char* reason;
  } errors[] = {
      {{0, 0, 0, 0, 4, 'b', 'u', 's', 'y'}, "busy"},
      {{2, 19, 30}, "the server requires an unsupported security type"},
      {{1, 2}, "password required"},
  };
  for (auto& e : errors) {
    Script s;
    s.text("RFB 003.008\n");
    s.send(e.data);
    CHECK(s.reason == e.reason);
  }
  Script s;
  s.text("HTTP/1.1 400");
  CHECK(s.reason == "not a VNC server");

  // not reachable
  s.network.reachable = false;
  CHECK(!s.client.begin("test"));
  CHECK(std::string(s.client.error()) == "no answer from the server");
}

static void testRaw() {
  Script s;
  s.login();
  Surface remote(32, 32, tinygpu::FontRGB565);
  remote.begin();
  for (size_t i = 0; i < 32 * 32; ++i)
    remote.setPixel(i % 32, i / 32, RGB565(uint16_t(rand())));
  s.rect(0, 0, 32, 32, 0);
  std::vector<uint8_t> data(remote.data(), remote.data() + remote.size());
  s.send(data);
  check(s.display, remote, 32, 32);
  // requests the next one
  CHECK((s.get() == std::vector<uint8_t>{3, 1, 0, 0, 0, 0, 0, 32, 0, 32}));
  // an empty rectangle, a color map and texts of any length are no problem
  s.rect(5, 5, 0, 7, 0);
  s.send({1, 0, 0, 0, 0, 1, 1, 2, 3, 4, 5, 6});
  std::vector<uint8_t> cut(8 + 5000, 'x');
  cut[0] = 3;
  putU32(&cut[4], 5000);
  std::string text;
  s.client.onClipboard = [&](const char* t) { text = t; };
  s.send(cut);
  CHECK(text.size() == TINYVNC_MAX_CLIPBOARD);
  CHECK(s.client.isConnected());
}

static void testInvalid() {
  // data of a hostile or broken server must not write outside of the buffers
  struct {
    int x, y, w, h, encoding;
    std::vector<uint8_t> data;
    const char* reason;
  } cases[] = {
      {20, 0, 16, 16, 0, {}, "invalid rectangle"},
      {0, 65535, 1, 2, 5, {}, "invalid rectangle"},
      {0, 0, 8, 8, 7, {}, "unknown encoding"},
      {0, 0, 8, 8, 5, {8, 1, 0x70, 0x10}, "invalid tile"},
      {0, 0, 0, 0, -223, {}, "the remote screen is empty"},
  };
  for (auto& c : cases) {
    Script s;
    s.login();
    s.rect(c.x, c.y, c.w, c.h, c.encoding);
    s.send(c.data);
    CHECK(s.reason == c.reason);
  }
  // random data
  for (int i = 0; i < 300; ++i) {
    Script s;
    s.login();
    if (i % 2 == 0) s.rect(0, 0, 32, 32, 5);
    std::vector<uint8_t> noise(3000);
    for (uint8_t& b : noise) b = uint8_t(rand() % (i % 3 == 0 ? 32 : 256));
    s.send(noise);
  }
}

static void testLog() {
  TestLog log;
  {
    Script s;
    CHECK(!s.client.begin(nullptr));
    CHECK(log.take("[ERROR] VNC: no host defined") == 1);
    s.network.reachable = false;
    CHECK(!s.client.begin("test", 5901));
    CHECK(log.take("[WARN] VNC: no answer from the server test:5901") == 1);
    s.client.setReconnect(0);
    CHECK(!s.client.begin("test"));
    CHECK(log.take("[ERROR] VNC: no answer from the server") == 1);
  }
  {  // final
    Script s;
    s.text("RFB 003.008\n");
    s.send({1, 2});
    CHECK(log.take("[ERROR] VNC: disconnected: password required") == 1);
  }
  {  // tried again
    Script s;
    s.login();
    s.rect(0, 0, 8, 8, 7);
    CHECK(log.take("[WARN] VNC: disconnected: unknown encoding") == 1);
  }
  {  // regular end
    Script s;
    s.login();
    s.client.end();
    CHECK(log.text.empty());
  }
}

int main() {
  VNCLogger.setLevel(VNCLoggerClass::ERROR);
  const char* selected = getenv("TVNC_TEST");
  const struct {
    const char* name;
    void (*run)();
  } tests[] = {
      {"picture", testPicture}, {"resize", testResize},
      {"input", testInput},     {"login", testLogin},
      {"raw", testRaw},         {"invalid", testInvalid},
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
