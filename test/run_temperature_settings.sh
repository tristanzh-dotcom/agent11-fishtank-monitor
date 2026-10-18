#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mkdir -p .build
case "${1:-all}" in
engine|all)
c++ -std=c++17 -Wall -Wextra -Werror -Ilib/temperature_engine/include \
 test/test_temperature_settings_engine.cpp lib/temperature_engine/src/temperature_engine.cpp \
 -o .build/temperature_settings_engine_tests
.build/temperature_settings_engine_tests
;;
esac
case "${1:-all}" in
core|all)
c++ -std=c++17 -Wall -Wextra -Werror -Ilib/temperature_engine/include \
 -Ilib/temp_config/include test/test_temp_config.cpp lib/temp_config/src/temp_config.cpp \
 lib/temperature_engine/src/temperature_engine.cpp -lz -o .build/temp_config_tests
.build/temp_config_tests
;;
esac
case "${1:-all}" in
runtime|all)
c++ -std=c++17 -Wall -Wextra -Werror -DARDUINO \
 -Itest/temp_config_runtime_stubs -Itest/lan_runtime_stubs \
 -Ilib/temperature_engine/include -Ilib/temp_config/include \
 test/test_temp_config_runtime.cpp lib/temp_config/src/temp_config.cpp \
 lib/temp_config/src/temp_config_runtime.cpp lib/temperature_engine/src/temperature_engine.cpp \
 -o .build/temp_config_runtime_tests
for scenario in normal zero_rng missing_key; do .build/temp_config_runtime_tests "$scenario"; done
;;
esac
case "${1:-all}" in
main|all)
python3 - <<'PY'
from pathlib import Path
s=Path('src/main.cpp').read_text()
a=s.index('aquarium::temp_cfg::Config current_temperature_config()')
b=s.index('// End temperature configuration application.',a)
Path('.build/temp_config_apply.inc').write_text(s[a:b])
a=s.index('  aquarium::temp_cfg::tick(now_ms);',s.index('void loop()'))
b=s.index('  const auto readings = reader.read(now_ms);',a)
Path('.build/temp_config_sample_boundary.inc').write_text(s[a:b])
PY
c++ -std=c++17 -Wall -Wextra -Werror -I.build -Iinclude \
 -Ilib/temperature_engine/include -Ilib/temp_config/include -Ilib/active_event_snapshot/include \
 -Ilib/transport_contract/include -Ilib/tab5_lan_state/include \
 -Ilib/heartbeat_contract/include \
 test/test_temp_config_main.cpp lib/temperature_engine/src/temperature_engine.cpp \
 lib/temp_config/src/temp_config.cpp \
 lib/active_event_snapshot/src/active_event_snapshot.cpp lib/transport_contract/src/transport_contract.cpp \
 lib/transport_contract/src/daily_summary.cpp \
 lib/tab5_lan_state/src/tab5_lan_state.cpp -o .build/temp_config_main_tests
.build/temp_config_main_tests
;;
esac
