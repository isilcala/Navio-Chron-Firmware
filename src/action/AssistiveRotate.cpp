#include "action/AssistiveRotate.h"

#include "Config.h"

namespace navio {

namespace {

constexpr uint8_t MOUSE_LEFT = 1 << 0;
constexpr uint8_t MOUSE_RIGHT = 1 << 1;
constexpr uint8_t MOUSE_MIDDLE = 1 << 2;

bool due(uint32_t now, uint32_t deadline) {
  return static_cast<int32_t>(now - deadline) >= 0;
}

}  // namespace

void AssistiveRotate::toggle(ITransport& transport, uint32_t now) {
  if (transport_ && transport_ != &transport) abort_();  // 传输已更换：旧手势作废
  switch (stage_) {
    case Stage::Idle:
      transport_ = &transport;
      exitPending_ = false;
      bufferedDx_ = 0;
      queue_(MOUSE_MIDDLE, 0, now);
      stage_ = Stage::ReleaseActivator;
      deadline_ = now + ASSISTIVE_ROTATE_CLICK_MS;
      break;
    case Stage::Active:
      queue_(MOUSE_RIGHT, 0, now);
      stage_ = Stage::ReleaseExit;
      deadline_ = now + ASSISTIVE_ROTATE_CLICK_MS;
      break;
    case Stage::ReleaseExit:
      break;  // 正在退出：忽略
    default:
      // 进入过程中再次按下：进入完成后立即退出，主机收到完整的进入+退出序列，
      // 而不是停在半开的辅助触控菜单上。
      exitPending_ = true;
      break;
  }
}

void AssistiveRotate::rotate(ITransport& transport, int8_t direction, uint32_t now) {
  if (!direction || transport_ != &transport) return;
  const int delta = direction * ASSISTIVE_ROTATE_STEP;
  if (stage_ == Stage::Active) {
    queue_(0, delta, now);
  } else if (stage_ != Stage::Idle && stage_ != Stage::ReleaseExit) {
    // 进入过程中不能覆盖在途的按下报告，先累积，进入完成时一次发出。
    const int total = bufferedDx_ + delta;
    bufferedDx_ = total > 127 ? 127 : total < -127 ? -127 : static_cast<int16_t>(total);
  }
}

void AssistiveRotate::tick(uint32_t now) {
  if (!transport_) return;
  if (pending_) {
    if (!flush_()) {
      if (due(now, pendingSince_ + ASSISTIVE_ROTATE_DELIVERY_TIMEOUT_MS)) abort_();
      return;
    }
  }
  if (stage_ == Stage::Idle) {
    transport_ = nullptr;  // 收尾的释放报告已送达
    return;
  }
  if (!due(now, deadline_)) return;
  switch (stage_) {
    case Stage::ReleaseActivator:
      queue_(0, 0, now);
      stage_ = Stage::ConfirmCenter;
      deadline_ = now + ASSISTIVE_ROTATE_ENTER_WAIT_MS;
      break;
    case Stage::ConfirmCenter:
      queue_(MOUSE_LEFT, 0, now);
      stage_ = Stage::ReleaseCenter;
      deadline_ = now + ASSISTIVE_ROTATE_CLICK_MS;
      break;
    case Stage::ReleaseCenter:
      queue_(0, 0, now);
      stage_ = Stage::Active;
      if (exitPending_) {
        exitPending_ = false;
        bufferedDx_ = 0;
        queue_(MOUSE_RIGHT, 0, now);
        stage_ = Stage::ReleaseExit;
        deadline_ = now + ASSISTIVE_ROTATE_CLICK_MS;
      } else if (bufferedDx_) {
        queue_(0, bufferedDx_, now);
        bufferedDx_ = 0;
      }
      break;
    case Stage::ReleaseExit:
      queue_(0, 0, now);
      stage_ = Stage::Idle;
      break;
    default:
      break;
  }
}

void AssistiveRotate::reset(uint32_t now) {
  if (!transport_) return;
  switch (stage_) {
    case Stage::Idle:
    case Stage::ReleaseExit:
      break;  // 收尾的释放报告还在重试：让它发完
    case Stage::Active:
      // 主机已在旋转模式：必须发完整的退出右键。
      queue_(MOUSE_RIGHT, 0, now);
      stage_ = Stage::ReleaseExit;
      deadline_ = now + ASSISTIVE_ROTATE_CLICK_MS;
      break;
    default:
      // 进入未完成：只撤掉在途的按下，不发退出右键（主机还没进入旋转模式）。
      queue_(0, 0, now);
      stage_ = Stage::Idle;
      break;
  }
  bufferedDx_ = 0;
  exitPending_ = false;
}

void AssistiveRotate::queue_(uint8_t buttons, int dx, uint32_t now) {
  if (!pending_) pendingSince_ = now;
  const int total = (pending_ ? pendingDx_ : 0) + dx;
  pending_ = true;
  pendingButtons_ = buttons;
  pendingDx_ = total > 127 ? 127 : total < -127 ? -127 : static_cast<int16_t>(total);
  flush_();
}

bool AssistiveRotate::flush_() {
  if (!pending_) return true;
  if (!transport_ || !transport_->mouseReport(pendingButtons_, static_cast<int8_t>(pendingDx_), 0)) {
    return false;
  }
  pending_ = false;
  pendingDx_ = 0;
  return true;
}

void AssistiveRotate::abort_() {
  pending_ = false;
  pendingButtons_ = 0;
  pendingDx_ = 0;
  bufferedDx_ = 0;
  exitPending_ = false;
  stage_ = Stage::Idle;
  transport_ = nullptr;
}

}  // namespace navio
