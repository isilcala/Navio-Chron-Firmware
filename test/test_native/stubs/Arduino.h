#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

extern uint32_t fakeMillis;

inline uint32_t millis() { return fakeMillis; }
inline uint32_t esp_random() { return 0x5A; }

// 生产代码里的诊断输出：宿主测试只看状态，不看日志内容
struct FakeSerial {
  void begin(unsigned long) {}
  void println(const char*) {}
  template <typename... Args>
  void printf(const char*, Args...) {}
};
inline FakeSerial Serial;
