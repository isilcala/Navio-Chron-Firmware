#pragma once

#include <Arduino.h>

#include "hid/ITransport.h"

namespace navio {

// iPadOS 辅助触控旋转手势（D46，实验）：
// 大旋钮下压进入（鼠标中键唤出辅助触控菜单 → 左键确认中心），转动发送相对 X，
// 再次下压退出发送右键。鼠标报告经发送队列重试，直到传输层确认接收；送不出去时整体
// 中止，不让固件停留在主机并未进入的"旋转中"。
class AssistiveRotate {
 public:
  void toggle(ITransport& transport, uint32_t now);
  void rotate(ITransport& transport, int8_t direction, uint32_t now);
  void tick(uint32_t now);
  void reset(uint32_t now);

  bool active() const { return stage_ == Stage::Active; }

 private:
  enum class Stage : uint8_t {
    Idle,
    ReleaseActivator,
    ConfirmCenter,
    ReleaseCenter,
    Active,
    ReleaseExit,
  };

  void queue_(uint8_t buttons, int dx, uint32_t now);
  bool flush_();
  void abort_();

  ITransport* transport_ = nullptr;
  Stage stage_ = Stage::Idle;
  uint32_t deadline_ = 0;
  // 发送队列：按钮状态是绝对值（后来者覆盖），相对位移累加；未送达前状态机不推进。
  bool pending_ = false;
  uint8_t pendingButtons_ = 0;
  int16_t pendingDx_ = 0;
  uint32_t pendingSince_ = 0;
  // 进入过程中的转动先累积，进入完成时一次发出。
  int16_t bufferedDx_ = 0;
  // 进入过程中再次按下：进入完成后立即退出。
  bool exitPending_ = false;
};

}  // namespace navio
