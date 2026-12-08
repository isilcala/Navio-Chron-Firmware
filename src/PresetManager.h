#pragma once
// 出厂/动态预设运行时安装与双 manifest 持久化
#include "mapping/PresetRecord.h"

class Preferences;

namespace navio {

constexpr size_t PRESET_MAX_INSTALLED = 6;

enum class PresetChangeResult : uint8_t {
  Ok,
  NotFound,
  Full,
  Invalid,
  UnsupportedVersion,
  NvsFailure,
  BadState,
};

class PresetManager {
 public:
  void begin();
  const Preset& active() const;
  uint8_t activeId() const { return activeId_; }
  uint8_t index() const;
  uint8_t count() const { return count_; }
  const InstalledPreset& entryAt(uint8_t index) const { return installed_[index]; }
  void cycle();

  PresetChangeResult write(const uint8_t* record, size_t len);
  PresetChangeResult read(uint8_t id, uint8_t* out) const;
  PresetChangeResult remove(uint8_t id);
  PresetChangeResult move(uint8_t id, uint8_t beforeId);

  struct Manifest {
    uint8_t count = 0;
    uint8_t activeId = 0;
    uint8_t ids[PRESET_MAX_INSTALLED] = {};
    uint32_t generation = 0;
    uint8_t slot = 0;
  };

  InstalledPreset installed_[PRESET_MAX_INSTALLED];
  // 无法解码的记录（来自更新版本的固件，或已损坏）按原字节隔离保留（D45/D47）：
  // 不重新编码、不参与动作派发，READ_PRESET 原样返回，直到被同 ID 写入或删除。
  // 字节留在隔离时的槽位 opaque_[home]，opaqueHome_[i] 记当前第 i 套预设的字节在哪；
  // 换序只搬索引，commit_ 不必在栈上复制整块记录。opaqueHome_ 仅在 opaqueMask_ 为真时有效。
  uint8_t opaque_[PRESET_MAX_INSTALLED][PRESET_RECORD_SIZE] = {};
  uint8_t opaqueHome_[PRESET_MAX_INSTALLED] = {};
  bool opaqueMask_[PRESET_MAX_INSTALLED] = {};
  uint8_t count_ = 0;
  uint8_t activeId_ = 0;
  uint32_t generation_ = 0;
  uint8_t manifestSlot_ = 0;

  int indexOf_(uint8_t id) const;
  bool loadFactory_(uint8_t activeId);
  bool readManifest_(Preferences& prefs, uint8_t slot, Manifest& out) const;
  bool loadInstalled_(Preferences& prefs, const Manifest& manifest);
  void quarantine_(uint8_t index, uint8_t id, const uint8_t* data);
  PresetChangeResult commit_(const InstalledPreset* next, uint8_t count, uint8_t activeId,
                             const InstalledPreset* newRecord = nullptr,
                             bool collectGarbage = false);
};

}  // namespace navio
