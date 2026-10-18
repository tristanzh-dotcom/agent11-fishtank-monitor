#pragma once
#include "temperature_engine.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace aquarium::temp_cfg {
using Key = std::array<std::uint8_t, 32>;
using Packet = std::array<std::uint8_t, 104>;
using Record = std::array<std::uint8_t, 40>;
struct TankConfig {
  std::uint8_t id;
  TemperatureThresholds thresholds;
};
using Config = std::array<TankConfig, 4>;
using Apply = void (*)(const Config&, void*);
bool valid_config(const Config& config);
bool configured_key(const std::uint8_t* key, std::size_t length);
enum class ReadStatus { missing, present, error };
class Storage {
 public:
  virtual ~Storage() = default;
  virtual ReadStatus read(unsigned slot, Record& record) = 0;
  virtual bool write(unsigned slot, const Record& record) = 0;
};

class Controller {
 public:
  Controller(Storage& storage, const Config& defaults, const Key& key,
             Apply apply, void* context);
  void load();
  void set_challenge(std::uint64_t challenge);
  std::optional<Packet> handle(const Packet& request);
  std::uint64_t version() const { return version_; }
  std::uint8_t source() const { return source_; }
 private:
  std::optional<Packet> reply(const Packet& request, std::uint8_t result) const;
  Storage& storage_;
  Config config_;
  Key key_;
  Apply apply_;
  void* context_;
  std::uint64_t version_{};
  std::uint64_t challenge_{};
  int active_slot_ = -1;
  std::uint8_t source_ = 1;
  bool write_closed_{};
  struct SuccessfulApply {
    std::array<std::uint8_t, 72> request;
    Packet reply;
  };
  std::optional<SuccessfulApply> last_successful_apply;
};
}  // namespace aquarium::temp_cfg
