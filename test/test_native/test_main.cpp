#include <Arduino.h>
#include <unity.h>

#include <array>
#include <string>
#include <vector>

#include <Preferences.h>

#include "ByteOrder.h"
#include "PresetManager.h"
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

// 写入四套动态预设（ID 2..5），顺序 [Test, A, B, C, D]，活动预设保持 Test
void seedFourInstalledPresets() {
  Preferences::store().clear();
  PresetManager manager;
  manager.begin();
  TEST_ASSERT_EQUAL_UINT8(kPresetCount, manager.count());
  const char* names[] = {"A", "B", "C", "D"};
  for (uint8_t id = 2; id <= 5; ++id) {
    TEST_ASSERT_EQUAL(PresetChangeResult::Ok,
                      manager.write(recordOf(presetWith(id, names[id - 2])).data(), PRESET_RECORD_SIZE));
  }
  TEST_ASSERT_EQUAL_UINT8(1, manager.activeId());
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

void testPresetManagerQuarantinesRecordWithWrongLength() {
  seedInstalledPresets();
  const std::array<uint8_t, PRESET_RECORD_SIZE> original = recordOf(presetWith(3, "B"));
  std::vector<uint8_t> longer(original.begin(), original.end());
  longer.resize(160, 0xEE);  // 模拟更新版本固件写入更长的记录
  nvs("p_03") = longer;

  PresetManager manager;
  manager.begin();
  TEST_ASSERT_EQUAL_UINT8(3, manager.count());  // 长度不符同样隔离，不回退出厂
  TEST_ASSERT_EQUAL_UINT8(2, manager.entryAt(1).id);
  TEST_ASSERT_EQUAL_STRING("A", manager.entryAt(1).name);
  TEST_ASSERT_EQUAL_UINT8(3, manager.entryAt(2).id);
  TEST_ASSERT_EQUAL_UINT8(1, manager.activeId());
  std::array<uint8_t, PRESET_RECORD_SIZE> readBack = {};
  TEST_ASSERT_EQUAL(PresetChangeResult::Ok, manager.read(3, readBack.data()));
  TEST_ASSERT_EQUAL_UINT8_ARRAY(original.data(), readBack.data(), PRESET_RECORD_SIZE);  // 回读只含前 150 字节

  manager.cycle();
  TEST_ASSERT_EQUAL_UINT32(160, nvs("p_03").size());  // 提交不改写原始记录
  TEST_ASSERT_EQUAL_UINT8_ARRAY(longer.data(), nvs("p_03").data(), 160);
}

void testPresetManagerQuarantinesTruncatedRecord() {
  seedInstalledPresets();
  const std::vector<uint8_t> shorter(nvs("p_02").begin(), nvs("p_02").begin() + 100);
  nvs("p_02") = shorter;

  PresetManager manager;
  manager.begin();
  TEST_ASSERT_EQUAL_UINT8(3, manager.count());
  TEST_ASSERT_EQUAL_UINT8(2, manager.entryAt(1).id);
  TEST_ASSERT_EQUAL_STRING("?", manager.entryAt(1).name);
  std::array<uint8_t, PRESET_RECORD_SIZE> readBack = {};
  TEST_ASSERT_EQUAL(PresetChangeResult::Ok, manager.read(2, readBack.data()));
  TEST_ASSERT_EQUAL_UINT8_ARRAY(shorter.data(), readBack.data(), 100);
  for (size_t i = 100; i < PRESET_RECORD_SIZE; ++i) TEST_ASSERT_EQUAL_UINT8(0, readBack[i]);  // 不足部分补零

  manager.cycle();
  TEST_ASSERT_EQUAL_UINT32(100, nvs("p_02").size());
}

void testPresetManagerCycleSkipsQuarantinedRecords() {
  seedInstalledPresets();  // [Test, A, B]，活动 B
  const std::array<uint8_t, PRESET_RECORD_SIZE> unknown = quarantineRecord(3, "B");
  PresetManager manager;
  manager.begin();
  TEST_ASSERT_EQUAL_UINT8(1, manager.activeId());  // 活动预设不可读：内存态回退到 ID 1

  manager.cycle();
  TEST_ASSERT_EQUAL_UINT8(2, manager.activeId());
  manager.cycle();  // 跳过 ID 3 回到 ID 1
  TEST_ASSERT_EQUAL_UINT8(1, manager.activeId());
  TEST_ASSERT_EQUAL_UINT8(3, manager.count());
  TEST_ASSERT_EQUAL_UINT8_ARRAY(unknown.data(), nvs("p_03").data(), PRESET_RECORD_SIZE);
}

void testPresetManagerCycleKeepsActiveWhenNoOtherRecordIsReadable() {
  seedInstalledPresets();
  quarantineRecord(2, "A");
  quarantineRecord(3, "B");
  PresetManager manager;
  manager.begin();
  TEST_ASSERT_EQUAL_UINT8(1, manager.activeId());
  const std::vector<uint8_t> slot0 = nvs("manifest_0");
  const std::vector<uint8_t> slot1 = nvs("manifest_1");

  manager.cycle();  // 没有其他可读预设：保持当前，不提交
  TEST_ASSERT_EQUAL_UINT8(1, manager.activeId());
  TEST_ASSERT_EQUAL_UINT8_ARRAY(slot0.data(), nvs("manifest_0").data(), slot0.size());
  TEST_ASSERT_EQUAL_UINT8_ARRAY(slot1.data(), nvs("manifest_1").data(), slot1.size());
}

void testPresetManagerKeepsSeveralQuarantinedRecordsAcrossReorder() {
  seedFourInstalledPresets();
  const std::array<uint8_t, PRESET_RECORD_SIZE> unknownB = quarantineRecord(3, "B");
  const std::array<uint8_t, PRESET_RECORD_SIZE> unknownD = quarantineRecord(5, "D");
  PresetManager manager;
  manager.begin();
  TEST_ASSERT_EQUAL_UINT8(5, manager.count());

  // 初始 [Test, A, B, C, D]，隔离 B(3) 与 D(5)；反复换序让两套隔离记录互换相对位置
  TEST_ASSERT_EQUAL(PresetChangeResult::Ok, manager.move(5, 1));  // [D, Test, A, B, C]
  TEST_ASSERT_EQUAL_UINT8(5, manager.entryAt(0).id);
  TEST_ASSERT_EQUAL(PresetChangeResult::Ok, manager.move(3, 0));  // [D, Test, A, C, B]
  TEST_ASSERT_EQUAL_UINT8(3, manager.entryAt(4).id);
  TEST_ASSERT_EQUAL(PresetChangeResult::Ok, manager.move(4, 1));  // [D, C, Test, A, B]
  TEST_ASSERT_EQUAL_UINT8(4, manager.entryAt(1).id);
  TEST_ASSERT_EQUAL(PresetChangeResult::Ok, manager.move(1, 0));  // [D, C, A, B, Test]
  TEST_ASSERT_EQUAL_UINT8(1, manager.entryAt(4).id);
  TEST_ASSERT_EQUAL_UINT8(3, manager.entryAt(3).id);
  TEST_ASSERT_EQUAL(PresetChangeResult::Ok, manager.move(3, 5));  // [B, D, C, A, Test]
  TEST_ASSERT_EQUAL_UINT8(3, manager.entryAt(0).id);
  TEST_ASSERT_EQUAL_UINT8(5, manager.entryAt(1).id);
  TEST_ASSERT_EQUAL(PresetChangeResult::Ok, manager.move(2, 3));  // [A, B, D, C, Test]
  TEST_ASSERT_EQUAL_UINT8(2, manager.entryAt(0).id);
  TEST_ASSERT_EQUAL_UINT8(3, manager.entryAt(1).id);
  TEST_ASSERT_EQUAL_UINT8(5, manager.entryAt(2).id);
  TEST_ASSERT_EQUAL_UINT8(4, manager.entryAt(3).id);
  TEST_ASSERT_EQUAL_UINT8(1, manager.entryAt(4).id);

  std::array<uint8_t, PRESET_RECORD_SIZE> readBack = {};
  TEST_ASSERT_EQUAL(PresetChangeResult::Ok, manager.read(3, readBack.data()));
  TEST_ASSERT_EQUAL_UINT8_ARRAY(unknownB.data(), readBack.data(), PRESET_RECORD_SIZE);
  TEST_ASSERT_EQUAL(PresetChangeResult::Ok, manager.read(5, readBack.data()));
  TEST_ASSERT_EQUAL_UINT8_ARRAY(unknownD.data(), readBack.data(), PRESET_RECORD_SIZE);
  TEST_ASSERT_EQUAL(PresetChangeResult::Ok, manager.read(2, readBack.data()));
  TEST_ASSERT_EQUAL_UINT8_ARRAY(recordOf(presetWith(2, "A")).data(), readBack.data(), PRESET_RECORD_SIZE);

  TEST_ASSERT_EQUAL(PresetChangeResult::Ok, manager.remove(3));  // 删除其中一套不影响另一套
  TEST_ASSERT_EQUAL(PresetChangeResult::Ok, manager.read(5, readBack.data()));
  TEST_ASSERT_EQUAL_UINT8_ARRAY(unknownD.data(), readBack.data(), PRESET_RECORD_SIZE);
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
  RUN_TEST(testPresetRecordHeaderForUnreadableRecords);
  RUN_TEST(testPresetManagerQuarantinesUnreadableRecord);
  RUN_TEST(testPresetManagerKeepsQuarantinedRecordAcrossCommits);
  RUN_TEST(testPresetManagerWriteOverQuarantinedRecord);
  RUN_TEST(testPresetManagerCorruptRecordGetsPlaceholderName);
  RUN_TEST(testPresetManagerMissingRecordStillFallsBack);
  RUN_TEST(testPresetManagerQuarantinesRecordWithWrongLength);
  RUN_TEST(testPresetManagerQuarantinesTruncatedRecord);
  RUN_TEST(testPresetManagerCycleSkipsQuarantinedRecords);
  RUN_TEST(testPresetManagerCycleKeepsActiveWhenNoOtherRecordIsReadable);
  RUN_TEST(testPresetManagerKeepsSeveralQuarantinedRecordsAcrossReorder);
  RUN_TEST(testPresetWaitsForTickBeforeShowing);
  RUN_TEST(testChannelFeedbackOwnsFramesAndRestoresPreset);
  RUN_TEST(testIdlePreservesStatusAndShutdownFlushesImmediately);
  return UNITY_END();
}
