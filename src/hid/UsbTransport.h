#pragma once
// S3 原生 USB (Adafruit_TinyUSB)：键盘、消费控制、鼠标各自独立 HID 接口
#include "hid/HidInputState.h"
#include "hid/ITransport.h"

namespace navio {

class UsbTransport : public ITransport {
 public:
  void begin() override;
  bool isConnected() override;
  const char* name() override { return "USB"; }
  void pressChord(uint8_t modMask, uint16_t usage) override;
  void releaseChord(uint8_t modMask, uint16_t usage) override;
  void releaseAll() override;
  void consumerPress(uint16_t usage) override;
  void consumerRelease(uint16_t usage) override;
  bool mouseReport(uint8_t buttons, int8_t dx, int8_t dy) override;
  void mouseWheel(int8_t dy) override;

 private:
  HidInputState state_;
  uint8_t mouseButtons_ = 0;  // 最近一次鼠标报告的按钮状态，供滚轮报告沿用
  void sendKeyboardReport_();
  void sendConsumerReport_();
};

}  // namespace navio
