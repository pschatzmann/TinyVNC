#pragma once
/**
 * @file VNCNetwork.h
 * @brief Connects TinyVNC with any Arduino network library that provides the
 * usual Server and Client classes: WiFi, Ethernet, ...
 */
#include <Arduino.h>

#include <memory>
#include <type_traits>
#include <utility>

#include "TinyVNC/Common/VNCConnection.h"
#include "TinyVNC/Common/VNCLogger.h"
#include "TinyVNCConfig.h"

#if defined(ESP32)
#include <esp_arduino_version.h>
#include <lwip/sockets.h>
#if ESP_ARDUINO_VERSION_MAJOR >= 3
#include <Network.h>
#endif
#define TINYVNC_HAS_SELECT 1
#elif !defined(ARDUINO) && __has_include(<sys/select.h>)
#include <sys/select.h>  // desktop
#define TINYVNC_HAS_SELECT 1
#else
#define TINYVNC_HAS_SELECT 0
#endif

namespace tinyvnc {

/// The network libraries provide different optional methods: find out which
namespace detail {
template <typename T, typename = void>
struct HasFd : std::false_type {};
template <typename T>
struct HasFd<T, decltype(void(std::declval<T&>().fd()))> : std::true_type {};

template <typename T, typename = void>
struct HasNoDelay : std::false_type {};
template <typename T>
struct HasNoDelay<T, decltype(void(std::declval<T&>().setNoDelay(true)))>
    : std::true_type {};

template <typename T, typename = void>
struct HasAvailableForWrite : std::false_type {};
template <typename T>
struct HasAvailableForWrite<
    T, decltype(void(std::declval<T&>().availableForWrite()))>
    : std::true_type {};

template <typename T, typename = void>
struct HasAccept : std::false_type {};
template <typename T>
struct HasAccept<T, decltype(void(std::declval<T&>().accept()))>
    : std::true_type {};

template <typename T, typename = void>
struct HasHasClient : std::false_type {};
template <typename T>
struct HasHasClient<T, decltype(void(std::declval<T&>().hasClient()))>
    : std::true_type {};

template <typename T, typename = void>
struct HasStop : std::false_type {};
template <typename T>
struct HasStop<T, decltype(void(std::declval<T&>().stop()))> : std::true_type {
};

/// Starts the TCP/IP stack: opening a socket crashes without it, e.g. if this
/// is done before WiFi.begin()
inline void beginNetwork() {
#if defined(ESP32) && ESP_ARDUINO_VERSION_MAJOR >= 3
  if (!Network.begin())
    VNCLogger.log(VNCLoggerClass::ERROR, "the TCP/IP stack did not start");
#endif
}
}  // namespace detail

/**
 * @brief VNCConnection for an Arduino Client class (WiFiClient,
 * EthernetClient, ...)
 */
template <typename ClientT>
class VNCNetworkConnection : public VNCConnection {
 public:
  explicit VNCNetworkConnection(const ClientT& client) : client_(client) {
    // Input events are small and need to be answered immediately
    if constexpr (detail::HasNoDelay<ClientT>::value) client_.setNoDelay(true);
#if !defined(ARDUINO)
    // available() of the desktop emulation waits for data up to the timeout
    client_.setTimeout(0);
#endif
  }
  ~VNCNetworkConnection() override { stop(); }

  bool connected() override { return !stopped_ && client_.connected(); }
  int available() override { return client_.available(); }
  int read(uint8_t* data, size_t len) override {
    return client_.read(data, len);
  }

  size_t write(const uint8_t* data, size_t len) override {
    // a single write may be incomplete, e.g. when it is bigger than the socket
    // buffer of an Ethernet chip
    size_t done = 0;
    uint32_t progress = millis();
    while (done < len) {
      size_t n = len - done;
      if (n > kMaxWrite) n = kMaxWrite;
      const size_t written = client_.write(data + done, n);
      if (written > 0 && written <= n) {
        done += written;
        progress = millis();
      } else {
        if (!client_.connected()) break;
        if (millis() - progress > kWriteTimeoutMs) {
          VNCLogger.log(VNCLoggerClass::WARN, "write timeout");
          break;
        }
        delay(1);
      }
    }
    return done;
  }

  bool writable() override {
#if TINYVNC_HAS_SELECT
    if constexpr (detail::HasFd<ClientT>::value) {
      const int fd = client_.fd();
      if (fd < 0) return false;
      if (fd < FD_SETSIZE) {
        fd_set set;
        FD_ZERO(&set);
        FD_SET(fd, &set);
        struct timeval noWait = {0, 0};
        return select(fd + 1, nullptr, &set, nullptr, &noWait) > 0;
      }
    }
#endif
    if constexpr (detail::HasAvailableForWrite<ClientT>::value) {
      // Libraries that do not support it always report 0 (from Print), so it
      // is used only after it has reported something.
      const int n = client_.availableForWrite();
      if (n > 0) knowsAvailableForWrite_ = true;
      if (knowsAvailableForWrite_) return n >= int(kMaxWrite);
    }
    return true;
  }

  void stop() override {
    if (stopped_) return;
    stopped_ = true;
    client_.stop();
  }

 private:
  static constexpr size_t kMaxWrite = 1024;
  static constexpr uint32_t kWriteTimeoutMs = 5000;
  ClientT client_;
  bool stopped_ = false;
  bool knowsAvailableForWrite_ = false;
};

/**
 * @brief The network used by the VNC server: include the network library of
 * your choice and use its server class as template parameter.
 *
 * @code
 *   #include <WiFi.h>
 *   VNCNetwork<WiFiServer> network;
 *
 *   #include <Ethernet.h>
 *   VNCNetwork<EthernetServer> network;
 * @endcode
 *
 * The class needs a constructor with the port and the methods begin() and
 * accept(). On the ESP32 WiFiServer covers all interfaces of the core,
 * including Ethernet via ETH.h; EthernetServer is for the Arduino Ethernet
 * library.
 */
template <typename ServerT>
class VNCNetwork : public VNCListener {
  // available() of these libraries is no replacement: it reports a client only
  // after it has sent something, but in VNC the server has to begin
  static_assert(detail::HasAccept<ServerT>::value,
                "The server class has no accept(): please update the library");

 public:
  using ClientT = typename std::decay<
      decltype(std::declval<ServerT&>().accept())>::type;

  explicit VNCNetwork(uint16_t port = TINYVNC_PORT) : server_(port) {}

  bool begin() override {
    detail::beginNetwork();
    server_.begin();
    // Most libraries report like this if the server is listening
    if constexpr (std::is_constructible<bool, ServerT&>::value)
      return static_cast<bool>(server_);
    else
      return true;
  }

  void end() override {
    if constexpr (detail::HasStop<ServerT>::value) server_.stop();
  }

  std::unique_ptr<VNCConnection> accept() override {
    // accept() of the desktop emulation waits for a client: so check first
    if constexpr (detail::HasHasClient<ServerT>::value) {
      if (!server_.hasClient()) return nullptr;
    }
    ClientT client = server_.accept();
    if (!client) return nullptr;
    return std::unique_ptr<VNCConnection>(
        new VNCNetworkConnection<ClientT>(client));
  }

  /// The server object of the network library
  ServerT& server() { return server_; }

 private:
  ServerT server_;
};

/**
 * @brief The network used by the VNC client: use the client class of the
 * network library of your choice as template parameter, e.g.
 * VNCNetworkClient<WiFiClient> or VNCNetworkClient<EthernetClient>.
 */
template <typename ClientT>
class VNCNetworkClient : public VNCConnector {
 public:
  std::unique_ptr<VNCConnection> connect(const char* host,
                                         uint16_t port) override {
    detail::beginNetwork();
    ClientT client;
    if (!client.connect(host, port)) return nullptr;
    return std::unique_ptr<VNCConnection>(
        new VNCNetworkConnection<ClientT>(client));
  }
};

}  // namespace tinyvnc
