#include "config.hpp"
#include "temp_config.hpp"
#include "active_event_snapshot.hpp"
#include "transport_contract.hpp"
#include "daily_summary.hpp"
#include "tab5_lan_state.hpp"
#include <cassert>
#include <cstdio>
#include <optional>
using namespace aquarium;
std::uint64_t clock_ms=1000, last_sample_at_ms=0, sampled_clock=0;
std::uint64_t monotonic_millis(){return clock_ms;}
auto runtime_config=firmware::default_runtime_config();
TemperatureEngine engine(runtime_config.policy);
std::array<TemperatureEngine,3> auxiliary_engines{
  TemperatureEngine(runtime_config.auxiliary_tanks[0].policy),
  TemperatureEngine(runtime_config.auxiliary_tanks[1].policy),
  TemperatureEngine(runtime_config.auxiliary_tanks[2].policy)};
ActiveEventSnapshot active_events;
#include "temp_config_apply.inc"
namespace aquarium::temp_cfg {
unsigned polls=0;std::uint64_t delay_ms=0;std::optional<Config> pending;
void tick(std::uint64_t){++polls;clock_ms+=delay_ms;if(pending){apply_temperature_config(*pending,nullptr);pending.reset();}}
}
namespace aquarium::extension_lan {
std::uint64_t snapshot_at=0;
int snapshot(std::uint64_t at){snapshot_at=at;return 0;}
}
namespace aquarium::grass_lan {
std::uint64_t snapshot_at=0;
int snapshot(std::uint64_t at){snapshot_at=at;return 0;}
}
int grass_state=0;
void persist_diagnostic_log(){}
void delay(unsigned){}
void pass(){
  auto now_ms=monotonic_millis();
  int latest_extension_state=0;
#include "temp_config_sample_boundary.inc"
  (void)latest_extension_state;
  sampled_clock=now_ms;
}
int main(){
  auto c=current_temperature_config();
  assert(c[1].thresholds.low_critical==41);
  engine.ingest({0,28.8,28.8});auto events=engine.ingest({300000,28.8,28.8});
  active_events.apply(events);
  // Begin a candidate in unchanged auxiliary tank 1; another tank must not reset it.
  auxiliary_engines[0].ingest({0,22.4,22.4});
  c[0].thresholds={45,47,57,59};c[2].thresholds={40,42,58,60};
  temp_cfg::pending=c;
  pass();assert(temp_cfg::polls==1 && sampled_clock==0 && last_sample_at_ms==0);
  assert(runtime_config.policy.high_attention_c==28.5);
  assert(runtime_config.auxiliary_tanks[1].policy.low_attention_c==21);
  assert(runtime_config.auxiliary_tanks[0].policy.low_attention_c==22.5);
  assert(runtime_config.sample_interval_ms==30000);
  assert(transport::temperature_reading_status(28.0,runtime_config.policy)==transport::TemperatureReadingStatus::normal);
  assert(transport::temperature_reading_status(28.0,runtime_config.auxiliary_tanks[0].policy)==transport::TemperatureReadingStatus::high);
  assert(tab5::make_lan_state({300000,28.8,28.8},{},{},active_events).thermal_state==tab5::ThermalState::high);
  auto still_critical=engine.ingest({3900000,28.8,28.8});
  assert(still_critical.size()==1 && still_critical[0].severity==Severity::n3);
  assert(auxiliary_engines[0].ingest({900000,22.4,22.4}).size()==1);
  clock_ms=29000;temp_cfg::delay_ms=2000;pass();
  assert(sampled_clock==31000 && last_sample_at_ms==31000);
  assert(extension_lan::snapshot_at==31000 && grass_lan::snapshot_at==31000);
  clock_ms=32000;temp_cfg::delay_ms=0;pass();
  assert(sampled_clock==31000 && last_sample_at_ms==31000 && temp_cfg::polls==3);
  std::puts("PASS production apply and sample boundary: four engines/policies, independent tank timers, refreshed clock");
}
