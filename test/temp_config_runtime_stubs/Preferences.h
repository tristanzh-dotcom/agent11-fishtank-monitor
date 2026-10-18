#pragma once
#include "nvs.h"
#include <cassert>
class Preferences {
 public:
  bool begin(const char* ns,bool readonly){assert(std::string(ns)=="temp_cfg" && !readonly);fake_nvs::exists=true;return true;}
  std::size_t putBytes(const char* key,const void* bytes,std::size_t n){
    ++fake_nvs::writes;
    const auto* p=static_cast<const std::uint8_t*>(bytes);
    fake_nvs::blobs[key]={p,p+n};return fake_nvs::write_error?0:n;
  }
  void end(){}
};
