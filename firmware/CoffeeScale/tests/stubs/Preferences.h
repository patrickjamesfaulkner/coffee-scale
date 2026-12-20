// Desktop stand-in for the ESP32 Preferences (NVS) library: values kept in memory,
// per namespace and key, for the life of the process.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <map>
#include <string>
#include <vector>

class Preferences {
 public:
  bool begin(const char* ns, bool) { ns_ = ns; return true; }
  void end() {}
  uint16_t getUShort(const char* key, uint16_t d) {
    auto it = store().find(ns_ + "/" + key);
    return it == store().end() || it->second.size() != 2 ? d : (uint16_t)(it->second[0] | it->second[1] << 8);
  }
  size_t putUShort(const char* key, uint16_t v) {
    store()[ns_ + "/" + key] = { (uint8_t)(v & 0xFF), (uint8_t)(v >> 8) };
    return 2;
  }
  size_t getBytesLength(const char* key) {
    auto it = store().find(ns_ + "/" + key);
    return it == store().end() ? 0 : it->second.size();
  }
  size_t getBytes(const char* key, void* p, size_t n) {
    auto it = store().find(ns_ + "/" + key);
    if (it == store().end()) return 0;
    const size_t len = it->second.size() < n ? it->second.size() : n;
    memcpy(p, it->second.data(), len);
    return len;
  }
  size_t putBytes(const char* key, const void* p, size_t n) {
    store()[ns_ + "/" + key] = std::vector<uint8_t>((const uint8_t*)p, (const uint8_t*)p + n);
    return n;
  }

 private:
  std::string ns_;
  static std::map<std::string, std::vector<uint8_t>>& store() {
    static std::map<std::string, std::vector<uint8_t>> s;
    return s;
  }
};
