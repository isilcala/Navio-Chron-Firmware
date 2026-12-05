#pragma once
// HID 传输层统一接口：USB / BLE 各自实现，运行时只激活一个
#include <Arduino.h>

namespace navio {

class ITransport {
 public:
  virtual ~ITransport() {}
  virtual void begin() = 0;
  virtual bool isConnected() = 0;
  virtual const char* name() = 0;
  // 修饰键+键码和弦：usage=0 表示仅修饰键；键码均为 HID Usage ID
  virtual void pressChord(uint8_t modMask, uint16_t usage) = 0;
  virtual void releaseChord(uint8_t modMask, uint16_t usage) = 0;
  virtual void releaseAll() = 0;
  virtual void consumerPress(uint16_t usage) = 0;
  virtual void consumerRelease(uint16_t usage) = 0;
  // 鼠标报告：buttons 为绝对按钮状态（bit0 左 / bit1 右 / bit2 中），dx/dy 为相对位移。
  // 返回传输层是否已接收该报告；false 时调用方需要重试或放弃（USB 端点忙、BLE 未订阅等）。
  virtual bool mouseReport(uint8_t buttons, int8_t dx, int8_t dy) = 0;
  // 滚轮与 mouseReport 共用同一个鼠标报告：必须带上当前按钮状态，否则会提前松开按住的键。
  virtual void mouseWheel(int8_t dy) = 0;
};

}  // namespace navio
