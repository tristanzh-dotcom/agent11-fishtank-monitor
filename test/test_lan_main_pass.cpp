#include "extension_lan_state.hpp"
#include "grass_lan_state.hpp"
#include "transport_contract.hpp"
#include <WiFi.h>
#include <WiFiUdp.h>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string_view>
#include <vector>

namespace ext = aquarium::extension_lan;
namespace grass = aquarium::grass_lan;
std::uint64_t clock_ms = 1000;
std::uint64_t monotonic_millis() { return clock_ms; }
constexpr std::time_t kMinimumReasonableEpochSeconds = 1700000000;
struct { bool bark_enabled = true; } runtime_config;
ext::ConnectivityTracker extension_connectivity_tracker;
grass::ConnectivityTracker grass_connectivity_tracker;
grass::State grass_state;
enum class DiagnosticEvent { extension_stale, extension_recovered, grass_stale, grass_recovered, grass_rejected };
void record_diagnostic(DiagnosticEvent, std::uint64_t, std::uint32_t, std::uint32_t) {}
bool diagnostic_grass_rejection_recorded{};
void record_grass_diagnostic(DiagnosticEvent, std::uint64_t,
                             std::uint32_t = 0U, std::uint32_t = 0U) {}
void persist_diagnostic_log() {}
void record_extension_packet(const ext::State&) {}
void record_grass_packet(const grass::State&) {}
void connect_wifi(std::uint64_t) {}
void observe_time_sync() {}
namespace aquarium::temp_cfg {
void tick(std::uint64_t) {}  // This regression exercises LAN connectivity only.
}

auto grass_packet(unsigned sequence) {
  grass::State s{};
  s.sampled_at_ms = sequence * 30000U;
  s.temperature_c[0] = 25.0F;
  s.thermal_state[0] = grass::ThermalState::normal;
  return grass::encode(s, 9, sequence, {});
}

void queue_grass(unsigned sequence) {
  const auto p = grass_packet(sequence);
  WiFiUDP::queues[35115].push_back({p.begin(), p.end()});
}

auto extension_packet(unsigned sequence) {
  ext::State state{};
  state.sampled_at_ms = sequence * 10000U;
  state.temperature_c[1] = 26.0F;
  state.thermal_state[1] = ext::ThermalState::normal;
  return ext::encode(state, 7U, sequence, {});
}
struct {
  std::vector<aquarium::transport::BarkMessage> messages;
  bool fail = false;
  bool wait = true;
  bool notify(const aquarium::transport::BarkMessage& message) {
    messages.push_back(message);
    // Only the external HTTP wait is substituted. Receiver, HMAC, state
    // transitions, message creation and main-loop ordering are production code.
    if (wait && messages.size() == 1) {
      clock_ms = 91000;
      queue_grass(4);
    }
    return !fail;
  }
} bark;

#include "connectivity_notice_globals.inc"
#include "connectivity_notice_send.inc"

enum wifi_ps_type_t { WIFI_PS_NONE, WIFI_PS_MIN_MODEM };
constexpr int ESP_OK = 0;
wifi_ps_type_t driver_power_mode = WIFI_PS_MIN_MODEM;
int driver_power_result = ESP_OK;

int esp_wifi_get_ps(wifi_ps_type_t* mode) {
  if (driver_power_result == ESP_OK) *mode = driver_power_mode;
  return driver_power_result;
}

#include "lan_power_save_readback.inc"

void test_power_save_readback() {
  assert(std::strcmp(actual_wifi_power_save(), "enabled") == 0);
  driver_power_mode = WIFI_PS_NONE;
  assert(std::strcmp(actual_wifi_power_save(), "none") == 0);
  driver_power_result = -1;
  assert(std::strcmp(actual_wifi_power_save(), "unavailable") == 0);
  std::puts("PASS actual_wifi_power_save");
}

void connectivity_pass() {
  std::uint64_t now_ms = monotonic_millis();
  // Generated verbatim from main.cpp's connectivity portion by the runner.
#include "lan_main_pass.inc"
}

void test_receive_budget(std::string_view scenario, bool grass_source) {
  bark.wait = false;
  auto& queue = WiFiUDP::queues[grass_source ? 35115U : 35112U];
  const auto packet = [grass_source](unsigned sequence) {
    return grass_source ? grass_packet(sequence) : extension_packet(sequence);
  };
  const auto queue_valid = [&queue, &packet](unsigned sequence) {
    const auto bytes = packet(sequence);
    queue.push_back({bytes.begin(), bytes.end()});
  };
  const auto received_at = [grass_source]() {
    return grass_source ? grass::snapshot(clock_ms).received_at_ms
                        : ext::snapshot(clock_ms).received_at_ms;
  };
  const auto received = [grass_source]() {
    return grass_source ? grass::receiveCounters().received
                        : ext::receiveCounters().received;
  };

  const bool cold = scenario == "cold";
  if (!cold) {
    queue_valid(1U);
    connectivity_pass();
  }
  assert(bark.messages.empty());
  const auto prior_received = received();
  clock_ms = scenario == "fresh" ? 76000U : 76001U;
  if (cold || scenario == "flood") {
    const unsigned malformed_count = cold ? 4U : 21U;
    for (unsigned i = 0; i < malformed_count; ++i) queue.push_back({1, 2, 3});
  } else {
    queue.push_back({1, 2, 3});
    queue_valid(1U);  // Duplicate.
    auto wrong_signature = packet(2U);
    wrong_signature.back() ^= 1U;
    queue.push_back({wrong_signature.begin(), wrong_signature.end()});
    queue_valid(1U);
  }
  queue_valid(2U);

  if (scenario == "queued") {
    WiFiUDP::on_packet_read = [] {
      clock_ms += 5U;
      WiFiUDP::on_packet_read = nullptr;
    };
    connectivity_pass();
    assert(bark.messages.empty() && "a queued valid packet must prevent a stale Bark notice");
    assert(queue.empty() && "a valid fifth packet must be processed before the stale decision");
    assert(received() - prior_received == 5U);
    assert(received_at() == 76006U && "catch-up uses the refreshed monotonic time");
  } else if (scenario == "flood") {
    connectivity_pass();
    assert(received() - prior_received == 8U);
    assert(bark.messages.size() == 1U);
    assert(bark.messages[0].fingerprint.find("offline") != std::string::npos);
    clock_ms += 50U;
    connectivity_pass();
    assert(received() - prior_received == 16U);
    assert(bark.messages.size() == 1U);
    clock_ms += 50U;
    connectivity_pass();
    assert(queue.empty());
    assert(bark.messages.size() == 2U);
    assert(bark.messages[1].fingerprint.find("recovered") != std::string::npos);
    connectivity_pass();
    assert(bark.messages.size() == 2U);
  } else {
    const bool time_limit = scenario == "time_limit";
    assert(time_limit || cold || scenario == "fresh");
    if (time_limit) {
      WiFiUDP::on_packet_read = [] {
        clock_ms += 25U;
        WiFiUDP::on_packet_read = nullptr;
      };
    }
    connectivity_pass();
    assert(received() - prior_received == 4U && queue.size() == 1U);
    assert(bark.messages.size() == (time_limit ? 1U : 0U));
    clock_ms += 50U;
    connectivity_pass();
    assert(queue.empty());
    assert(bark.messages.size() == (time_limit ? 2U : 0U));
    if (time_limit) {
      assert(bark.messages[0].fingerprint.find("offline") != std::string::npos);
      assert(bark.messages[1].fingerprint.find("recovered") != std::string::npos);
    }
  }
  std::printf("PASS %s receive budget %.*s\n", grass_source ? "ESP3" : "ESP2",
              static_cast<int>(scenario.size()), scenario.data());
}

int main(int argc, char** argv) {
  ext::begin();
  grass::begin();
  if (argc == 3) {
    test_receive_budget(argv[1], std::string_view(argv[2]) == "esp3");
    return 0;
  }
  assert(argc == 1);
  test_power_save_readback();
  WiFi.rssi_queries = 0U;
  Serial.rssi_markers = 0U;
  ext::State s{};
  s.temperature_c[1] = 26.0F;
  s.thermal_state[1] = ext::ThermalState::normal;
  const auto p = ext::encode(s, 7, 1, {});
  WiFiUDP::queues[35112].push_back({p.begin(), p.end()});
  queue_grass(1);
  connectivity_pass();
  assert(bark.messages.empty());
  clock_ms = 76001;
  connectivity_pass();
  assert(bark.messages.size() == 1U && "new ESP3 packet during ESP2 Bark must prevent stale-snapshot alarm");
  assert(grass_state.fresh);
  clock_ms = 166001;
  connectivity_pass();
  assert(bark.messages.size() == 2U);
  assert(WiFi.rssi_queries == 1U);
  assert(Serial.rssi_markers == 1U);
  assert(std::strstr(Serial.last_rssi_marker, "event=GRASS_STALE") != nullptr);
  assert(std::strstr(Serial.last_rssi_marker, "rssi_dbm=-61") != nullptr);
  connectivity_pass();
  assert(bark.messages.size() == 2U);
  queue_grass(7); clock_ms = 181000;
  connectivity_pass();
  assert(bark.messages.size() == 3U);
  assert(WiFi.rssi_queries == 2U);
  assert(Serial.rssi_markers == 2U);
  assert(std::strstr(Serial.last_rssi_marker, "event=GRASS_RECOVERED") != nullptr);
  assert(std::strstr(Serial.last_rssi_marker, "rssi_dbm=-61") != nullptr);
  connectivity_pass();
  assert(bark.messages.size() == 3U);
  bark.wait = false;
  bark.fail = true;
  // Both sources have new genuine outages; failure cannot consume delivery.
  const auto p2 = ext::encode(s, 7, 2, {});
  WiFiUDP::queues[35112].push_back({p2.begin(), p2.end()});
  connectivity_pass();
  bark.messages.clear();
  clock_ms = 260001;
  const auto before = bark.messages.size();
  connectivity_pass();
  const auto initial = bark.messages.size();
  assert(initial == before + 2U);
  clock_ms += 1000;
  connectivity_pass();
  assert(bark.messages.size() == initial);
  clock_ms += 29000;
  connectivity_pass();
  assert(bark.messages.size() == initial + 2U);
  clock_ms += 30000;
  connectivity_pass();
  assert(bark.messages.size() == initial + 4U);
  for (unsigned i = 0; i < 10; ++i) {
    clock_ms += 30000;
    connectivity_pass();
  }
  assert(bark.messages.size() == initial + 4U);
  // A recovery supersedes exhausted/failed stale notices and successful
  // delivery clears its own pending state without changing tracker truth.
  queue_grass(8);
  bark.fail = false;
  connectivity_pass();
  assert(grass_state.fresh);
  const auto recovered = bark.messages.size();
  connectivity_pass();
  assert(bark.messages.size() == recovered);
  // Recover during the retry window: never send an obsolete offline notice.
  bark.fail = true;
  clock_ms += 76000;
  connectivity_pass();
  const auto failed_outage = bark.messages.size();
  queue_grass(9);
  bark.fail = false;
  connectivity_pass();
  assert(bark.messages.size() == failed_outage + 1U);
  assert(bark.messages.back().fingerprint.find("recovered") != std::string::npos);
  const auto recovered_pending = bark.messages.size();
  clock_ms += 30000;
  connectivity_pass();
  assert(bark.messages.size() == recovered_pending);
  std::puts("PASS main_loop_packet_during_bark_and_bounded_connectivity_retry");
}
