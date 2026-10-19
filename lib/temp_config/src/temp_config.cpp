#include "temp_config.hpp"
#include <algorithm>
#include <cstring>
#include <limits>
#if defined(ARDUINO)
#include <mbedtls/md.h>
#else
#include <CommonCrypto/CommonHMAC.h>
#endif

namespace aquarium::temp_cfg {
namespace {
void put64(std::uint8_t* out, std::uint64_t n) {
  for (int i = 7; i >= 0; --i) { out[i] = static_cast<std::uint8_t>(n); n >>= 8U; }
}
std::uint64_t get64(const std::uint8_t* in) {
  std::uint64_t n{};
  for (unsigned i = 0; i < 8; ++i) n = (n << 8U) | in[i];
  return n;
}
bool zero(const std::uint8_t* p, std::size_t n) {
  return std::all_of(p, p + n, [](std::uint8_t b) { return b == 0; });
}
bool sign(const std::uint8_t* data, const Key& key, Key& tag) {
#if defined(ARDUINO)
  mbedtls_md_context_t ctx;
  mbedtls_md_init(&ctx);
  const auto* info = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
  const bool ok = info != nullptr && mbedtls_md_setup(&ctx, info, 1) == 0 &&
      mbedtls_md_hmac_starts(&ctx, key.data(), key.size()) == 0 &&
      mbedtls_md_hmac_update(&ctx, data, 72) == 0 &&
      mbedtls_md_hmac_finish(&ctx, tag.data()) == 0;
  mbedtls_md_free(&ctx);
  return ok;
#else
  CCHmac(kCCHmacAlgSHA256, key.data(), key.size(), data, 72, tag.data());
  return true;
#endif
}
bool authenticated(const Packet& p, const Key& key) {
  Key tag{};
  if (!sign(p.data(), key, tag)) return false;
  std::uint8_t diff{};
  for (unsigned i = 0; i < 32; ++i) diff |= tag[i] ^ p[72 + i];
  return diff == 0;
}
void put_tank(std::uint8_t* p, const TankConfig& c) {
  p[0] = c.id; p[1] = c.thresholds.low_critical;
  p[2] = c.thresholds.low_attention; p[3] = c.thresholds.high_attention;
  p[4] = c.thresholds.high_critical;
}
TankConfig get_tank(const std::uint8_t* p) { return {p[0], {p[1],p[2],p[3],p[4]}}; }
bool same(const Config& a, const Config& b) {
  for (unsigned i = 0; i < 4; ++i) {
    std::array<std::uint8_t, 5> x{}, y{};
    put_tank(x.data(), a[i]); put_tank(y.data(), b[i]);
    if (x != y) return false;
  }
  return true;
}
std::uint32_t crc32(const std::uint8_t* p, std::size_t n) {
  std::uint32_t crc = 0xFFFFFFFFU;
  for (std::size_t i = 0; i < n; ++i) {
    crc ^= p[i];
    for (unsigned bit = 0; bit < 8; ++bit)
      crc = (crc >> 1U) ^ ((crc & 1U) ? 0xEDB88320U : 0U);
  }
  return crc ^ 0xFFFFFFFFU;
}
Record encode_record(const Config& config, std::uint64_t version) {
  Record r{};
  std::memcpy(r.data(), "TCS1", 4); r[4] = 1;
  put64(r.data() + 8, version);
  for (unsigned i = 0; i < 4; ++i) put_tank(r.data() + 16 + 5*i, config[i]);
  const auto crc = crc32(r.data(), 36);
  for (unsigned i = 0; i < 4; ++i) r[36+i] = static_cast<std::uint8_t>(crc >> (24-8*i));
  return r;
}
bool decode_record(const Record& r, Config& config, std::uint64_t& version) {
  if (std::memcmp(r.data(), "TCS1", 4) != 0 || r[4] != 1 || !zero(r.data()+5,3)) return false;
  const auto crc = crc32(r.data(),36);
  for (unsigned i = 0; i < 4; ++i)
    if (r[36+i] != static_cast<std::uint8_t>(crc >> (24-8*i))) return false;
  version = get64(r.data()+8);
  for (unsigned i = 0; i < 4; ++i) config[i] = get_tank(r.data()+16+5*i);
  return version != 0 && valid_config(config);
}
}  // namespace

bool valid_config(const Config& config) {
  for (unsigned i = 0; i < 4; ++i)
    if (config[i].id != i+1 || !valid_temperature_thresholds(config[i].thresholds)) return false;
  return true;
}
bool configured_key(const std::uint8_t* key, std::size_t length) {
  return key != nullptr && length == 32 && !zero(key, length);
}
Controller::Controller(Storage& storage, const Config& defaults, const Key& key,
                       Apply apply, void* context)
    : storage_(storage), config_(defaults), key_(key), apply_(apply), context_(context) {}

void Controller::load() {
  Config configs[2]{}; std::uint64_t versions[2]{}; bool valid[2]{};
  bool error = false; bool unknown_read = false;
  for (unsigned i = 0; i < 2; ++i) {
    Record r{}; const auto status = storage_.read(i,r);
    valid[i] = status == ReadStatus::present && decode_record(r,configs[i],versions[i]);
    unknown_read |= status == ReadStatus::error;
    error |= status == ReadStatus::error || (status == ReadStatus::present && !valid[i]);
  }
  const bool conflict = valid[0] && valid[1] && versions[0] == versions[1] && !same(configs[0],configs[1]);
  if ((valid[0] || valid[1]) && !conflict) {
    active_slot_ = !valid[0] || (valid[1] && versions[1] > versions[0]) ? 1 : 0;
    config_ = configs[active_slot_]; version_ = versions[active_slot_];
    source_ = error ? 3 : 2;
  } else {
    source_ = error || conflict ? 4 : 1;
    // A retained high-version conflicting slot could otherwise supersede a
    // newly acknowledged version-1 write on the next boot. Do not guess/erase.
    write_closed_ = conflict || unknown_read;
  }
  if (valid_config(config_) && apply_ != nullptr) apply_(config_, context_);
}
void Controller::set_challenge(std::uint64_t challenge) {
  if (challenge_ == 0 && challenge != 0) challenge_ = challenge;
}
std::optional<Packet> Controller::reply(const Packet& request, std::uint8_t result) const {
  Packet p{};
  std::memcpy(p.data(), "TCF1", 4); p[4]=1;
  p[5] = request[5] == 1 ? 2 : 4; p[6]=1; p[7]=result;
  std::copy_n(request.data()+8,8,p.data()+8);
  put64(p.data()+16,challenge_); put64(p.data()+24,version_);
  if (result == 0) {
    p[32]=4; p[33]=source_;
    for (unsigned i = 0; i < 4; ++i) put_tank(p.data()+40+8*i,config_[i]);
  }
  Key tag{};
  if (!sign(p.data(),key_,tag)) return std::nullopt;
  std::copy(tag.begin(),tag.end(),p.begin()+72);
  return p;
}
std::optional<Packet> Controller::handle(const Packet& p) {
  if (challenge_ == 0 || !configured_key(key_.data(),key_.size()) ||
      std::memcmp(p.data(),"TCF1",4) != 0 || p[4] != 1 || get64(p.data()+8) == 0 ||
      !authenticated(p,key_)) return std::nullopt;
  if (p[5] == 2 || p[5] == 4) return std::nullopt;
  if (p[6] != 1 || (p[5] != 1 && p[5] != 3)) return reply(p,4);
  if (p[7] != 0 || p[33] != 0 || !zero(p.data()+34,6)) return reply(p,1);
  if (p[5] == 1) {
    if (!zero(p.data()+16,17) || !zero(p.data()+40,32)) return reply(p,1);
    return reply(p,0);
  }
  if (p[32] != 4) return reply(p,1);
  for (unsigned i = 0; i < 4; ++i) if (!zero(p.data()+45+8*i,3)) return reply(p,1);
  if (get64(p.data()+16) != challenge_) return reply(p,2);
  if (last_successful_apply && get64(p.data()+8) == get64(last_successful_apply->request.data()+8)) {
    if (std::equal(p.begin(),p.begin()+72,last_successful_apply->request.begin()))
      return last_successful_apply->reply;
    return reply(p,1);
  }
  if (get64(p.data()+24) != version_) return reply(p,2);
  Config next{};
  for (unsigned i = 0; i < 4; ++i) next[i] = get_tank(p.data()+40+8*i);
  if (!valid_config(next)) return reply(p,1);
  if (write_closed_) return reply(p,3);
  if (!same(next,config_)) {
    if (version_ == std::numeric_limits<std::uint64_t>::max()) return reply(p,2);
    const auto record = encode_record(next,version_+1);
    const unsigned slot = active_slot_ == 0 ? 1 : 0;
    Record check{}; Config checked{}; std::uint64_t checked_version{};
    if (!storage_.write(slot,record) || storage_.read(slot,check) != ReadStatus::present ||
        check != record || !decode_record(check,checked,checked_version)) {
      write_closed_ = true; source_ = active_slot_ < 0 ? 4 : 3;
      return reply(p,3);
    }
    // All validation and fallible storage work precede the single serial apply.
    if (apply_ != nullptr) apply_(next,context_);
    config_ = next; ++version_; active_slot_ = static_cast<int>(slot); source_ = 2;
  }
  auto response = reply(p,0);
  if (response) {
    SuccessfulApply cached{};
    std::copy_n(p.begin(),72,cached.request.begin()); cached.reply = *response;
    last_successful_apply = cached;
  }
  return response;
}
}  // namespace aquarium::temp_cfg
