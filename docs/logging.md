# Logging

TinyVNC logs all problems. Define the output at the beginning of `setup()`:

```C++
Serial.begin(115200);
VNCLogger.begin(Serial);
```

Without this the messages are written with `printf()`, which does not reach the serial monitor on many boards, e.g. the RP2040 or an ESP32-S3 with USB CDC.

| Level | |
|---|---|
| `ERROR` | Something does not work: not enough memory, the network does not listen, the display failed, a login that is not tried again (e.g. wrong password) |
| `WARN` | A connection failed or was rejected: wrong password, too many viewers, timeout, protocol error, lost connection; or something got lost: truncated clipboard, too many keys or clicks |
| `INFO` | Viewers that connect and disconnect |

The default is `INFO`. To see less, pass the level to `begin()` or change it later:

```C++
VNCLogger.begin(Serial, VNCLoggerClass::WARN);
VNCLogger.setLevel(VNCLoggerClass::NONE);
```

The first parameter can be any Arduino `Print`, e.g. a file. Problems that would occur again and again, such as a failing display, are logged only once until it works again.

In addition the methods that can fail, such as `begin()`, return `false`, and the client provides the reason with `error()` and `onDisconnect`.
