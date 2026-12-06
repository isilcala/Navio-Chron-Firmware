#pragma once

#include "mapping/Keymap.h"

namespace navio {

constexpr size_t PRESET_RECORD_SIZE = 150;
constexpr size_t PRESET_NAME_MAX = 24;

struct InstalledPreset {
  uint8_t id = 0;
  char name[PRESET_NAME_MAX] = {};
  Preset preset;
  uint8_t platform = 0;  // 记录 byte 13（D24）：固件不解释，仅随解码→编码往返保留
};

enum class PresetRecordResult : uint8_t { Ok, Invalid, UnsupportedVersion };

PresetRecordResult decodePresetRecord(const uint8_t* data, size_t len, InstalledPreset& out);
// 只校验记录头与名称（不校验动作，也不要求版本已知）：供无法完整解码的记录取显示名
bool decodePresetRecordHeader(const uint8_t* data, size_t len, uint8_t& id, char name[PRESET_NAME_MAX]);
void encodePresetRecord(const InstalledPreset& preset, uint8_t* out);
bool makeFactoryPreset(const Preset& source, uint8_t id, InstalledPreset& out);

}  // namespace navio
