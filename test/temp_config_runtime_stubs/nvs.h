#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>
using nvs_handle_t = unsigned;
using esp_err_t = int;
constexpr int ESP_OK=0, ESP_ERR_NVS_NOT_FOUND=1, ESP_FAIL=2, NVS_READONLY=0;
namespace fake_nvs {
inline std::map<std::string,std::vector<std::uint8_t>> blobs;
inline bool exists=false, read_error=false, write_error=false, short_read=false;
inline unsigned writes=0;
}
inline int nvs_open(const char* ns,int,nvs_handle_t* h){
  if(std::string(ns)!="temp_cfg" || fake_nvs::read_error)return ESP_FAIL;
  if(!fake_nvs::exists)return ESP_ERR_NVS_NOT_FOUND;
  *h=1;return ESP_OK;
}
inline void nvs_close(nvs_handle_t){}
inline int nvs_get_blob(nvs_handle_t,const char* key,void* out,std::size_t* n){
  auto it=fake_nvs::blobs.find(key);if(it==fake_nvs::blobs.end())return ESP_ERR_NVS_NOT_FOUND;
  if(out && *n>=it->second.size())std::memcpy(out,it->second.data(),it->second.size());
  *n=it->second.size();if(out && fake_nvs::short_read)--*n;return ESP_OK;
}
