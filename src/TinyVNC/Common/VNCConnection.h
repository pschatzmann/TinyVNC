#pragma once
/**
 * @file VNCConnection.h
 * @brief The network as seen by TinyVNC: small interfaces, so that the
 * protocol does not depend on a network library and can be tested without any
 * network. VNCNetwork.h implements them for the Arduino network libraries.
 */
#include <stddef.h>
#include <stdint.h>

#include <memory>

namespace tinyvnc {

/**
 * @brief A TCP connection. No method except write() may block.
 */
class VNCConnection {
 public:
  virtual ~VNCConnection() = default;
  virtual bool connected() = 0;
  /// Number of bytes which can be read without blocking
  virtual int available() = 0;
  virtual int read(uint8_t* data, size_t len) = 0;
  /// Writes everything. Returns less than len if the connection is broken.
  virtual size_t write(const uint8_t* data, size_t len) = 0;
  /// False if a write would block now, because the peer is too slow
  virtual bool writable() { return true; }
  virtual void stop() = 0;
};

/**
 * @brief Source of the connections of a server.
 */
class VNCListener {
 public:
  virtual ~VNCListener() = default;
  virtual bool begin() = 0;
  virtual void end() = 0;
  /// The next new connection or nullptr: does not block
  virtual std::unique_ptr<VNCConnection> accept() = 0;
};

/**
 * @brief Establishes the connections of a client.
 */
class VNCConnector {
 public:
  virtual ~VNCConnector() = default;
  /// The connection or nullptr if it failed. This may block.
  virtual std::unique_ptr<VNCConnection> connect(const char* host,
                                                 uint16_t port) = 0;
};

}  // namespace tinyvnc
