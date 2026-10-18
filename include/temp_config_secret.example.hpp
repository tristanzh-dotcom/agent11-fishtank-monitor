#pragma once
#include <array>
#include <cstdint>
// Copy to the ignored temp_config_secret.hpp only for a separately authorized
// private candidate. All-zero placeholder keeps both read and write UDP closed.
constexpr std::array<std::uint8_t, 32> kTempConfigKey{};
