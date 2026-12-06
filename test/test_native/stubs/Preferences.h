#pragma once
// 宿主测试用的 NVS 替身：进程内键值表，只覆盖 PresetManager 用到的调用。
// 键格式 "<namespace>/<key>"；只读会话里的写入返回 0，与真实 Preferences 的失败语义一致。
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

class Preferences {
 public:
  using Store = std::map<std::string, std::vector<uint8_t>>;

  bool begin(const char* name, bool readOnly) {
    namespace_ = name;
    readOnly_ = readOnly;
    return true;
  }
  void end() { namespace_.clear(); }

  size_t getBytesLength(const char* key) const {
    const Store& store = Preferences::store();
    auto it = store.find(full_(key));
    return it == store.end() ? 0 : it->second.size();
  }
  size_t getBytes(const char* key, void* buf, size_t len) const {
    const Store& store = Preferences::store();
    auto it = store.find(full_(key));
    if (it == store.end()) return 0;
    const size_t copied = it->second.size() < len ? it->second.size() : len;
    memcpy(buf, it->second.data(), copied);
    return copied;
  }
  size_t putBytes(const char* key, const void* value, size_t len) {
    if (readOnly_) return 0;
    const uint8_t* bytes = static_cast<const uint8_t*>(value);
    store()[full_(key)] = std::vector<uint8_t>(bytes, bytes + len);
    return len;
  }
  bool remove(const char* key) {
    if (readOnly_) return false;
    return store().erase(full_(key)) > 0;
  }
  uint8_t getUChar(const char* key, uint8_t defaultValue) const {
    const Store& store = Preferences::store();
    auto it = store.find(full_(key));
    return it == store.end() || it->second.empty() ? defaultValue : it->second[0];
  }

  // 测试直接读写这张表来模拟"记录损坏 / 缺失 / 来自更新版本的固件"
  static Store& store() {
    static Store instance;
    return instance;
  }

 private:
  std::string full_(const char* key) const { return namespace_ + "/" + key; }

  std::string namespace_;
  bool readOnly_ = true;
};
