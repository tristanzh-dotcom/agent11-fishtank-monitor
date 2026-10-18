#include "temperature_engine.hpp"
#include <cassert>
#include <cstdio>
using namespace aquarium;
constexpr TemperatureThresholds defaults{45,47,55,57};
bool has(const std::vector<TemperatureEvent>& es, EventType t, EventState s) {
  for (const auto& e: es) if (e.type==t && e.state==s) return true;
  return false;
}
auto feed(TemperatureEngine& e, std::uint64_t t, double c) {
  return e.ingest({t,c,c});
}
int main() {
  // A same-value update cannot restart an existing candidate.
  TemperatureEngine e;
  feed(e,0,27.6);
  assert(e.update_thresholds(defaults));
  assert(has(feed(e,900000,27.6),EventType::high_temperature,EventState::opened));
  // Changed thresholds reset candidates, but preserve an active critical event.
  TemperatureEngine critical;
  feed(critical,0,28.8); feed(critical,300000,28.8);
  assert(critical.update_thresholds({45,47,57,59}));
  assert(has(feed(critical,3900000,28.8),EventType::high_temperature_critical,EventState::reminder));
  feed(critical,4000000,28.5);
  assert(critical.update_thresholds({45,47,58,60}));
  assert(!has(feed(critical,4899999,28.5),EventType::high_temperature_critical,EventState::resolved));
  assert(has(feed(critical,5799999,28.5),EventType::high_temperature_critical,EventState::resolved));
  TemperatureEngine candidate;
  feed(candidate,0,27.6);
  assert(candidate.update_thresholds({45,47,54,57}));
  assert(!has(feed(candidate,900000,27.6),EventType::high_temperature,EventState::opened));
  assert(has(feed(candidate,1800000,27.6),EventType::high_temperature,EventState::opened));
  // Invalid input cannot disturb a pending low candidate; low recovery is symmetric.
  TemperatureEngine low;
  feed(low,0,23.4);
  assert(!low.update_thresholds({39,47,55,57}));
  assert(!low.update_thresholds({45,47,47,57}));
  assert(!low.update_thresholds({45,47,55,65}));
  assert(has(feed(low,900000,23.4),EventType::low_temperature,EventState::opened));
  assert(low.update_thresholds({43,45,55,57}));
  feed(low,900001,22.5);
  assert(has(feed(low,1800001,22.5),EventType::low_temperature,EventState::resolved));
  // A policy update must not clear faults or replace their timing policy.
  TemperaturePolicy p; p.reminder_interval_ms=1000;
  TemperatureEngine fault(p);
  fault.ingest({0,std::nullopt,std::nullopt});
  fault.ingest({1,std::nullopt,std::nullopt});
  assert(fault.update_thresholds({45,47,57,59}));
  assert(has(fault.ingest({1001,std::nullopt,std::nullopt}),EventType::sensor_fault,EventState::reminder));
  assert(has(feed(fault,1002,25),EventType::sensor_fault,EventState::resolved));
  TemperaturePolicy custom; custom.gradient_c=2.0; custom.attention_duration_ms=123;
  assert(apply_temperature_thresholds(custom,{40,41,63,64}));
  assert(custom.low_recovery_c==20.5 && custom.high_recovery_c==31.5);
  assert(custom.gradient_c==2.0 && custom.attention_duration_ms==123);
  TemperatureEngine low_critical;
  feed(low_critical,0,22);feed(low_critical,300000,22);
  assert(low_critical.update_thresholds({40,43,55,57}));
  assert(has(feed(low_critical,3900000,21.8),EventType::low_temperature_critical,EventState::reminder));
  feed(low_critical,4000000,21.5);
  assert(low_critical.update_thresholds({40,43,55,57}));
  assert(has(feed(low_critical,4900000,21.5),EventType::low_temperature_critical,EventState::resolved));
  // Dynamic threshold updates cannot erase independent active diagnostics/history.
  TemperatureEngine gradient;
  gradient.ingest({0,25,23});gradient.ingest({600000,25,23});
  assert(gradient.update_thresholds({45,47,57,59}));
  gradient.ingest({600001,25,25});
  assert(has(gradient.ingest({1200001,25,25}),EventType::temperature_gradient,EventState::resolved));
  TemperatureEngine rapid;
  feed(rapid,0,25);
  assert(has(feed(rapid,1800000,26.5),EventType::temperature_rapid_change,EventState::opened));
  assert(rapid.update_thresholds({45,47,57,59}));
  // A full stable window starts recovery; it must then last another window.
  for (std::uint64_t t=1830000;t<5400000;t+=30000)
    assert(!has(feed(rapid,t,26.5),EventType::temperature_rapid_change,EventState::resolved));
  assert(has(feed(rapid,5400000,26.5),EventType::temperature_rapid_change,EventState::resolved));
  std::puts("PASS dynamic thresholds: candidates, active N3, recovery, faults, narrow policy");
}
