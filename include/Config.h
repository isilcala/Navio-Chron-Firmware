#pragma once
// 可调参数集中处
#include <Arduino.h>

namespace navio {

// —— 输入扫描 ——
constexpr uint32_t INPUT_POLL_INTERVAL_US = 1000;  // 矩阵+编码器轮询周期
constexpr uint8_t  KEY_DEBOUNCE_TICKS = 3;         // 连续 N 次采样一致才认定状态变化
constexpr uint16_t ROW_SETTLE_US = 5;              // 行驱动后的电平稳定时间
constexpr uint32_t ENCODER_PULSE_US = 3000;        // 编码器点触动作的按下保持时间

// 编码器分频：原始四倍频计数 / 除数 = 触发次数。
// 上游固件全脉冲编码器用 2（每个棘齿触发 2 次），沿用其手感，硬件实测后可调。
constexpr int ENC_DETENT_DIVISOR[3] = {2, 2, 2};

// —— iPadOS 辅助触控旋转（实验参数，待真机调优）——
constexpr uint32_t ASSISTIVE_ROTATE_CLICK_MS = 30;
constexpr uint32_t ASSISTIVE_ROTATE_ENTER_WAIT_MS = 150;
constexpr int8_t ASSISTIVE_ROTATE_STEP = 8;
// 鼠标报告送不出去时的最长重试时间，超过即中止手势：不让固件停在主机并未进入的"旋转中"。
// USB 端点忙通常 1–2ms 内恢复；BLE 未订阅/未连接时重试无意义。100ms 为待真机调优的估计值。
constexpr uint32_t ASSISTIVE_ROTATE_DELIVERY_TIMEOUT_MS = 100;

// —— BLE 报告预热 ——
// 连接后首帧 notify 会被主机握手期丢弃（D12）：先发空报告垫场，真实报告等这段时间再发。
// 键盘路径沿用实测值；鼠标路径为同值推定，待真机验证。
constexpr uint32_t BLE_PRIME_SETTLE_MS = 50;

// —— BOOT 键短按测试键 ——
// 裸板调试用：短按发送 'a' 并保持这么久再松开（非阻塞，不能卡住主循环里的手势时序）。
constexpr uint32_t BOOT_TEST_KEY_HOLD_MS = 300;

// —— 电源 ——
// 分压比 2026-11-03 实测标定：电池 3.76V → GPIO3 1.713V（=2.195，非假设的 ÷2）。
// 充电中（含充电头：USB 不枚举）节点被充电电路抬高，读数偏高甚至 100%——接受，简单优先（D25）。
constexpr float BATTERY_DIVIDER_RATIO = 2.195f;
constexpr uint32_t BATTERY_CHECK_INTERVAL_MS = 5 * 1000;  // 5s：拔线后 ≤5s 恢复真值；采样功耗可忽略
// 消抖（D25）：EMA 平滑电压 + 连续 N 次采样一致才更新电量（同 KEY_DEBOUNCE_TICKS 习惯）。
// 尾段 1% 仅 ≈25mV，边界 5/6/5 抖动会让 Windows 低电提示反复弹出
constexpr float BATTERY_EMA_ALPHA = 0.35f;
constexpr uint8_t BATTERY_CONFIRM_SAMPLES = 2;
constexpr uint8_t BATTERY_LOW_PERCENT = 5;  // ≈3.43V；与 Windows 5% 低电提示一致（D25 四修）
// 无线正式电源间隔：5min 关按键灯，15min 深睡；USB 与 IGNORE_MATRIX 诊断构建禁用。
constexpr uint32_t POWER_LIGHTING_IDLE_MS = 5 * 60 * 1000;
constexpr uint32_t POWER_DEEP_SLEEP_MS = 15 * 60 * 1000;
// 放电曲线 {毫伏, 电量%} 降序，分段线性插值替代线性折算（锂电平台期 S 形）。
// 0% 锚 3.00V：实测力竭 2.865V，3.0-3.1V 为安全下限。
// 100% 锚 4.10V（D25 五修）：TP4054 CV 虽是 4.2V，但满充拔线后静置电压回落到
// ~4.10V（实测显示 92%），锚 4.2 导致"充满却显示 92%"；4.10-4.20V 段折进 100%。
constexpr uint16_t BATTERY_CURVE[][2] = {
    {4100, 100}, {4000, 83}, {3900, 72}, {3800, 55}, {3750, 45},
    {3700, 35},  {3650, 25}, {3600, 17}, {3500, 8},  {3400, 4},  {3300, 2},
    {3200, 1},   {3000, 0},
};

// —— LED ——
constexpr uint8_t LED_BRIGHTNESS = 48;      // 0-255，电池模式考虑功耗
constexpr uint32_t LED_TICK_INTERVAL_MS = 20;
constexpr uint32_t LED_REACTIVE_FADE_MS = 500;
constexpr uint32_t LED_REACTIVE_CONFIRM_MS = 50;
constexpr uint32_t LED_BREATH_PERIOD_MS = 8000;
constexpr uint32_t LED_BREATH_PEAK_HOLD_MS = 500;
constexpr uint32_t LED_BREATH_DARK_HOLD_MS = 500;
constexpr uint32_t LED_COLOR_CYCLE_PERIOD_MS = 16000;
constexpr uint32_t LED_MARQUEE_STEP_MS = 1200;

// —— 预设 ——
constexpr const char* PREFS_NAMESPACE = "navio";
constexpr const char* PREFS_KEY_PRESET = "preset";

// —— 侧键（单击=切预设，5s 长按=配对；上电按住=下载模式）——
constexpr uint32_t SIDE_HOLD_PAIRING_MS = 5000;  // 5s：到位即清绑定并进入配对
constexpr uint32_t SIDE_BOOT_STABLE_MS = 10;     // 上电按住需连续稳定 10ms
constexpr uint32_t SIDE_BOOT_WINDOW_MS = 30;     // 启动消抖最长检测窗口

}  // namespace navio
