#include <Arduino.h>
#include <unity.h>

#include <array>
#include <string>
#include <vector>

#include <Preferences.h>

#include "ByteOrder.h"
#include "Config.h"
#include "PresetManager.h"
#include "action/AssistiveRotate.h"
#include "led/LedController.h"
#include "mapping/PresetRecord.h"
#include "proto/Crc.h"

uint32_t fakeMillis = 0;
std::vector<uint32_t> fakeNeoPixelPixels;
std::vector<std::vector<uint32_t>> fakeNeoPixelFrames;

namespace {

using namespace navio;

constexpr uint8_t kAccent[3] = {100, 50, 25};

InstalledPreset validPreset() {
  InstalledPreset preset = {};
  preset.id = 42;
  strcpy(preset.name, "剪映");
  preset.preset.name = preset.name;
  preset.preset.accent[0] = 12;
  preset.preset.accent[1] = 34;
  preset.preset.accent[2] = 56;
  preset.preset.rgbMode = 9;
  preset.platform = 2;
  preset.preset.btn[0] = actKey(MOD_CTRL | MOD_SHIFT, HID_C);
  preset.preset.btn[1] = actConsumer(CONSUMER_PLAY_PAUSE);
  preset.preset.enc[2][0] = actWheel(3, MOD_CTRL);
  preset.preset.enc[2][1] = actWheel(-3, MOD_CTRL);
  return preset;
}

std::array<uint8_t, PRESET_RECORD_SIZE> recordOf(const InstalledPreset& preset) {
  std::array<uint8_t, PRESET_RECORD_SIZE> record = {};
  encodePresetRecord(preset, record.data());
  return record;
}

InstalledPreset presetWith(uint8_t id, const char* name) {
  InstalledPreset preset = validPreset();
  preset.id = id;
  strcpy(preset.name, name);
  preset.preset.name = preset.name;
  return preset;
}

std::vector<uint8_t>& nvs(const char* key) {
  return Preferences::store()["navio/" + std::string(key)];
}

// 写入两套动态预设（ID 2/3）并把活动预设切到 ID 3：顺序 [Test, A, B]
void seedInstalledPresets() {
  Preferences::store().clear();
  PresetManager manager;
  manager.begin();
  TEST_ASSERT_EQUAL_UINT8(kPresetCount, manager.count());
  TEST_ASSERT_EQUAL(PresetChangeResult::Ok,
                    manager.write(recordOf(presetWith(2, "A")).data(), PRESET_RECORD_SIZE));
  TEST_ASSERT_EQUAL(PresetChangeResult::Ok,
                    manager.write(recordOf(presetWith(3, "B")).data(), PRESET_RECORD_SIZE));
  manager.cycle();
  manager.cycle();
  TEST_ASSERT_EQUAL_UINT8(3, manager.activeId());
}

// 模拟更新版本固件写入的记录：动作 kind=9 本固件不认识，CRC 保持正确
std::array<uint8_t, PRESET_RECORD_SIZE> quarantineRecord(uint8_t id, const char* name) {
  std::array<uint8_t, PRESET_RECORD_SIZE> unknown = recordOf(presetWith(id, name));
  unknown[38] = 9;
  writeLe16(unknown.data() + 148, crc16(unknown.data(), 148));
  char key[5];
  snprintf(key, sizeof(key), "p_%02X", id);
  nvs(key) = std::vector<uint8_t>(unknown.begin(), unknown.end());
  return unknown;
}

struct MouseReport {
  uint8_t buttons;
  int8_t dx;
  int8_t dy;
};

class MockTransport : public ITransport {
 public:
  void begin() override {}
  bool isConnected() override { return true; }
  const char* name() override { return "mock"; }
  void pressChord(uint8_t, uint16_t) override {}
  void releaseChord(uint8_t, uint16_t) override {}
  void releaseAll() override {}
  void consumerPress(uint16_t) override {}
  void consumerRelease(uint16_t) override {}
  bool mouseReport(uint8_t buttons, int8_t dx, int8_t dy) override {
    if (!deliver) return false;  // 模拟 USB 端点忙 / BLE 未订阅
    mouseReports.push_back({buttons, dx, dy});
    return true;
  }
  void mouseWheel(int8_t) override {}

  bool deliver = true;
  std::vector<MouseReport> mouseReports;
};

void tickAt(LedController& leds, uint32_t at) {
  fakeMillis = at;
  leds.tick();
}

const std::vector<uint32_t>& lastFrame() {
  TEST_ASSERT_FALSE(fakeNeoPixelFrames.empty());
  return fakeNeoPixelFrames.back();
}

void assertKeysOff(int except = -1) {
  const auto& frame = lastFrame();
  for (int key = 0; key < 12; ++key) {
    if (key == except) {
      TEST_ASSERT_NOT_EQUAL(0, frame[LED_KEY_FIRST + key]);
    } else {
      TEST_ASSERT_EQUAL_HEX32(0, frame[LED_KEY_FIRST + key]);
    }
  }
}

void assertAllKeysOn() {
  const auto& frame = lastFrame();
  for (int key = 0; key < 12; ++key) {
    TEST_ASSERT_NOT_EQUAL(0, frame[LED_KEY_FIRST + key]);
  }
}

void testPresetRecordRoundTrip() {
  InstalledPreset source = validPreset();
  std::array<uint8_t, PRESET_RECORD_SIZE> record = {};
  encodePresetRecord(source, record.data());

  InstalledPreset decoded = {};
  TEST_ASSERT_EQUAL(PresetRecordResult::Ok,
                    decodePresetRecord(record.data(), record.size(), decoded));
  TEST_ASSERT_EQUAL_UINT8(42, decoded.id);
  TEST_ASSERT_EQUAL_STRING("剪映", decoded.name);
  TEST_ASSERT_EQUAL_PTR(decoded.name, decoded.preset.name);
  TEST_ASSERT_EQUAL_UINT8(9, decoded.preset.rgbMode);
  TEST_ASSERT_EQUAL_UINT8(2, decoded.platform);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(source.preset.accent, decoded.preset.accent, 3);
  TEST_ASSERT_EQUAL_UINT8(MOD_CTRL | MOD_SHIFT, decoded.preset.btn[0].mods);
  TEST_ASSERT_EQUAL_UINT16(HID_C, decoded.preset.btn[0].code);
  TEST_ASSERT_EQUAL_UINT16(CONSUMER_PLAY_PAUSE, decoded.preset.btn[1].code);
  TEST_ASSERT_EQUAL_INT8(3, decoded.preset.enc[2][0].wheelDy);
  TEST_ASSERT_EQUAL_UINT8(MOD_CTRL, decoded.preset.enc[2][0].mods);
  TEST_ASSERT_EQUAL_INT8(-3, decoded.preset.enc[2][1].wheelDy);

  std::array<uint8_t, PRESET_RECORD_SIZE> reencoded = {};
  encodePresetRecord(decoded, reencoded.data());
  TEST_ASSERT_EQUAL_UINT8_ARRAY(record.data(), reencoded.data(), record.size());
}

void testPresetRecordRejectsMalformedRecords() {
  InstalledPreset source = validPreset();
  std::array<uint8_t, PRESET_RECORD_SIZE> valid = {};
  encodePresetRecord(source, valid.data());
  InstalledPreset decoded = {};

  TEST_ASSERT_EQUAL(PresetRecordResult::Invalid,
                    decodePresetRecord(valid.data(), valid.size() - 1, decoded));

  auto record = valid;
  record[2] = 2;
  TEST_ASSERT_EQUAL(PresetRecordResult::UnsupportedVersion,
                    decodePresetRecord(record.data(), record.size(), decoded));

  record = valid;
  record[12] = 1;
  writeLe16(record.data() + 148, crc16(record.data(), 148));
  TEST_ASSERT_EQUAL(PresetRecordResult::Invalid,
                    decodePresetRecord(record.data(), record.size(), decoded));

  record = valid;
  record[148] ^= 0x01;
  TEST_ASSERT_EQUAL(PresetRecordResult::Invalid,
                    decodePresetRecord(record.data(), record.size(), decoded));

  source.preset.btn[0] = actWheel(1);
  encodePresetRecord(source, record.data());
  TEST_ASSERT_EQUAL(PresetRecordResult::Invalid,
                    decodePresetRecord(record.data(), record.size(), decoded));
}

void testTouchGestureRecordRoundTrip() {
  InstalledPreset source = validPreset();
  source.preset.btn[14] = actTouchGesture(TOUCH_GESTURE_ASSISTIVE_ROTATE);
  source.preset.enc[1][0] = actTouchGesture(TOUCH_GESTURE_ASSISTIVE_ROTATE);
  source.preset.enc[1][1] = actTouchGesture(TOUCH_GESTURE_ASSISTIVE_ROTATE);
  std::array<uint8_t, PRESET_RECORD_SIZE> record = {};
  encodePresetRecord(source, record.data());

  InstalledPreset decoded = {};
  TEST_ASSERT_EQUAL(PresetRecordResult::Ok,
                    decodePresetRecord(record.data(), record.size(), decoded));
  TEST_ASSERT_EQUAL_UINT8(Action::TouchGesture, decoded.preset.btn[14].kind);
  TEST_ASSERT_EQUAL_UINT16(TOUCH_GESTURE_ASSISTIVE_ROTATE, decoded.preset.btn[14].code);
  TEST_ASSERT_EQUAL_UINT8(Action::TouchGesture, decoded.preset.enc[1][0].kind);
  TEST_ASSERT_EQUAL_UINT8(Action::TouchGesture, decoded.preset.enc[1][1].kind);

  source.preset.btn[14].mods = MOD_SHIFT;
  encodePresetRecord(source, record.data());
  TEST_ASSERT_EQUAL(PresetRecordResult::Invalid,
                    decodePresetRecord(record.data(), record.size(), decoded));
}

void testPresetRecordHeaderForUnreadableRecords() {
  std::array<uint8_t, PRESET_RECORD_SIZE> record = recordOf(validPreset());
  uint8_t id = 0;
  char name[PRESET_NAME_MAX] = {};

  TEST_ASSERT_TRUE(decodePresetRecordHeader(record.data(), record.size(), id, name));
  TEST_ASSERT_EQUAL_UINT8(42, id);
  TEST_ASSERT_EQUAL_STRING("剪映", name);

  std::array<uint8_t, PRESET_RECORD_SIZE> future = record;
  future[2] = 2;  // 未知版本：动作无法解码，但头部完好时名称仍可用于显示
  writeLe16(future.data() + 148, crc16(future.data(), 148));
  TEST_ASSERT_TRUE(decodePresetRecordHeader(future.data(), future.size(), id, name));
  TEST_ASSERT_EQUAL_STRING("剪映", name);

  std::array<uint8_t, PRESET_RECORD_SIZE> corrupt = record;
  corrupt[148] ^= 0x01;
  TEST_ASSERT_FALSE(decodePresetRecordHeader(corrupt.data(), corrupt.size(), id, name));

  std::array<uint8_t, PRESET_RECORD_SIZE> badName = record;
  badName[14] = 0xFF;
  writeLe16(badName.data() + 148, crc16(badName.data(), 148));
  TEST_ASSERT_FALSE(decodePresetRecordHeader(badName.data(), badName.size(), id, name));

  TEST_ASSERT_FALSE(decodePresetRecordHeader(record.data(), record.size() - 1, id, name));
  TEST_ASSERT_FALSE(decodePresetRecordHeader(nullptr, record.size(), id, name));
}

void testPresetManagerQuarantinesUnreadableRecord() {
  seedInstalledPresets();
  const std::array<uint8_t, PRESET_RECORD_SIZE> unknown = quarantineRecord(3, "B");

  PresetManager manager;
  manager.begin();
  TEST_ASSERT_EQUAL_UINT8(3, manager.count());  // 其余预设照常加载，不再回退出厂
  TEST_ASSERT_EQUAL_UINT8(1, manager.entryAt(0).id);
  TEST_ASSERT_EQUAL_UINT8(2, manager.entryAt(1).id);
  TEST_ASSERT_EQUAL_STRING("A", manager.entryAt(1).name);
  TEST_ASSERT_EQUAL_UINT8(3, manager.entryAt(2).id);
  TEST_ASSERT_EQUAL_STRING("B", manager.entryAt(2).name);  // 头部完好：沿用原名
  // 活动预设（ID 3）本身无法使用：内存态改用第一套可读预设
  TEST_ASSERT_EQUAL_UINT8(1, manager.activeId());
  TEST_ASSERT_EQUAL_STRING("Test", manager.active().name);

  std::array<uint8_t, PRESET_RECORD_SIZE> readBack = {};
  TEST_ASSERT_EQUAL(PresetChangeResult::Ok, manager.read(3, readBack.data()));
  TEST_ASSERT_EQUAL_UINT8_ARRAY(unknown.data(), readBack.data(), PRESET_RECORD_SIZE);
  TEST_ASSERT_EQUAL(PresetChangeResult::Ok, manager.read(2, readBack.data()));
  TEST_ASSERT_EQUAL_UINT8_ARRAY(recordOf(presetWith(2, "A")).data(), readBack.data(),
                                PRESET_RECORD_SIZE);
}

void testPresetManagerKeepsQuarantinedRecordAcrossCommits() {
  seedInstalledPresets();
  const std::array<uint8_t, PRESET_RECORD_SIZE> unknown = quarantineRecord(3, "B");
  PresetManager manager;
  manager.begin();

  manager.cycle();  // 提交后的 manifest 仍引用三套预设，隔离记录不被改写
  TEST_ASSERT_EQUAL_UINT8(3, manager.count());
  TEST_ASSERT_EQUAL_UINT8_ARRAY(unknown.data(), nvs("p_03").data(), PRESET_RECORD_SIZE);

  TEST_ASSERT_EQUAL(PresetChangeResult::Ok, manager.move(3, 1));  // 换序：按 ID 跟随
  TEST_ASSERT_EQUAL_UINT8(3, manager.entryAt(0).id);
  std::array<uint8_t, PRESET_RECORD_SIZE> readBack = {};
  TEST_ASSERT_EQUAL(PresetChangeResult::Ok, manager.read(3, readBack.data()));
  TEST_ASSERT_EQUAL_UINT8_ARRAY(unknown.data(), readBack.data(), PRESET_RECORD_SIZE);

  TEST_ASSERT_EQUAL(PresetChangeResult::Ok, manager.remove(3));  // 删除：manifest 不再引用
  TEST_ASSERT_EQUAL_UINT8(2, manager.count());
  TEST_ASSERT_EQUAL(PresetChangeResult::NotFound, manager.read(3, readBack.data()));
  // 记录本身按既有回收规则留在 NVS（上一份安装列表仍引用它），但已不可见
  TEST_ASSERT_EQUAL_UINT8_ARRAY(unknown.data(), nvs("p_03").data(), PRESET_RECORD_SIZE);
}

void testPresetManagerWriteOverQuarantinedRecord() {
  seedInstalledPresets();
  quarantineRecord(3, "B");
  PresetManager manager;
  manager.begin();

  const std::array<uint8_t, PRESET_RECORD_SIZE> fixed = recordOf(presetWith(3, "B2"));
  TEST_ASSERT_EQUAL(PresetChangeResult::Ok, manager.write(fixed.data(), PRESET_RECORD_SIZE));
  TEST_ASSERT_EQUAL_STRING("B2", manager.entryAt(2).name);
  std::array<uint8_t, PRESET_RECORD_SIZE> readBack = {};
  TEST_ASSERT_EQUAL(PresetChangeResult::Ok, manager.read(3, readBack.data()));
  TEST_ASSERT_EQUAL_UINT8_ARRAY(fixed.data(), readBack.data(), PRESET_RECORD_SIZE);
}

void testPresetManagerCorruptRecordGetsPlaceholderName() {
  seedInstalledPresets();
  nvs("p_02")[148] ^= 0x01;  // CRC 损坏：头部不可信

  PresetManager manager;
  manager.begin();
  TEST_ASSERT_EQUAL_UINT8(3, manager.count());
  TEST_ASSERT_EQUAL_UINT8(2, manager.entryAt(1).id);
  TEST_ASSERT_EQUAL_STRING("?", manager.entryAt(1).name);
  std::array<uint8_t, PRESET_RECORD_SIZE> readBack = {};
  TEST_ASSERT_EQUAL(PresetChangeResult::Ok, manager.read(2, readBack.data()));
  TEST_ASSERT_EQUAL_UINT8_ARRAY(nvs("p_02").data(), readBack.data(), PRESET_RECORD_SIZE);
}

void testPresetManagerMissingRecordStillFallsBack() {
  seedInstalledPresets();
  Preferences::store().erase("navio/p_03");  // 记录缺失：两个 manifest 槽都不可加载

  PresetManager manager;
  manager.begin();
  TEST_ASSERT_EQUAL_UINT8(kPresetCount, manager.count());
  TEST_ASSERT_EQUAL_UINT8(1, manager.activeId());
}

// 进入手势：toggle 立即发中键，30ms 后松开，150ms 后左键确认中心，再 30ms 松开进入旋转模式。
constexpr uint32_t ENTER_MS = 2 * ASSISTIVE_ROTATE_CLICK_MS + ASSISTIVE_ROTATE_ENTER_WAIT_MS;

void enterActive(AssistiveRotate& gesture, MockTransport& transport, uint32_t start = 0) {
  gesture.toggle(transport, start);
  gesture.tick(start + ASSISTIVE_ROTATE_CLICK_MS);
  gesture.tick(start + ASSISTIVE_ROTATE_CLICK_MS + ASSISTIVE_ROTATE_ENTER_WAIT_MS);
  gesture.tick(start + ENTER_MS);
  TEST_ASSERT_TRUE(gesture.active());
}

void testAssistiveRotateSequenceAndReset() {
  MockTransport transport;
  AssistiveRotate gesture;
  gesture.toggle(transport, 0);
  gesture.rotate(transport, 1, 5);  // 进入过程中的转动先缓冲，不能覆盖在途的中键
  TEST_ASSERT_EQUAL_UINT32(1, transport.mouseReports.size());
  TEST_ASSERT_EQUAL_UINT8(4, transport.mouseReports[0].buttons);

  gesture.tick(ASSISTIVE_ROTATE_CLICK_MS - 1);
  TEST_ASSERT_EQUAL_UINT32(1, transport.mouseReports.size());
  gesture.tick(ASSISTIVE_ROTATE_CLICK_MS);
  gesture.tick(ASSISTIVE_ROTATE_CLICK_MS + ASSISTIVE_ROTATE_ENTER_WAIT_MS);
  gesture.tick(ENTER_MS);
  TEST_ASSERT_TRUE(gesture.active());
  TEST_ASSERT_EQUAL_UINT32(5, transport.mouseReports.size());
  TEST_ASSERT_EQUAL_UINT8(0, transport.mouseReports[1].buttons);
  TEST_ASSERT_EQUAL_UINT8(1, transport.mouseReports[2].buttons);
  TEST_ASSERT_EQUAL_UINT8(0, transport.mouseReports[3].buttons);
  TEST_ASSERT_EQUAL_INT8(ASSISTIVE_ROTATE_STEP, transport.mouseReports[4].dx);

  gesture.rotate(transport, 1, ENTER_MS + 10);
  gesture.rotate(transport, -1, ENTER_MS + 11);
  TEST_ASSERT_EQUAL_INT8(ASSISTIVE_ROTATE_STEP, transport.mouseReports[5].dx);
  TEST_ASSERT_EQUAL_INT8(-ASSISTIVE_ROTATE_STEP, transport.mouseReports[6].dx);

  gesture.toggle(transport, 500);
  TEST_ASSERT_FALSE(gesture.active());
  gesture.tick(500 + ASSISTIVE_ROTATE_CLICK_MS - 1);
  TEST_ASSERT_EQUAL_UINT32(8, transport.mouseReports.size());  // 退出右键保持满 30ms
  gesture.tick(500 + ASSISTIVE_ROTATE_CLICK_MS);
  TEST_ASSERT_EQUAL_UINT8(2, transport.mouseReports[7].buttons);
  TEST_ASSERT_EQUAL_UINT8(0, transport.mouseReports[8].buttons);

  const size_t count = transport.mouseReports.size();
  gesture.reset(600);  // 空闲时复位不发任何报告
  gesture.tick(2000);
  TEST_ASSERT_EQUAL_UINT32(count, transport.mouseReports.size());
  TEST_ASSERT_FALSE(gesture.active());
}

void testAssistiveRotateResetFromActiveSendsExitClick() {
  MockTransport transport;
  AssistiveRotate gesture;
  enterActive(gesture, transport);
  const size_t before = transport.mouseReports.size();

  gesture.reset(300);  // 主机已在旋转模式：必须收到完整的退出右键
  TEST_ASSERT_FALSE(gesture.active());
  TEST_ASSERT_EQUAL_UINT8(2, transport.mouseReports[before].buttons);
  gesture.tick(300 + ASSISTIVE_ROTATE_CLICK_MS - 1);
  TEST_ASSERT_EQUAL_UINT32(before + 1, transport.mouseReports.size());
  gesture.tick(300 + ASSISTIVE_ROTATE_CLICK_MS);
  TEST_ASSERT_EQUAL_UINT8(0, transport.mouseReports[before + 1].buttons);

  const size_t count = transport.mouseReports.size();
  gesture.tick(1000);
  TEST_ASSERT_EQUAL_UINT32(count, transport.mouseReports.size());
}

void testAssistiveRotateResetDuringEntryDropsPress() {
  MockTransport transport;
  AssistiveRotate gesture;
  gesture.toggle(transport, 0);
  gesture.tick(ASSISTIVE_ROTATE_CLICK_MS);  // 中键已松开，主机停在辅助触控菜单
  const size_t before = transport.mouseReports.size();

  gesture.reset(100);  // 主机还没进入旋转模式：只撤掉在途按下，不发退出右键
  TEST_ASSERT_FALSE(gesture.active());
  TEST_ASSERT_EQUAL_UINT32(before + 1, transport.mouseReports.size());
  TEST_ASSERT_EQUAL_UINT8(0, transport.mouseReports[before].buttons);
  gesture.tick(1000);
  TEST_ASSERT_EQUAL_UINT32(before + 1, transport.mouseReports.size());

  gesture.toggle(transport, 2000);  // 中键按下还在途时复位
  const size_t inFlight = transport.mouseReports.size();
  TEST_ASSERT_EQUAL_UINT8(4, transport.mouseReports[inFlight - 1].buttons);
  gesture.reset(2010);
  TEST_ASSERT_EQUAL_UINT32(inFlight + 1, transport.mouseReports.size());
  TEST_ASSERT_EQUAL_UINT8(0, transport.mouseReports[inFlight].buttons);
  gesture.tick(3000);
  TEST_ASSERT_EQUAL_UINT32(inFlight + 1, transport.mouseReports.size());
}

void testAssistiveRotateBuffersRotationDuringEntry() {
  MockTransport transport;
  AssistiveRotate gesture;
  gesture.toggle(transport, 0);
  gesture.rotate(transport, 1, 5);
  gesture.rotate(transport, 1, 6);
  gesture.rotate(transport, -1, 7);
  TEST_ASSERT_EQUAL_UINT32(1, transport.mouseReports.size());
  gesture.tick(ASSISTIVE_ROTATE_CLICK_MS);
  gesture.tick(ASSISTIVE_ROTATE_CLICK_MS + ASSISTIVE_ROTATE_ENTER_WAIT_MS);
  gesture.tick(ENTER_MS);
  TEST_ASSERT_TRUE(gesture.active());
  TEST_ASSERT_EQUAL_INT8(ASSISTIVE_ROTATE_STEP, transport.mouseReports.back().dx);

  // 单次报告的 X 上限是 ±127：进入缓冲与在途位移都饱和，不回绕
  gesture.reset(900);
  gesture.tick(900 + ASSISTIVE_ROTATE_CLICK_MS);
  gesture.toggle(transport, 1000);
  for (uint32_t i = 0; i < 20; ++i) gesture.rotate(transport, 1, 1001 + i);
  gesture.tick(1000 + ASSISTIVE_ROTATE_CLICK_MS);
  gesture.tick(1000 + ASSISTIVE_ROTATE_CLICK_MS + ASSISTIVE_ROTATE_ENTER_WAIT_MS);
  gesture.tick(1000 + ENTER_MS);
  TEST_ASSERT_TRUE(gesture.active());
  TEST_ASSERT_EQUAL_INT8(127, transport.mouseReports.back().dx);

  const size_t before = transport.mouseReports.size();
  transport.deliver = false;  // 旋转中报告送不出去：位移累加，不重复发送
  for (uint32_t i = 0; i < 20; ++i) gesture.rotate(transport, 1, 2000 + i);
  TEST_ASSERT_EQUAL_UINT32(before, transport.mouseReports.size());
  transport.deliver = true;
  gesture.tick(2100);
  TEST_ASSERT_EQUAL_UINT32(before + 1, transport.mouseReports.size());
  TEST_ASSERT_EQUAL_INT8(127, transport.mouseReports.back().dx);
}

void testAssistiveRotateToggleDuringEntryExitsAfterEnter() {
  MockTransport transport;
  AssistiveRotate gesture;
  gesture.toggle(transport, 0);
  gesture.toggle(transport, 100);  // 进入过程中再次按下：不发报告，记下退出意图
  TEST_ASSERT_EQUAL_UINT32(1, transport.mouseReports.size());
  gesture.tick(ASSISTIVE_ROTATE_CLICK_MS);
  gesture.tick(ASSISTIVE_ROTATE_CLICK_MS + ASSISTIVE_ROTATE_ENTER_WAIT_MS);
  gesture.tick(ENTER_MS);
  TEST_ASSERT_FALSE(gesture.active());
  TEST_ASSERT_EQUAL_UINT8(0, transport.mouseReports[3].buttons);
  TEST_ASSERT_EQUAL_UINT8(2, transport.mouseReports[4].buttons);  // 进入完成后立即退出
  gesture.tick(ENTER_MS + ASSISTIVE_ROTATE_CLICK_MS);
  TEST_ASSERT_EQUAL_UINT8(0, transport.mouseReports[5].buttons);

  const size_t count = transport.mouseReports.size();
  gesture.tick(1000);
  TEST_ASSERT_EQUAL_UINT32(count, transport.mouseReports.size());
}

void testAssistiveRotateRetriesReportsUntilDelivered() {
  MockTransport transport;
  AssistiveRotate gesture;
  enterActive(gesture, transport);
  gesture.reset(300);  // 退出右键按下已送达
  transport.deliver = false;
  gesture.tick(300 + ASSISTIVE_ROTATE_CLICK_MS);  // 松开被传输层拒收
  const size_t before = transport.mouseReports.size();
  TEST_ASSERT_EQUAL_UINT8(2, transport.mouseReports[before - 1].buttons);
  transport.deliver = true;
  gesture.tick(300 + ASSISTIVE_ROTATE_CLICK_MS + 1);  // 下一拍重试：主机不能停在右键按住
  TEST_ASSERT_EQUAL_UINT32(before + 1, transport.mouseReports.size());
  TEST_ASSERT_EQUAL_UINT8(0, transport.mouseReports[before].buttons);
  gesture.tick(1000);
  TEST_ASSERT_EQUAL_UINT32(before + 1, transport.mouseReports.size());
}

void testAssistiveRotateAbortsWhenReportsCannotBeDelivered() {
  MockTransport transport;
  AssistiveRotate gesture;
  transport.deliver = false;
  gesture.toggle(transport, 0);
  gesture.tick(ASSISTIVE_ROTATE_DELIVERY_TIMEOUT_MS - 1);
  TEST_ASSERT_EQUAL_UINT32(0, transport.mouseReports.size());
  gesture.tick(ASSISTIVE_ROTATE_DELIVERY_TIMEOUT_MS);  // 超过重试上限：整体中止
  transport.deliver = true;
  gesture.tick(ASSISTIVE_ROTATE_DELIVERY_TIMEOUT_MS + 1000);
  TEST_ASSERT_EQUAL_UINT32(0, transport.mouseReports.size());  // 没有迟到的报告
  TEST_ASSERT_FALSE(gesture.active());

  gesture.toggle(transport, 5000);  // 中止后可以重新进入
  TEST_ASSERT_EQUAL_UINT32(1, transport.mouseReports.size());
  TEST_ASSERT_EQUAL_UINT8(4, transport.mouseReports[0].buttons);
}

void testAssistiveRotateDeliveryGatesStageAdvance() {
  MockTransport transport;
  AssistiveRotate gesture;
  transport.deliver = false;
  gesture.toggle(transport, 0);  // 中键按下送不出去
  transport.deliver = true;
  gesture.tick(ASSISTIVE_ROTATE_DELIVERY_TIMEOUT_MS);  // 重试送达后才推进，并立即松开
  TEST_ASSERT_EQUAL_UINT32(2, transport.mouseReports.size());
  TEST_ASSERT_EQUAL_UINT8(4, transport.mouseReports[0].buttons);
  TEST_ASSERT_EQUAL_UINT8(0, transport.mouseReports[1].buttons);
  gesture.tick(ASSISTIVE_ROTATE_DELIVERY_TIMEOUT_MS + ASSISTIVE_ROTATE_CLICK_MS);
  TEST_ASSERT_EQUAL_UINT8(0, transport.mouseReports[1].buttons);
}

void testAssistiveRotateDiscardsStaleTransport() {
  MockTransport first, second;
  AssistiveRotate gesture;
  enterActive(gesture, first);
  gesture.toggle(second, ENTER_MS + 1);  // 传输已更换：旧手势作废，在新传输上重新进入
  TEST_ASSERT_FALSE(gesture.active());
  TEST_ASSERT_EQUAL_UINT32(4, first.mouseReports.size());
  TEST_ASSERT_EQUAL_UINT32(1, second.mouseReports.size());
  TEST_ASSERT_EQUAL_UINT8(4, second.mouseReports[0].buttons);
}

void testPresetWaitsForTickBeforeShowing() {
  fakeMillis = 100;
  LedController leds;
  leds.begin();
  leds.showPreset(kAccent, 7);
  TEST_ASSERT_TRUE(fakeNeoPixelFrames.empty());

  leds.tick();
  TEST_ASSERT_EQUAL_UINT32(1, fakeNeoPixelFrames.size());
  TEST_ASSERT_EQUAL_UINT32(LED_COUNT, lastFrame().size());
  TEST_ASSERT_NOT_EQUAL(0, lastFrame()[0]);
}

void testChannelFeedbackOwnsFramesAndRestoresPreset() {
  fakeMillis = 100;
  LedController leds;
  leds.begin();
  leds.showPreset(kAccent, 3);
  leds.showChannelFeedback(1);
  leds.tick();
  assertKeysOff(1);

  tickAt(leds, 220);
  assertKeysOff();
  tickAt(leds, 340);
  assertKeysOff(1);
  tickAt(leds, 460);
  assertKeysOff();
  tickAt(leds, 580);
  assertKeysOff(1);
  tickAt(leds, 700);
  assertKeysOff();
  tickAt(leds, 820);
  assertAllKeysOn();
  TEST_ASSERT_EQUAL_UINT32(7, fakeNeoPixelFrames.size());
}

void testIdlePreservesStatusAndShutdownFlushesImmediately() {
  fakeMillis = 100;
  LedController leds;
  leds.begin();
  leds.showPreset(kAccent, 3);
  leds.setModeColor(10, 20, 30);
  leds.tick();
  const uint32_t presetColor = lastFrame()[0];
  const uint32_t modeColor = lastFrame()[1];

  leds.setBatteryLow(true);
  tickAt(leds, 1120);
  const uint32_t batteryColor = lastFrame()[2];
  TEST_ASSERT_NOT_EQUAL(0, batteryColor);

  leds.setIdle(true);
  const size_t idleFrameCount = fakeNeoPixelFrames.size();
  tickAt(leds, 1140);
  TEST_ASSERT_EQUAL_UINT32(idleFrameCount + 1, fakeNeoPixelFrames.size());
  assertKeysOff();
  TEST_ASSERT_EQUAL_HEX32(presetColor, lastFrame()[0]);
  TEST_ASSERT_EQUAL_HEX32(modeColor, lastFrame()[1]);
  TEST_ASSERT_EQUAL_HEX32(batteryColor, lastFrame()[2]);

  leds.setIdle(false);
  tickAt(leds, 1160);
  assertAllKeysOn();

  const size_t beforeShutdown = fakeNeoPixelFrames.size();
  leds.shutdown();
  TEST_ASSERT_EQUAL_UINT32(beforeShutdown + 1, fakeNeoPixelFrames.size());
  for (uint32_t color : lastFrame()) TEST_ASSERT_EQUAL_HEX32(0, color);
}

}  // namespace

void setUp() {
  fakeMillis = 0;
  fakeNeoPixelPixels.clear();
  fakeNeoPixelFrames.clear();
  Preferences::store().clear();
}

void tearDown() {}

int main() {
  UNITY_BEGIN();
  RUN_TEST(testPresetRecordRoundTrip);
  RUN_TEST(testPresetRecordRejectsMalformedRecords);
  RUN_TEST(testTouchGestureRecordRoundTrip);
  RUN_TEST(testPresetRecordHeaderForUnreadableRecords);
  RUN_TEST(testPresetManagerQuarantinesUnreadableRecord);
  RUN_TEST(testPresetManagerKeepsQuarantinedRecordAcrossCommits);
  RUN_TEST(testPresetManagerWriteOverQuarantinedRecord);
  RUN_TEST(testPresetManagerCorruptRecordGetsPlaceholderName);
  RUN_TEST(testPresetManagerMissingRecordStillFallsBack);
  RUN_TEST(testAssistiveRotateSequenceAndReset);
  RUN_TEST(testAssistiveRotateResetFromActiveSendsExitClick);
  RUN_TEST(testAssistiveRotateResetDuringEntryDropsPress);
  RUN_TEST(testAssistiveRotateBuffersRotationDuringEntry);
  RUN_TEST(testAssistiveRotateToggleDuringEntryExitsAfterEnter);
  RUN_TEST(testAssistiveRotateRetriesReportsUntilDelivered);
  RUN_TEST(testAssistiveRotateAbortsWhenReportsCannotBeDelivered);
  RUN_TEST(testAssistiveRotateDeliveryGatesStageAdvance);
  RUN_TEST(testAssistiveRotateDiscardsStaleTransport);
  RUN_TEST(testPresetWaitsForTickBeforeShowing);
  RUN_TEST(testChannelFeedbackOwnsFramesAndRestoresPreset);
  RUN_TEST(testIdlePreservesStatusAndShutdownFlushesImmediately);
  return UNITY_END();
}
