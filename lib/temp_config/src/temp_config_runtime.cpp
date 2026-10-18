#include "temp_config_runtime.hpp"
#if defined(ARDUINO)
#include <Preferences.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <esp_random.h>
#include <nvs.h>
#include <algorithm>

namespace aquarium::temp_cfg {
namespace {
constexpr const char* kNamespace = "temp_cfg";
constexpr const char* kSlots[] = {"slot_0", "slot_1"};
class NvsStorage final : public Storage {
 public:
  ReadStatus read(unsigned slot, Record& out) override {
    // Raw read status distinguishes a never-created namespace/key from I/O failure.
    nvs_handle_t handle{};
    const auto opened = nvs_open(kNamespace, NVS_READONLY, &handle);
    if (opened == ESP_ERR_NVS_NOT_FOUND) return ReadStatus::missing;
    if (opened != ESP_OK) return ReadStatus::error;
    std::size_t length{};
    const auto found = nvs_get_blob(handle, kSlots[slot], nullptr, &length);
    if (found == ESP_ERR_NVS_NOT_FOUND) { nvs_close(handle); return ReadStatus::missing; }
    if (found != ESP_OK || length != out.size()) { nvs_close(handle); return ReadStatus::error; }
    const auto read = nvs_get_blob(handle, kSlots[slot], out.data(), &length);
    nvs_close(handle);
    return read == ESP_OK && length == out.size() ? ReadStatus::present : ReadStatus::error;
  }
  bool write(unsigned slot, const Record& record) override {
    Preferences prefs;
    if (!prefs.begin(kNamespace, false)) return false;
    const auto written = prefs.putBytes(kSlots[slot], record.data(), record.size());
    prefs.end();
    return written == record.size();
  }
};
NvsStorage storage;
std::optional<Controller> controller;
WiFiUDP udp;
bool enabled{}, attempted{}, ready{};
}
void begin(const Config& defaults, Apply apply, void* context,
           const std::uint8_t* key_bytes, std::size_t length) {
  enabled = configured_key(key_bytes,length) && valid_config(defaults);
  attempted = ready = false;
  Key key{};
  if (enabled) std::copy_n(key_bytes,key.size(),key.begin());
  controller.emplace(storage,defaults,key,apply,context);
  controller->load();
  Serial.println(enabled ? "TEMP_CFG_KEY_SET" : "TEMP_CFG_KEY_UNSET");
}
void tick(std::uint64_t /*now_ms*/) {
  if (!enabled || WiFi.status() != WL_CONNECTED) return;
  if (!attempted) {
    attempted = true;
    std::uint64_t challenge{};
    for (unsigned i = 0; i < 3 && challenge == 0; ++i)
      esp_fill_random(&challenge,sizeof(challenge));
    if (challenge != 0) {
      controller->set_challenge(challenge);
      ready = udp.begin(35116) == 1;
    }
    Serial.println(ready ? "TEMP_CFG_READY" : "TEMP_CFG_UNAVAILABLE");
  }
  if (!ready) return;
  for (unsigned handled = 0; handled < 4; ++handled) {
    const int size = udp.parsePacket();
    if (size <= 0) break;
    const auto ip = udp.remoteIP(); const auto port = udp.remotePort();
    Packet packet{};
    const bool complete = size == static_cast<int>(packet.size()) &&
        udp.read(packet.data(),packet.size()) == static_cast<int>(packet.size());
    // Drain even oversized or short-read datagrams so subsequent packets progress.
    std::uint8_t discard[64];
    while (udp.available() > 0) {
      if (udp.read(discard,sizeof(discard)) <= 0) break;
    }
    if (!complete) continue;
    const auto response = controller->handle(packet);
    if (response && udp.beginPacket(ip,port) == 1) {
      udp.write(response->data(),response->size());
      udp.endPacket();
    }
  }
}
}  // namespace aquarium::temp_cfg
#endif
