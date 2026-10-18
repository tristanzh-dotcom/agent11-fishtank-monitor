#pragma once
#include <algorithm>
#include <cstdint>
#include <deque>
#include <vector>
struct Datagram {std::vector<std::uint8_t> data;std::uint32_t ip=0x0A000002;unsigned port=49152;};
class WiFiUDP {
 public:
  inline static std::deque<Datagram> input;
  inline static std::vector<Datagram> output;
  inline static unsigned binds=0;
  int begin(unsigned port){if(port!=35116)return 0;++binds;return 1;}
  int parsePacket(){if(available() || input.empty())return 0;packet_=input.front();input.pop_front();cursor_=0;return packet_.data.size();}
  int available()const{return packet_.data.size()-cursor_;}
  int read(std::uint8_t* p,std::size_t n){n=std::min(n,static_cast<std::size_t>(available()));std::copy_n(packet_.data.data()+cursor_,n,p);cursor_+=n;return n;}
  std::uint32_t remoteIP()const{return packet_.ip;}
  unsigned remotePort()const{return packet_.port;}
  int beginPacket(std::uint32_t ip,unsigned port){response_={{},ip,port};return 1;}
  std::size_t write(const std::uint8_t* p,std::size_t n){response_.data.assign(p,p+n);return n;}
  int endPacket(){output.push_back(response_);return 1;}
 private:
  Datagram packet_,response_;std::size_t cursor_{};
};
