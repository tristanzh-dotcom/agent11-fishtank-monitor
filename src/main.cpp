#include "active_event_snapshot.hpp"
#include "bark_notifier.hpp"
#include "config.hpp"
#include "temp_config_runtime.hpp"
#include "delivery_coordinator.hpp"
#include "ds18b20_reader.hpp"
#include "heartbeat_contract.hpp"
#include "heartbeat_notifier.hpp"
#include "secrets.hpp"
#include "retry_backoff.hpp"
#include "scoped_event_outbox.hpp"
#include "daily_summary.hpp"
#include "diagnostic_log.hpp"
#include "extension_lan_state.hpp"
#include "grass_lan_state.hpp"
#include "wifi_power_policy.hpp"
#include "lan_air_probe.hpp"
#if !defined(AQUARIUM_DISABLE_TAB5_LAN)
#include "tab5_lan_state.hpp"
#endif

#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_sntp.h>
#include <esp_system.h>
#include <esp_wifi.h>
#if !defined(AQUARIUM_DISABLE_TAB5_LAN)
#include <WiFiUdp.h>
#endif

#include <array>
#include <algorithm>
#include <cstdint>
#include <ctime>
#include <cstring>
#include <optional>

namespace {

#if __has_include("temp_config_secret.hpp")
#include "temp_config_secret.hpp"
#else
#include "temp_config_secret.example.hpp"
#endif

#if !defined(AQUARIUM_DISABLE_TAB5_LAN)
#include "tab5_lan_secret.hpp"
#endif

constexpr char kFirmwareVersion[] = "esp1-lan-rx-20261130.1";
constexpr std::uint8_t kOneWirePin = 4;
constexpr std::time_t kMinimumReasonableEpochSeconds = 1700000000;
constexpr std::size_t kDiagnosticLogCapacity =
    aquarium::firmware::diagnostics::kCapacity;
constexpr std::uint64_t kDiagnosticLoopGapMs = 10000U;
using DiagnosticEvent = aquarium::firmware::diagnostics::Event;
using DiagnosticRecord = aquarium::firmware::diagnostics::Record;

aquarium::firmware::RuntimeConfig runtime_config =
    aquarium::firmware::default_runtime_config();
aquarium::TemperatureEngine engine(runtime_config.policy);
aquarium::ActiveEventSnapshot active_events;
aquarium::firmware::Ds18b20Reader reader(kOneWirePin, runtime_config);
aquarium::firmware::BarkNotifier bark;
aquarium::firmware::HeartbeatNotifier heartbeat;
aquarium::DeliveryCoordinator delivery(16, runtime_config.bark_enabled,
                                       runtime_config.mqtt_enabled);
std::array<aquarium::TemperatureEngine, 3> auxiliary_engines{
    aquarium::TemperatureEngine(runtime_config.auxiliary_tanks[0].policy),
    aquarium::TemperatureEngine(runtime_config.auxiliary_tanks[1].policy),
    aquarium::TemperatureEngine(runtime_config.auxiliary_tanks[2].policy)};

aquarium::temp_cfg::Config current_temperature_config() {
  aquarium::temp_cfg::Config config{};
  for (unsigned i = 0; i < config.size(); ++i) {
    const auto& policy = i == 0 ? runtime_config.policy
                               : runtime_config.auxiliary_tanks[i-1].policy;
    config[i] = {static_cast<std::uint8_t>(i+1),
                 {static_cast<std::uint8_t>(policy.low_critical_c * 2),
                  static_cast<std::uint8_t>(policy.low_attention_c * 2),
                  static_cast<std::uint8_t>(policy.high_attention_c * 2),
                  static_cast<std::uint8_t>(policy.high_critical_c * 2)}};
  }
  return config;
}

void apply_temperature_config(const aquarium::temp_cfg::Config& config, void*) {
  if (!aquarium::temp_cfg::valid_config(config)) return;
  // Called only by boot loading or the serial main-loop configuration poll.
  // Validation precedes every mutation; this block performs no I/O or publishing.
  aquarium::apply_temperature_thresholds(runtime_config.policy, config[0].thresholds);
  engine.update_thresholds(config[0].thresholds);
  for (unsigned i = 0; i < auxiliary_engines.size(); ++i) {
    aquarium::apply_temperature_thresholds(runtime_config.auxiliary_tanks[i].policy,
                                           config[i+1].thresholds);
    auxiliary_engines[i].update_thresholds(config[i+1].thresholds);
  }
}
// End temperature configuration application.
aquarium::transport::ScopedEventOutbox auxiliary_delivery(16);
aquarium::transport::DailySummaryScheduler daily_summary;
aquarium::extension_lan::State extension_state{};
aquarium::extension_lan::ConnectivityTracker extension_connectivity_tracker{};
aquarium::grass_lan::State grass_state{};
aquarium::grass_lan::ConnectivityTracker grass_connectivity_tracker{};
bool auxiliary_turn = false;
bool time_sync_completed = false;
// One bounded delivery slot per connectivity source. A new transition
// supersedes an unsent older state; receive/connectivity truth stays independent.
struct ConnectivityNoticePending {
  std::optional<aquarium::transport::ExtensionConnectivityEvent> event;
  std::optional<std::time_t> event_time;
  std::uint8_t attempts{};
  std::uint64_t next_attempt_ms{};
};
ConnectivityNoticePending extension_notice_pending{}, grass_notice_pending{};

aquarium::RetryBackoff wifi_backoff(1000U, 60000U);
aquarium::heartbeat::HeartbeatSchedule heartbeat_schedule(
    runtime_config.heartbeat_interval_ms, 5000U,
    runtime_config.heartbeat_interval_ms);
aquarium::firmware::diagnostics::Log diagnostic_log{};
std::uint64_t diagnostic_last_receive_at_ms{};
bool diagnostic_received_packet{};
std::uint64_t diagnostic_grass_last_receive_at_ms{};
bool diagnostic_grass_received_packet{};
bool diagnostic_dirty{};
bool diagnostic_storage_ok{};
bool diagnostic_wifi_seen_connected{};
bool diagnostic_wifi_down_pending{};
std::uint64_t diagnostic_wifi_down_since_ms{};
std::uint64_t diagnostic_last_loop_ms{};
bool diagnostic_has_loop_time{};
bool diagnostic_grass_rejection_recorded{};

void load_diagnostic_log() {
  aquarium::firmware::diagnostics::Log initialized{};
  initialized.magic = aquarium::firmware::diagnostics::kMagic;
  initialized.version = aquarium::firmware::diagnostics::kVersion;
  diagnostic_log = initialized;
  Preferences preferences;
  if (!preferences.begin("net_diag", false)) {
    diagnostic_storage_ok = false;
    Serial.println("DIAG_STORAGE unavailable");
    return;
  }
  diagnostic_storage_ok = true;
  const auto length = preferences.getBytesLength("ring");
  if (length == sizeof(diagnostic_log) &&
      preferences.getBytes("ring", &diagnostic_log,
                           sizeof(diagnostic_log)) == sizeof(diagnostic_log) &&
      aquarium::firmware::diagnostics::valid(diagnostic_log)) {
    // Current version loaded.
  } else if (length == sizeof(aquarium::firmware::diagnostics::LegacyLog)) {
    aquarium::firmware::diagnostics::LegacyLog legacy{};
    if (preferences.getBytes("ring", &legacy, sizeof(legacy)) ==
            sizeof(legacy) &&
        aquarium::firmware::diagnostics::migrateLegacy(legacy,
                                                       &diagnostic_log)) {
      diagnostic_dirty = true;
      Serial.println("DIAG_STORAGE migrated");
    } else {
      Serial.println("DIAG_STORAGE invalid");
      diagnostic_dirty = true;
    }
  } else if (length != 0U) {
    Serial.println("DIAG_STORAGE invalid");
    diagnostic_dirty = true;
  }
  preferences.end();
}

void persist_diagnostic_log() {
  if (!diagnostic_dirty) return;
  diagnostic_dirty = false;

  Preferences preferences;
  if (!preferences.begin("net_diag", false)) {
    diagnostic_storage_ok = false;
    Serial.println("DIAG_STORAGE write_unavailable");
    return;
  }
  const std::size_t written = preferences.putBytes(
      "ring", &diagnostic_log, sizeof(diagnostic_log));
  preferences.end();
  diagnostic_storage_ok = written == sizeof(diagnostic_log);
  if (!diagnostic_storage_ok) Serial.println("DIAG_STORAGE write_failed");
}

void record_diagnostic(DiagnosticEvent event, std::uint64_t uptime_ms,
                       std::uint32_t value = 0U,
                       std::uint32_t detail = 0U) {
  const std::time_t wall_time = std::time(nullptr);
  DiagnosticRecord record{};
  record.uptime_ms = static_cast<std::uint32_t>(uptime_ms);
  record.epoch_seconds =
      wall_time >= kMinimumReasonableEpochSeconds
          ? static_cast<std::uint32_t>(wall_time)
          : 0U;
  record.value = value;
  record.detail = detail;
  record.event = event;
  aquarium::firmware::diagnostics::append(&diagnostic_log, record);
  diagnostic_dirty = true;
}

void record_grass_diagnostic(DiagnosticEvent event, std::uint64_t uptime_ms,
                             std::uint32_t value = 0U,
                             std::uint32_t detail = 0U) {
  record_diagnostic(event, uptime_ms, value, detail);
  const auto counters = aquarium::grass_lan::receiveCounters();
  const auto index = (diagnostic_log.next + kDiagnosticLogCapacity - 1U) %
                     kDiagnosticLogCapacity;
  aquarium::firmware::diagnostics::setReceiveSnapshot(
      &diagnostic_log.records[index], counters.received, counters.accepted,
      counters.rejected);
}

const char* actual_wifi_power_save() {
  wifi_ps_type_t mode{};
  if (esp_wifi_get_ps(&mode) != ESP_OK) return "unavailable";
  return mode == WIFI_PS_NONE ? "none" : "enabled";
}

void dump_diagnostic_log() {
  Serial.printf("DIAG_BEGIN count=%u overwritten=%lu storage=%s\n",
                static_cast<unsigned>(diagnostic_log.count),
                static_cast<unsigned long>(diagnostic_log.overwritten),
                diagnostic_storage_ok ? "ok" : "unavailable");
  const std::size_t oldest =
      (diagnostic_log.next + kDiagnosticLogCapacity - diagnostic_log.count) %
      kDiagnosticLogCapacity;
  for (std::size_t offset = 0U; offset < diagnostic_log.count; ++offset) {
    const auto& record = diagnostic_log.records[(oldest + offset) %
                                                 kDiagnosticLogCapacity];
    const auto epoch = static_cast<unsigned long>(record.epoch_seconds);
    const auto uptime = static_cast<unsigned long>(record.uptime_ms);
    switch (record.event) {
      case DiagnosticEvent::boot:
        Serial.printf("DIAG event=BOOT epoch_s=%lu uptime_ms=%lu reset_reason=%lu\n",
                      epoch, uptime, static_cast<unsigned long>(record.value));
        break;
      case DiagnosticEvent::wifi_down:
        Serial.printf("DIAG event=WIFI_DOWN epoch_s=%lu uptime_ms=%lu\n",
                      epoch, uptime);
        break;
      case DiagnosticEvent::wifi_up:
        if (record.value == UINT32_MAX) {
          Serial.printf("DIAG event=WIFI_UP epoch_s=%lu uptime_ms=%lu reconnect_ms=na\n",
                        epoch, uptime);
        } else {
          Serial.printf("DIAG event=WIFI_UP epoch_s=%lu uptime_ms=%lu reconnect_ms=%lu\n",
                        epoch, uptime,
                        static_cast<unsigned long>(record.value));
        }
        break;
      case DiagnosticEvent::loop_gap:
        Serial.printf("DIAG event=LOOP_GAP epoch_s=%lu uptime_ms=%lu gap_ms=%lu\n",
                      epoch, uptime, static_cast<unsigned long>(record.value));
        break;
      case DiagnosticEvent::extension_first_packet:
        Serial.printf("DIAG event=EXT_FIRST_PACKET epoch_s=%lu uptime_ms=%lu sequence=%lu\n",
                      epoch, uptime, static_cast<unsigned long>(record.value));
        break;
      case DiagnosticEvent::extension_sender_session:
        Serial.printf("DIAG event=EXT_SENDER_SESSION epoch_s=%lu uptime_ms=%lu first_sequence=%lu\n",
                      epoch, uptime, static_cast<unsigned long>(record.value));
        break;
      case DiagnosticEvent::extension_stale:
        Serial.printf("DIAG event=EXT_STALE epoch_s=%lu uptime_ms=%lu age_ms=%lu sequence=%lu\n",
                      epoch, uptime, static_cast<unsigned long>(record.value),
                      static_cast<unsigned long>(record.detail));
        break;
      case DiagnosticEvent::extension_receive_gap:
        Serial.printf("DIAG event=EXT_RECEIVE_GAP epoch_s=%lu uptime_ms=%lu gap_ms=%lu missed_frames=%lu\n",
                      epoch, uptime, static_cast<unsigned long>(record.value),
                      static_cast<unsigned long>(record.detail));
        break;
      case DiagnosticEvent::grass_first_packet:
        Serial.printf("DIAG event=GRASS_FIRST_PACKET epoch_s=%lu uptime_ms=%lu sequence=%lu\n",
                      epoch, uptime, static_cast<unsigned long>(record.value));
        break;
      case DiagnosticEvent::grass_sender_session:
        Serial.printf("DIAG event=GRASS_SENDER_SESSION epoch_s=%lu uptime_ms=%lu first_sequence=%lu\n",
                      epoch, uptime, static_cast<unsigned long>(record.value));
        break;
      case DiagnosticEvent::grass_receive_gap:
        Serial.printf("DIAG event=GRASS_RECEIVE_GAP epoch_s=%lu uptime_ms=%lu gap_ms=%lu missed_frames=%lu\n",
                      epoch, uptime, static_cast<unsigned long>(record.value),
                      static_cast<unsigned long>(record.detail));
        break;
      case DiagnosticEvent::grass_stale:
        Serial.printf("DIAG event=GRASS_STALE epoch_s=%lu uptime_ms=%lu age_ms=%lu sequence=%lu\n",
                      epoch, uptime, static_cast<unsigned long>(record.value),
                      static_cast<unsigned long>(record.detail));
        break;
      case DiagnosticEvent::grass_recovered:
        Serial.printf("DIAG event=GRASS_RECOVERED epoch_s=%lu uptime_ms=%lu silence_ms=%lu missed_frames=%lu\n",
                      epoch, uptime, static_cast<unsigned long>(record.value),
                      static_cast<unsigned long>(record.detail));
        break;
      case DiagnosticEvent::grass_rejected:
        Serial.printf("DIAG event=GRASS_REJECTED epoch_s=%lu uptime_ms=%lu rejected=%lu\n",
                      epoch, uptime, static_cast<unsigned long>(record.value));
        break;
      case DiagnosticEvent::extension_recovered:
        Serial.printf("DIAG event=EXT_RECOVERED epoch_s=%lu uptime_ms=%lu silence_ms=%lu missed_frames=%lu\n",
                      epoch, uptime, static_cast<unsigned long>(record.value),
                      static_cast<unsigned long>(record.detail));
        break;
    }
    if ((record.receive.flags &
         aquarium::firmware::diagnostics::kHasReceiveSnapshot) != 0U) {
      Serial.printf("DIAG_RX event_index=%u received=%u accepted=%u rejected=%u saturated=%u\n",
                    static_cast<unsigned>(offset), record.receive.received,
                    record.receive.accepted, record.receive.rejected,
                    (record.receive.flags & aquarium::firmware::diagnostics::
                         kReceiveSnapshotSaturated) != 0U ? 1U : 0U);
    }
  }
  const auto extension_rx = aquarium::extension_lan::receiveCounters();
  const auto grass_rx = aquarium::grass_lan::receiveCounters();
  Serial.printf("DIAG firmware=%s counters_scope=boot\n", kFirmwareVersion);
  Serial.printf("DIAG wifi_power_save=%s\n", actual_wifi_power_save());
  Serial.printf("DIAG_RX source=ESP2 received=%lu accepted=%lu rejected=%lu\n",
                static_cast<unsigned long>(extension_rx.received),
                static_cast<unsigned long>(extension_rx.accepted),
                static_cast<unsigned long>(extension_rx.rejected));
  Serial.printf("DIAG_RX source=ESP3 received=%lu accepted=%lu rejected=%lu\n",
                static_cast<unsigned long>(grass_rx.received),
                static_cast<unsigned long>(grass_rx.accepted),
                static_cast<unsigned long>(grass_rx.rejected));
  Serial.println("DIAG_END");
}

void process_diagnostic_command() {
  static char command[24]{};
  static std::size_t length{};
  while (Serial.available() > 0) {
    const int input = Serial.read();
    if (input == '\r') continue;
    if (input == '\n') {
      command[length] = '\0';
      if (std::strcmp(command, "DIAG") == 0) dump_diagnostic_log();
      else aquarium::diagnostics::airCommand(command);
      length = 0U;
    } else if (length + 1U < sizeof(command)) {
      command[length++] = static_cast<char>(input);
    } else {
      length = 0U;
    }
  }
}

void record_extension_packet(const aquarium::extension_lan::State& state) {
  if (!state.has_packet ||
      state.received_at_ms == diagnostic_last_receive_at_ms) {
    return;
  }
  if (!diagnostic_received_packet) {
    record_diagnostic(DiagnosticEvent::extension_first_packet,
                      state.received_at_ms, state.sequence);
    diagnostic_received_packet = true;
  } else if (state.sender_session_changed) {
    record_diagnostic(DiagnosticEvent::extension_sender_session,
                      state.received_at_ms, state.sequence);
  }
  if (state.receive_gap_ms > 15000U || state.missed_frames > 0U) {
    record_diagnostic(DiagnosticEvent::extension_receive_gap,
                      state.received_at_ms,
                      static_cast<std::uint32_t>(state.receive_gap_ms),
                      state.missed_frames);
  }
  diagnostic_last_receive_at_ms = state.received_at_ms;
}

void record_grass_packet(const aquarium::grass_lan::State& state) {
  if (!state.has_packet ||
      state.received_at_ms == diagnostic_grass_last_receive_at_ms) return;
  if (!diagnostic_grass_received_packet) {
    record_diagnostic(DiagnosticEvent::grass_first_packet,
                      state.received_at_ms, state.sequence);
    diagnostic_grass_received_packet = true;
  } else if (state.sender_session_changed) {
    record_diagnostic(DiagnosticEvent::grass_sender_session,
                      state.received_at_ms, state.sequence);
  }
  if (state.receive_gap_ms > 45000U || state.missed_frames > 0U) {
    record_diagnostic(DiagnosticEvent::grass_receive_gap,
                      state.received_at_ms,
                      static_cast<std::uint32_t>(state.receive_gap_ms),
                      state.missed_frames);
  }
  diagnostic_grass_last_receive_at_ms = state.received_at_ms;
}
#if !defined(AQUARIUM_DISABLE_TAB5_LAN)
WiFiUDP tab5_lan_udp;
std::uint64_t tab5_source_id{};
std::uint32_t tab5_sequence{};
constexpr std::uint16_t kTab5LanPort = 35111U;

std::array<std::uint8_t, 32> tab5_lan_key() {
  std::array<std::uint8_t, 32> key{};
  std::copy_n(kTab5LanStateKey, key.size(), key.begin());
  return key;
}

std::array<aquarium::tab5::ThermalState, 3> auxiliary_thermal_states(
    const aquarium::firmware::Ds18b20Reader::TemperatureReadings& readings) {
  std::array<aquarium::tab5::ThermalState, 3> states{
      aquarium::tab5::ThermalState::no_signal,
      aquarium::tab5::ThermalState::no_signal,
      aquarium::tab5::ThermalState::no_signal};
  for (std::size_t index = 0U; index < states.size(); ++index) {
    if (readings.auxiliary_states[index] !=
        aquarium::firmware::SensorBindingState::valid) {
      continue;
    }
    const auto status = aquarium::transport::temperature_reading_status(
        readings.auxiliary_c[index], runtime_config.auxiliary_tanks[index].policy);
    switch (status) {
      case aquarium::transport::TemperatureReadingStatus::normal:
        states[index] = aquarium::tab5::ThermalState::normal;
        break;
      case aquarium::transport::TemperatureReadingStatus::low:
      case aquarium::transport::TemperatureReadingStatus::low_critical:
        states[index] = aquarium::tab5::ThermalState::low;
        break;
      case aquarium::transport::TemperatureReadingStatus::high:
      case aquarium::transport::TemperatureReadingStatus::high_critical:
        states[index] = aquarium::tab5::ThermalState::high;
        break;
      case aquarium::transport::TemperatureReadingStatus::invalid:
        states[index] = aquarium::tab5::ThermalState::no_signal;
        break;
    }
  }
  return states;
}

void publish_tab5_lan_state(
    const aquarium::firmware::Ds18b20Reader::TemperatureReadings& readings,
    std::uint64_t now_ms) {
  if (WiFi.status() != WL_CONNECTED) return;
  // Relay only a fresh ESP3 sample, with its remaining source lifetime.
  const auto grass = aquarium::grass_lan::snapshot(now_ms);
  const std::uint64_t age_ms = grass.has_packet && now_ms >= grass.received_at_ms
                                  ? now_ms - grass.received_at_ms : 75000U;
  const auto remaining_ms = grass.fresh && age_ms < 75000U ? 75000U - age_ms : 0U;
  const auto state = aquarium::tab5::make_lan_state(
      readings.primary, readings.auxiliary_c, auxiliary_thermal_states(readings),
      active_events, grass.temperature_c[0].has_value()
          ? std::optional<double>{*grass.temperature_c[0]} : std::nullopt,
      remaining_ms);
  const auto packet = aquarium::tab5::encode_packet(
      state, tab5_source_id, ++tab5_sequence, tab5_lan_key());
  if (!tab5_lan_udp.beginPacket(IPAddress(255, 255, 255, 255), kTab5LanPort)) {
    return;
  }
  tab5_lan_udp.write(packet.data(), packet.size());
  tab5_lan_udp.endPacket();
}
#endif

std::uint64_t monotonic_millis() {
  static std::uint32_t previous = 0;
  static std::uint64_t epoch = 0;
  const std::uint32_t current = millis();
  if (current < previous) {
    epoch += (1ULL << 32U);
  }
  previous = current;
  return epoch + current;
}

void send_connectivity_notice(ConnectivityNoticePending& pending,
                              bool grass_source) {
  const auto now_ms = monotonic_millis();
  if (!pending.event || now_ms < pending.next_attempt_ms) return;
  const auto epoch = std::time(nullptr);
  const auto send_time = epoch >= kMinimumReasonableEpochSeconds
      ? std::optional<std::time_t>{epoch} : std::nullopt;
  const auto message = aquarium::transport::extension_connectivity_message(
      *pending.event, grass_source ? 75000U : aquarium::extension_lan::kFreshnessMs,
      pending.event_time, send_time,
      grass_source ? "南美草缸" : "南美异形缸",
      grass_source ? "ESP3" : "温控ESP2号", grass_source ? "esp3" : "esp2");
  const bool delivered = bark.notify(message);
  ++pending.attempts;
  Serial.println(delivered ? "connectivity bark delivered"
                           : "connectivity bark failed");
  if (delivered || pending.attempts >= 3U) {
    pending.event.reset();
  } else {
    pending.next_attempt_ms = monotonic_millis() + 30000U;
  }
}

void observe_time_sync() {
  if (sntp_get_sync_status() == SNTP_SYNC_STATUS_COMPLETED) {
    time_sync_completed = true;
  }
}

std::optional<std::time_t> event_calendar_time(std::time_t sampled_at) {
  if (!time_sync_completed || sampled_at < kMinimumReasonableEpochSeconds) {
    return std::nullopt;
  }
  return sampled_at;
}

void print_temperature(const char* label, const std::optional<double>& value) {
  Serial.print(label);
  Serial.print('=');
  if (value.has_value()) {
    Serial.print(*value, 2);
    Serial.print("C");
  } else {
    Serial.print("invalid");
  }
}

const char* binding_state_name(
    aquarium::firmware::SensorBindingState state) {
  switch (state) {
    case aquarium::firmware::SensorBindingState::valid:
      return "valid";
    case aquarium::firmware::SensorBindingState::unconfigured:
      return "unconfigured";
    case aquarium::firmware::SensorBindingState::duplicate:
      return "duplicate";
  }
  return "unknown";
}

void print_readings(
    const aquarium::firmware::Ds18b20Reader::TemperatureReadings& readings) {
  Serial.print("sample at_ms=");
  Serial.print(readings.at_ms);
  Serial.print(' ');
  print_temperature("main_tank", readings.primary.display_c);
  Serial.print(' ');
  print_temperature("sump_tank", readings.primary.return_c);
  for (std::size_t index = 0; index < readings.auxiliary_c.size(); ++index) {
    Serial.print(' ');
    print_temperature(runtime_config.auxiliary_tanks[index].key,
                      readings.auxiliary_c[index]);
    Serial.print(" binding=");
    Serial.print(binding_state_name(readings.auxiliary_states[index]));
  }
  Serial.println();
}

aquarium::transport::LocalDateTime local_time_from_epoch(std::time_t epoch) {
  constexpr std::time_t kShanghaiOffsetSeconds = 8 * 60 * 60;
  const std::time_t local_epoch = epoch + kShanghaiOffsetSeconds;
  std::tm broken_down{};
  if (gmtime_r(&local_epoch, &broken_down) == nullptr) {
    return {};
  }
  return aquarium::transport::LocalDateTime{
      broken_down.tm_year + 1900,
      broken_down.tm_mon + 1,
      broken_down.tm_mday,
      broken_down.tm_hour,
      broken_down.tm_min,
      broken_down.tm_sec,
      true};
}

aquarium::transport::DailyTemperatureSnapshot daily_snapshot(
    const aquarium::firmware::Ds18b20Reader::TemperatureReadings& readings,
    std::time_t sampled_at) {
  aquarium::transport::DailyTemperatureSnapshot snapshot{};
  if (sampled_at >= 1700000000) {
    snapshot.sampled_at = local_time_from_epoch(sampled_at);
  }
  snapshot.main_c = readings.primary.display_c;
  snapshot.sump_c = readings.primary.return_c;
  snapshot.main_status = aquarium::transport::temperature_reading_status(
      snapshot.main_c, runtime_config.policy);
  for (std::size_t index = 0; index < readings.auxiliary_c.size(); ++index) {
    snapshot.auxiliary_c[index] = readings.auxiliary_c[index];
    switch (readings.auxiliary_states[index]) {
      case aquarium::firmware::SensorBindingState::valid:
        snapshot.auxiliary_states[index] =
            readings.auxiliary_c[index].has_value()
                ? aquarium::transport::SummaryReadingState::valid
                : aquarium::transport::SummaryReadingState::invalid;
        break;
      case aquarium::firmware::SensorBindingState::unconfigured:
        snapshot.auxiliary_states[index] =
            aquarium::transport::SummaryReadingState::unconfigured;
        break;
      case aquarium::firmware::SensorBindingState::duplicate:
        snapshot.auxiliary_states[index] =
            aquarium::transport::SummaryReadingState::configuration_error;
        break;
    }
    if (snapshot.auxiliary_states[index] ==
        aquarium::transport::SummaryReadingState::valid) {
      snapshot.auxiliary_status[index] =
          aquarium::transport::temperature_reading_status(
              snapshot.auxiliary_c[index],
              runtime_config.auxiliary_tanks[index].policy);
    }
  }
  // ESP3 supplies grass in slot 0; ESP2 supplies pleco in slot 1.
  const std::size_t index = aquarium::extension_lan::kPlecoSlot;
  auto& extension = snapshot.extension_tanks[index];
  extension.temperature_c =
      extension_state.temperature_c[index].has_value()
          ? std::optional<double>{*extension_state.temperature_c[index]}
          : std::nullopt;
  extension.state = extension.temperature_c.has_value()
                        ? aquarium::transport::SummaryReadingState::valid
                        : aquarium::transport::SummaryReadingState::invalid;
  extension.fresh = extension_state.fresh;
  if (extension.state == aquarium::transport::SummaryReadingState::valid) {
    extension.status =
        extension_state.thermal_state[index] ==
                aquarium::extension_lan::ThermalState::high
            ? aquarium::transport::TemperatureReadingStatus::high
            : extension_state.thermal_state[index] ==
                      aquarium::extension_lan::ThermalState::low
                  ? aquarium::transport::TemperatureReadingStatus::low
            : aquarium::transport::TemperatureReadingStatus::normal;
  }
  auto& grass = snapshot.extension_tanks[0];
  grass.temperature_c = grass_state.temperature_c[0].has_value()
                            ? std::optional<double>{
                                  *grass_state.temperature_c[0]}
                            : std::nullopt;
  grass.state = grass.temperature_c.has_value()
                    ? aquarium::transport::SummaryReadingState::valid
                    : aquarium::transport::SummaryReadingState::invalid;
  grass.fresh = grass_state.fresh;
  if (grass.state == aquarium::transport::SummaryReadingState::valid) {
    grass.status =
        grass_state.thermal_state[0] == aquarium::grass_lan::ThermalState::high
            ? aquarium::transport::TemperatureReadingStatus::high
            : grass_state.thermal_state[0] ==
                      aquarium::grass_lan::ThermalState::low
                  ? aquarium::transport::TemperatureReadingStatus::low
                  : aquarium::transport::TemperatureReadingStatus::normal;
  }
  return snapshot;
}

void connect_wifi(std::uint64_t now_ms) {
  static bool was_connected = false;
  static bool scan_completed = false;
  if (WiFi.status() == WL_CONNECTED) {
    if (!was_connected) {
      Serial.print("wifi connected ip=");
      Serial.println(WiFi.localIP());
      Serial.printf("DIAG_WIFI_PS event=WIFI_UP wifi_power_save=%s\n",
                    actual_wifi_power_save());
      const std::uint32_t reconnect_ms =
          diagnostic_wifi_down_pending
              ? static_cast<std::uint32_t>(now_ms -
                                           diagnostic_wifi_down_since_ms)
              : UINT32_MAX;
      record_diagnostic(DiagnosticEvent::wifi_up, now_ms, reconnect_ms);
      diagnostic_wifi_seen_connected = true;
      diagnostic_wifi_down_pending = false;
      was_connected = true;
    }
    wifi_backoff.record_success();
    return;
  }
  if (was_connected) {
    Serial.println("wifi disconnected");
    was_connected = false;
    if (diagnostic_wifi_seen_connected) {
      record_diagnostic(DiagnosticEvent::wifi_down, now_ms);
      diagnostic_wifi_down_pending = true;
      diagnostic_wifi_down_since_ms = now_ms;
    }
  }
  if (!wifi_backoff.should_attempt(now_ms)) {
    return;
  }
  WiFi.mode(WIFI_STA);
  if (!scan_completed) {
    const int network_count = WiFi.scanNetworks(false, true);
    bool configured_ssid_seen = false;
    for (int index = 0; index < network_count; ++index) {
      if (WiFi.SSID(index) == aquarium::secrets::kWifiSsid) {
        configured_ssid_seen = true;
        break;
      }
    }
    Serial.print("wifi scan count=");
    Serial.print(network_count);
    Serial.print(" configured_ssid_seen=");
    Serial.println(configured_ssid_seen ? 1 : 0);
    WiFi.scanDelete();
    scan_completed = true;
  }
  Serial.print("wifi connecting status=");
  Serial.println(static_cast<int>(WiFi.status()));
  WiFi.begin(aquarium::secrets::kWifiSsid, aquarium::secrets::kWifiPassword);
  wifi_backoff.record_failure(now_ms);
}

}  // namespace

void setup() {
  Serial.begin(115200);
  const bool wifi_power_policy_ok =
      aquarium::firmware::configureNoWifiPowerSave(WiFi, WIFI_PS_NONE);
  Serial.println(wifi_power_policy_ok ? "ESP1_WIFI_PS=NONE"
                                      : "ESP1_WIFI_PS=SET_FAILED");
  Serial.printf("ESP1_FIRMWARE_VERSION=%s\n", kFirmwareVersion);
  load_diagnostic_log();
  record_diagnostic(DiagnosticEvent::boot, monotonic_millis(),
                    static_cast<std::uint32_t>(esp_reset_reason()));
  persist_diagnostic_log();
  connect_wifi(monotonic_millis());
  aquarium::temp_cfg::begin(current_temperature_config(), apply_temperature_config,
                            nullptr, kTempConfigKey.data(), kTempConfigKey.size());
  heartbeat.begin_time_sync();
  reader.begin();
  aquarium::extension_lan::begin();
  aquarium::grass_lan::begin();
#if !defined(AQUARIUM_DISABLE_TAB5_LAN)
  tab5_source_id = (static_cast<std::uint64_t>(esp_random()) << 32U) |
                   static_cast<std::uint64_t>(esp_random());
#endif
}

void loop() {
  static std::uint64_t last_sample_at_ms = 0;
  process_diagnostic_command();
  aquarium::diagnostics::tickAirProbe();
  std::uint64_t now_ms = monotonic_millis();
  if (diagnostic_has_loop_time &&
      now_ms - diagnostic_last_loop_ms >= kDiagnosticLoopGapMs) {
    record_diagnostic(
        DiagnosticEvent::loop_gap, now_ms,
        static_cast<std::uint32_t>(now_ms - diagnostic_last_loop_ms));
  }
  diagnostic_last_loop_ms = now_ms;
  diagnostic_has_loop_time = true;

  connect_wifi(now_ms);
  constexpr std::uint64_t kCatchUpEntryBudgetMs = 25U;
  now_ms = monotonic_millis();
  const bool extension_batch_full = aquarium::extension_lan::tick(now_ms);
  observe_time_sync();
  auto latest_extension_state = aquarium::extension_lan::snapshot(now_ms);
  // A full batch can leave a valid datagram queued behind rejected ones.
  if (extension_batch_full && latest_extension_state.has_packet &&
      !latest_extension_state.fresh) {
    const auto catch_up_at_ms = monotonic_millis();
    if (catch_up_at_ms - now_ms < kCatchUpEntryBudgetMs) {
      now_ms = catch_up_at_ms;
      aquarium::extension_lan::tick(now_ms);
      latest_extension_state = aquarium::extension_lan::snapshot(now_ms);
    }
  }
  record_extension_packet(latest_extension_state);
  if (runtime_config.bark_enabled && WiFi.status() == WL_CONNECTED) {
    const auto transition = aquarium::extension_lan::observeConnectivity(
        &extension_connectivity_tracker, latest_extension_state);
    if (transition != aquarium::extension_lan::ConnectivityEvent::none) {
      if (transition == aquarium::extension_lan::ConnectivityEvent::offline) {
        record_diagnostic(
            DiagnosticEvent::extension_stale, now_ms,
            static_cast<std::uint32_t>(now_ms -
                                       latest_extension_state.received_at_ms),
            latest_extension_state.sequence);
      } else {
        record_diagnostic(
            DiagnosticEvent::extension_recovered,
            latest_extension_state.received_at_ms,
            static_cast<std::uint32_t>(
                latest_extension_state.receive_gap_ms),
            latest_extension_state.missed_frames);
      }
      const std::time_t event_epoch = std::time(nullptr);
      const auto event_time =
          event_epoch >= kMinimumReasonableEpochSeconds
              ? std::optional<std::time_t>{event_epoch}
              : std::nullopt;
      const auto event_type =
          transition == aquarium::extension_lan::ConnectivityEvent::offline
              ? aquarium::transport::ExtensionConnectivityEvent::offline
              : aquarium::transport::ExtensionConnectivityEvent::recovered;
      extension_notice_pending = {event_type, event_time, 0U, 0U};
    }
    send_connectivity_notice(extension_notice_pending, false);
  }
  // The ESP2 Bark request above is synchronous. Poll ESP3 after it returns,
  // using the current clock, before making this source's connectivity decision.
  now_ms = monotonic_millis();
  const bool grass_batch_full = aquarium::grass_lan::tick(now_ms);
  grass_state = aquarium::grass_lan::snapshot(now_ms);
  if (grass_batch_full && grass_state.has_packet && !grass_state.fresh) {
    const auto catch_up_at_ms = monotonic_millis();
    if (catch_up_at_ms - now_ms < kCatchUpEntryBudgetMs) {
      now_ms = catch_up_at_ms;
      aquarium::grass_lan::tick(now_ms);
      grass_state = aquarium::grass_lan::snapshot(now_ms);
    }
  }
  const auto grass_rx = aquarium::grass_lan::receiveCounters();
  if (!diagnostic_grass_rejection_recorded && grass_rx.rejected > 0U) {
    record_grass_diagnostic(DiagnosticEvent::grass_rejected, now_ms,
                            grass_rx.rejected);
    persist_diagnostic_log();
    diagnostic_grass_rejection_recorded = true;
  }
  record_grass_packet(grass_state);
  if (runtime_config.bark_enabled && WiFi.status() == WL_CONNECTED) {
    const auto grass_transition =
        aquarium::grass_lan::observeConnectivity(&grass_connectivity_tracker,
                                                 grass_state);
    if (grass_transition != aquarium::grass_lan::ConnectivityEvent::none) {
      const char* grass_event_name =
          grass_transition == aquarium::grass_lan::ConnectivityEvent::offline
              ? "GRASS_STALE"
              : "GRASS_RECOVERED";
      Serial.printf("DIAG_WIFI_RSSI event=%s rssi_dbm=%d\n",
                    grass_event_name, WiFi.RSSI());
      if (grass_transition == aquarium::grass_lan::ConnectivityEvent::offline) {
        record_grass_diagnostic(
            DiagnosticEvent::grass_stale, now_ms,
            static_cast<std::uint32_t>(now_ms - grass_state.received_at_ms),
            grass_state.sequence);
      } else {
        record_grass_diagnostic(
            DiagnosticEvent::grass_recovered, grass_state.received_at_ms,
            static_cast<std::uint32_t>(grass_state.receive_gap_ms),
            grass_state.missed_frames);
      }
      persist_diagnostic_log();
      const std::time_t event_epoch = std::time(nullptr);
      const auto event_time =
          event_epoch >= kMinimumReasonableEpochSeconds
              ? std::optional<std::time_t>{event_epoch}
              : std::nullopt;
      const auto event_type =
          grass_transition == aquarium::grass_lan::ConnectivityEvent::offline
              ? aquarium::transport::ExtensionConnectivityEvent::offline
              : aquarium::transport::ExtensionConnectivityEvent::recovered;
      grass_notice_pending = {event_type, event_time, 0U, 0U};
    }
    send_connectivity_notice(grass_notice_pending, true);
  }

  // Finish configuration work outside sampling/publishing, then refresh time
  // after any NVS latency before freshness and sample scheduling decisions.
  now_ms = monotonic_millis();
  aquarium::temp_cfg::tick(now_ms);
  // Account for elapsed notification/configuration time before sampling.
  now_ms = monotonic_millis();
  latest_extension_state = aquarium::extension_lan::snapshot(now_ms);
  grass_state = aquarium::grass_lan::snapshot(now_ms);
  if (now_ms - last_sample_at_ms < runtime_config.sample_interval_ms) {
    persist_diagnostic_log();
    delay(50);
    return;
  }
  last_sample_at_ms = now_ms;

  const auto readings = reader.read(now_ms);
  extension_state = latest_extension_state;
  const auto& sample = readings.primary;
  observe_time_sync();
  const std::time_t sampled_at = std::time(nullptr);
  const auto event_time = event_calendar_time(sampled_at);
  print_readings(readings);
  const auto events = engine.ingest(sample);
  active_events.apply(events);
#if !defined(AQUARIUM_DISABLE_TAB5_LAN)
  publish_tab5_lan_state(readings, monotonic_millis());
#endif
  for (const auto& event : events) {
    delivery.enqueue(event, event_time);
  }

  for (std::size_t index = 0; index < auxiliary_engines.size(); ++index) {
    if (readings.auxiliary_states[index] !=
        aquarium::firmware::SensorBindingState::valid) {
      continue;
    }
    const auto auxiliary_events = auxiliary_engines[index].ingest(
        aquarium::TemperatureSample{now_ms, readings.auxiliary_c[index],
                                    std::nullopt});
    for (const auto& event : auxiliary_events) {
      if (!runtime_config.bark_enabled) {
        continue;
      }
      auxiliary_delivery.push({runtime_config.auxiliary_tanks[index].key,
                               runtime_config.auxiliary_tanks[index].label,
                               event,
                               event_time});
    }
  }

  if (runtime_config.bark_enabled && sampled_at >= 1700000000) {
    const auto local_time = local_time_from_epoch(sampled_at);
    daily_summary.observe(local_time, monotonic_millis(),
                          daily_snapshot(readings, sampled_at));
  }

  bool attempted_alert = false;
  const auto* main_event = delivery.bark_front();
  const auto* auxiliary_event = auxiliary_delivery.front();
  if (runtime_config.bark_enabled &&
      (main_event != nullptr || auxiliary_event != nullptr)) {
    attempted_alert = true;
    const bool choose_auxiliary =
        auxiliary_event != nullptr &&
        (main_event == nullptr || auxiliary_turn);
    if (choose_auxiliary) {
      const bool delivered = bark.notify(*auxiliary_event,
                                         runtime_config.aquarium_id);
      Serial.println(delivered ? "auxiliary bark delivered"
                               : "auxiliary bark failed");
      if (delivered) {
        auxiliary_delivery.pop();
      }
      auxiliary_turn = false;
    } else {
      const auto* main_record = delivery.bark_record_front();
      const bool delivered =
          main_record != nullptr &&
          bark.notify(main_record->event, runtime_config.aquarium_id,
                      main_record->event_time);
      Serial.println(delivered ? "main bark delivered" : "main bark failed");
      delivery.acknowledge_bark(delivered);
      auxiliary_turn = true;
    }
  }
  daily_summary.expire(monotonic_millis());
  if (runtime_config.bark_enabled && !attempted_alert && delivery.bark_front() == nullptr &&
      auxiliary_delivery.front() == nullptr && daily_summary.pending() != nullptr) {
    const bool delivered =
        bark.notify(*daily_summary.pending(), runtime_config.aquarium_id);
    Serial.println(delivered ? "daily bark delivered" : "daily bark failed");
    daily_summary.acknowledge(delivered);
  }
  if (runtime_config.heartbeat_enabled && WiFi.status() == WL_CONNECTED &&
      heartbeat_schedule.should_attempt(now_ms)) {
    std::optional<aquarium::heartbeat::TemperatureSnapshot>
        temperature_snapshot;
    if (sampled_at >= 1700000000) {
      // Sensor/Bark work may have crossed the extension freshness deadline.
      const auto query_extension_state =
          aquarium::extension_lan::snapshot(monotonic_millis());
      const aquarium::transport::DailyTemperatureSummary summary{
          0U, aquarium::transport::DailySlot::morning,
          daily_snapshot(readings, sampled_at)};
      temperature_snapshot = aquarium::heartbeat::TemperatureSnapshot{
          static_cast<std::uint64_t>(sampled_at) * 1000ULL,
          aquarium::transport::temperature_query_body(
              summary, aquarium::transport::WaterQueryReading{
                  query_extension_state.water_temperature_c.has_value()
                      ? std::optional<double>{*query_extension_state.water_temperature_c}
                      : std::nullopt,
                  query_extension_state.fresh,
                  static_cast<aquarium::transport::WaterQueryState>(
                      query_extension_state.water_state)})};
    }
    const bool delivered = heartbeat.notify(sample, active_events, now_ms,
                                            temperature_snapshot);
    Serial.println(delivered ? "heartbeat delivered" : "heartbeat failed");
    if (delivered) {
      heartbeat_schedule.record_success(now_ms);
    } else {
      heartbeat_schedule.record_failure(now_ms);
    }
  }
  persist_diagnostic_log();
}
