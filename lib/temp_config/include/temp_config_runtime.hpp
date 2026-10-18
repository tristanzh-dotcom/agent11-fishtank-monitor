#pragma once
#include "temp_config.hpp"
namespace aquarium::temp_cfg {
// Loads thresholds at boot; no UDP socket is opened until key/RF/challenge are ready.
void begin(const Config& defaults, Apply apply, void* context,
           const std::uint8_t* key, std::size_t key_length);
void tick(std::uint64_t now_ms);
}  // namespace aquarium::temp_cfg
