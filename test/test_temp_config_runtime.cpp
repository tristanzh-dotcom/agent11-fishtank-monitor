#include "temp_config_runtime.hpp"
#include <CommonCrypto/CommonHMAC.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <esp_random.h>
#include <nvs.h>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
using namespace aquarium::temp_cfg;
const Key key=[] {Key k{};k.fill(0xA5);return k;}();
const Config defaults{{{1,{45,47,55,57}},{2,{41,45,55,57}}, {3,{45,47,55,57}},{4,{45,47,55,57}}}};
unsigned applied=0;Config active{};
void apply(const Config& c,void*){++applied;active=c;}
void sign(Packet& p){CCHmac(kCCHmacAlgSHA256,key.data(),32,p.data(),72,p.data()+72);}
Packet read(){Packet p{};std::memcpy(p.data(),"TCF1",4);p[4]=1;p[5]=1;p[6]=1;p[15]=1;sign(p);return p;}
void queue(const Packet& p){WiFiUDP::input.push_back({{p.begin(),p.end()},0x0A000007,53219});}
int main(int argc,char** argv){
  assert(argc==2);std::string scenario=argv[1];
  WiFi.connection=0;
  begin(defaults,apply,nullptr,key.data(),key.size());
  assert(applied==1 && fake_nvs::writes==0 && rng_calls==0 && WiFiUDP::binds==0);
  tick(0);assert(rng_calls==0 && WiFiUDP::binds==0);
  WiFi.connection=WL_CONNECTED;
  if(scenario=="zero_rng"){
    rng_zero=true;tick(1);tick(2);assert(rng_calls==3 && WiFiUDP::binds==0);
  }else if(scenario=="missing_key"){
    for(std::size_t length: {0U,31U,33U}){begin(defaults,apply,nullptr,key.data(),length);tick(1);}
    Key zero{};begin(defaults,apply,nullptr,zero.data(),32);tick(1);
    begin(defaults,apply,nullptr,nullptr,32);tick(1);
    assert(rng_calls==0 && WiFiUDP::binds==0);
  }else{
    tick(1);assert(rng_calls==1 && WiFiUDP::binds==1);
    WiFiUDP::input.push_back({std::vector<std::uint8_t>(500,0xFF),0x0A000007,53219});
    for(unsigned i=0;i<6;++i)queue(read());
    tick(2);assert(WiFiUDP::output.size()==3 && WiFiUDP::input.size()==3);
    tick(3);assert(WiFiUDP::output.size()==6);
    const auto response=WiFiUDP::output.back();
    assert(response.ip==0x0A000007 && response.port==53219 && response.data.size()==104);
    assert(response.data[7]==0 && response.data[33]==1);
    for(unsigned i=16;i<24;++i)assert(response.data[i]==0x5A);
    WiFi.connection=0;tick(4);WiFi.connection=WL_CONNECTED;tick(5);assert(rng_calls==1);
    Packet p=read();p[5]=3;p[15]=2;p[32]=4;
    std::copy_n(response.data.data()+16,8,p.data()+16);
    for(unsigned i=0;i<4;++i){auto* q=p.data()+40+8*i;const auto& t=defaults[i];
      q[0]=t.id;q[1]=t.thresholds.low_critical;q[2]=t.thresholds.low_attention;q[3]=57;q[4]=59;}
    sign(p);queue(p);tick(6);
    assert(fake_nvs::writes==1 && applied==2 && active[3].thresholds.high_attention==57);
    assert(WiFiUDP::output.back().data[7]==0 && WiFiUDP::output.back().data[31]==1);
    queue(read());tick(7);queue(p);tick(8);assert(fake_nvs::writes==1 && applied==2);
    // Corrupt signature, role mismatch, incoming response: no untrusted reply loop.
    auto bad=read();bad[72]^=1;queue(bad);bad=read();bad[6]=2;sign(bad);queue(bad);
    bad=read();bad[5]=2;sign(bad);queue(bad);auto before=WiFiUDP::output.size();tick(9);
    assert(WiFiUDP::output.size()==before+1 && WiFiUDP::output.back().data[7]==4);
    auto failed=p;failed[15]=3;failed[31]=1;failed[43]=58;sign(failed);
    fake_nvs::write_error=true;queue(failed);tick(9);
    assert(WiFiUDP::output.back().data[7]==3 && fake_nvs::writes==2 && applied==2);
    failed[15]=4;sign(failed);queue(failed);tick(9);
    assert(WiFiUDP::output.back().data[7]==3 && fake_nvs::writes==2);
    // A persisted-but-unacknowledged new slot can be selected on a later boot.
    fake_nvs::write_error=false;
    // Production adapter distinguishes absent namespace, corrupt-size slot, and I/O error.
    begin(defaults,apply,nullptr,key.data(),32);tick(10);queue(read());tick(11);
    assert(WiFiUDP::output.back().data[31]==2 && WiFiUDP::output.back().data[33]==2);
    fake_nvs::blobs["slot_1"].pop_back();begin(defaults,apply,nullptr,key.data(),32);tick(12);queue(read());tick(13);
    assert(WiFiUDP::output.back().data[31]==1 && WiFiUDP::output.back().data[33]==3);
    fake_nvs::read_error=true;begin(defaults,apply,nullptr,key.data(),32);tick(14);queue(read());tick(15);
    assert(WiFiUDP::output.back().data[33]==4 && fake_nvs::writes==2);
  }
  std::puts(("PASS real runtime adapter: "+scenario).c_str());
}
