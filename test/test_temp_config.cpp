#include "temp_config.hpp"
#include <CommonCrypto/CommonHMAC.h>
#include <zlib.h>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <limits>
using namespace aquarium::temp_cfg;
const Key key = [] { Key k{}; k.fill(0xA5); return k; }(); // Synthetic only.
Config defaults{{{1,{45,47,55,57}},{2,{41,45,55,57}},
                 {3,{45,47,55,57}},{4,{45,47,55,57}}}};
void put64(std::uint8_t* p,std::uint64_t n) { for(int i=7;i>=0;--i){p[i]=n;n>>=8;} }
std::uint64_t get64(const std::uint8_t* p){std::uint64_t n=0;for(int i=0;i<8;++i)n=(n<<8)|p[i];return n;}
void sign(Packet& p) { CCHmac(kCCHmacAlgSHA256,key.data(),key.size(),p.data(),72,p.data()+72); }
Packet request(unsigned op, std::uint64_t id, std::uint64_t base=0, const Config& c=defaults) {
  Packet p{}; std::memcpy(p.data(),"TCF1",4);p[4]=1;p[5]=op;p[6]=1;
  put64(p.data()+8,id);
  if(op==3){put64(p.data()+16,123);put64(p.data()+24,base);p[32]=4;
    for(unsigned i=0;i<4;++i){const auto& t=c[i];auto* q=p.data()+40+8*i;
      q[0]=t.id;q[1]=t.thresholds.low_critical;q[2]=t.thresholds.low_attention;
      q[3]=t.thresholds.high_attention;q[4]=t.thresholds.high_critical;}}
  sign(p);return p;
}
// Independent record encoder: system zlib CRC, not the production encoder.
Record record(const Config& c,std::uint64_t version){
  Record r{};std::memcpy(r.data(),"TCS1",4);r[4]=1;put64(r.data()+8,version);
  for(unsigned i=0;i<4;++i){auto* q=r.data()+16+5*i;const auto& t=c[i];
    q[0]=t.id;q[1]=t.thresholds.low_critical;q[2]=t.thresholds.low_attention;
    q[3]=t.thresholds.high_attention;q[4]=t.thresholds.high_critical;}
  auto crc=crc32(0,r.data(),36);for(int i=39;i>=36;--i){r[i]=crc;crc>>=8;}return r;
}
struct MemoryStore : Storage {
  std::array<Record,2> slots{};
  std::array<ReadStatus,2> states{ReadStatus::missing,ReadStatus::missing};
  unsigned writes=0; bool fail_write=false, fail_readback=false; int last=-1;
  ReadStatus read(unsigned slot,Record& out) override {
    if(fail_readback && static_cast<int>(slot)==last) return ReadStatus::error;
    out=slots[slot];return states[slot];
  }
  bool write(unsigned slot,const Record& r) override {
    ++writes;slots[slot]=r;states[slot]=ReadStatus::present;last=slot;
    return !fail_write; // Can persist yet return failure, as on a lost acknowledgement.
  }
};
struct Applied {Config c{}; unsigned calls=0;};
void apply(const Config& c,void* ctx){auto& a=*static_cast<Applied*>(ctx);a.c=c;++a.calls;}
Packet expect(Controller& c,const Packet& req,unsigned result){
  auto reply=c.handle(req);assert(reply);assert((*reply)[7]==result);
  assert((*reply)[6]==1 && get64(reply->data()+8)==get64(req.data()+8));
  std::array<std::uint8_t,32> tag{};
  CCHmac(kCCHmacAlgSHA256,key.data(),key.size(),reply->data(),72,tag.data());
  assert(std::memcmp(tag.data(),reply->data()+72,32)==0);
  if(result){assert((*reply)[32]==0 && (*reply)[33]==0);for(unsigned i=40;i<72;++i)assert((*reply)[i]==0);}
  return *reply;
}
int main(){
  MemoryStore store;Applied a; Controller c(store,defaults,key,apply,&a);c.load();c.set_challenge(123);
  auto initial=expect(c,request(1,1),0);assert(initial[33]==1 && store.writes==0);
  assert(initial[41]==45 && initial[49]==41 && get64(initial.data()+24)==0);
  Config changed=defaults;changed[0].thresholds={45,47,57,59};
  auto p=request(3,100,0,changed);auto success=expect(c,p,0);
  assert(get64(success.data()+24)==1 && store.writes==1 && a.calls==2);
  assert(store.slots[0]==record(changed,1));
  for(unsigned i=0;i<5;++i)expect(c,request(1,101+i),0);
  assert(expect(c,p,0)==success && store.writes==1 && a.calls==2);
  auto altered=p;altered[43]=58;sign(altered);expect(c,altered,1);
  auto bad=p;bad[50]^=1;assert(!c.handle(bad));
  bad=request(1,10);bad[6]=2;sign(bad);expect(c,bad,4);
  bad=request(5,11);expect(c,bad,4);
  bad=request(2,12);assert(!c.handle(bad));bad=request(4,13);assert(!c.handle(bad));
  for(unsigned pos: {7U,33U,34U,39U,40U}){bad=request(1,14);bad[pos]=1;sign(bad);expect(c,bad,1);}
  assert(expect(c,p,0)==success); // Errors and reads must leave Apply cache intact.
  bad=request(3,16,1,changed);put64(bad.data()+16,99);sign(bad);expect(c,bad,2);
  expect(c,request(3,17,0,changed),2);
  expect(c,request(3,18,1,changed),0);assert(store.writes==1 && a.calls==2);
  expect(c,p,2); // A new successful same-value Apply replaces the cache.
  for(unsigned tank=0;tank<4;++tank){
    for(auto t: {aquarium::TemperatureThresholds{39,47,55,57}, {45,47,55,65}, {47,47,55,57}, {45,56,55,57}}){
      auto invalid=changed;invalid[tank].thresholds=t;expect(c,request(3,20,1,invalid),1);}
  }
  for(unsigned pos: {32U,40U,48U,55U,71U}){bad=request(3,22,1,changed);bad[pos]=0xFF;sign(bad);expect(c,bad,1);}
  assert(store.writes==1 && a.calls==2);
  // A later version alternates slots; reboot loads the newest valid record.
  auto changed2=changed;changed2[1].thresholds={40,44,56,60};
  expect(c,request(3,30,1,changed2),0);assert(store.slots[1]==record(changed2,2));
  Applied b;Controller reboot(store,defaults,key,apply,&b);reboot.load();reboot.set_challenge(456);
  assert(reboot.version()==2 && b.c[1].thresholds.low_attention==44);
  expect(reboot,request(3,31,2,changed2),2); // Old boot challenge.
  store.slots[1][36]^=1;Controller fallback(store,defaults,key,apply,&b);fallback.load();
  assert(fallback.version()==1 && fallback.source()==3);
  store.slots[0][4]=2;Controller damaged(store,defaults,key,apply,&b);damaged.load();
  assert(damaged.version()==0 && damaged.source()==4);
  // Equal-version conflict falls back, equal copies choose a deterministic slot.
  store.slots={record(changed,8),record(changed2,8)};
  Controller conflict(store,defaults,key,apply,&b);conflict.load();assert(conflict.source()==4 && conflict.version()==0);
  conflict.set_challenge(123);
  const auto writes_before_conflict=store.writes;
  expect(conflict,request(3,39,0,changed2),3);
  assert(store.writes==writes_before_conflict); // Do not leave a higher old slot behind a confirmed v1.
  Controller still_conflicted(store,defaults,key,apply,&b);still_conflicted.load();
  assert(still_conflicted.source()==4 && still_conflicted.version()==0);
  store.slots[1]=store.slots[0];Controller equal(store,defaults,key,apply,&b);equal.load();equal.set_challenge(123);
  expect(equal,request(3,40,8,changed2),0);assert(store.slots[0]==record(changed,8) && store.slots[1]==record(changed2,9));
  // Write uncertainty locks future writes but keeps current runtime and successful replay.
  for(bool readback: {false,true}){
    MemoryStore fs;Applied f;Controller failing(fs,defaults,key,apply,&f);failing.load();failing.set_challenge(123);
    auto first=request(3,50,0,changed);auto ok=expect(failing,first,0);
    fs.fail_write=!readback;fs.fail_readback=readback;
    expect(failing,request(3,51,1,changed2),3);
    assert(failing.version()==1 && failing.source()==3 && f.calls==2 && fs.writes==2);
    expect(failing,request(3,52,1,changed),3);assert(fs.writes==2);
    assert(expect(failing,first,0)==ok);
    assert(expect(failing,request(1,53),0)[33]==3);
    fs.fail_write=false;fs.fail_readback=false;
    Controller recovered(fs,defaults,key,apply,&f);recovered.load();assert(recovered.version()==2);
  }
  MemoryStore max;max.states[0]=ReadStatus::present;max.slots[0]=record(changed,std::numeric_limits<std::uint64_t>::max());
  Controller full(max,defaults,key,apply,&b);full.load();full.set_challenge(123);
  expect(full,request(3,60,full.version(),changed),0);
  expect(full,request(3,61,full.version(),defaults),2);assert(max.writes==0);
  for(auto status: {ReadStatus::error,ReadStatus::missing}){
    MemoryStore no;no.states[0]=status;Controller empty(no,defaults,key,apply,&b);empty.load();
    assert(empty.source()==(status==ReadStatus::error?4:1) && no.writes==0);
  }
  // Unknown reads must not create a version-1 write beside an unseen old version.
  for (bool both_errors : {false, true}) {
    MemoryStore unknown; Applied ua;
    unknown.slots = {record(changed,10),record(changed,9)};
    unknown.states = {ReadStatus::error,both_errors ? ReadStatus::error : ReadStatus::missing};
    Controller uncertain(unknown,defaults,key,apply,&ua); uncertain.load(); uncertain.set_challenge(123);
    assert(uncertain.source()==4 && uncertain.version()==0);
    const auto before = unknown.slots;
    unknown.states = {ReadStatus::present,ReadStatus::present};
    expect(uncertain,request(3,200,0,changed),3);
    assert(unknown.writes==0 && unknown.slots==before);
    Controller recovered(unknown,defaults,key,apply,&ua); recovered.load(); recovered.set_challenge(123);
    assert(recovered.version()==10);
    expect(recovered,request(3,201,10,defaults),0);
    assert(recovered.version()==11 && unknown.writes==1);
  }
  // An available trusted fallback is enough to establish the next version.
  {
    MemoryStore fallback_store; Applied fa;
    fallback_store.slots[0]=record(changed,8);
    fallback_store.states={ReadStatus::present,ReadStatus::error};
    Controller trusted(fallback_store,defaults,key,apply,&fa); trusted.load(); trusted.set_challenge(123);
    expect(trusted,request(3,202,8,defaults),0); assert(trusted.version()==9);
  }
  // Empty and fully read-but-corrupt stores keep their existing initialization behavior.
  for (bool corrupt : {false,true}) {
    MemoryStore fresh; Applied fa;
    if(corrupt) fresh.states={ReadStatus::present,ReadStatus::present};
    Controller initialized(fresh,defaults,key,apply,&fa); initialized.load(); initialized.set_challenge(123);
    expect(initialized,request(3,203,0,changed),0); assert(initialized.version()==1 && fresh.writes==1);
  }
  Key zero{};Controller disabled(store,defaults,zero,apply,&b);disabled.load();disabled.set_challenge(123);
  assert(!disabled.handle(request(1,70)));
  MemoryStore v5;v5.states[0]=ReadStatus::present;v5.slots[0]=record(defaults,5);
  Controller at5(v5,defaults,key,apply,&b);at5.load();at5.set_challenge(123);
  auto apply5=request(3,100,5,changed);auto confirmed6=expect(at5,apply5,0);
  expect(at5,request(1,101),0);
  assert(expect(at5,apply5,0)==confirmed6 && confirmed6[31]==6 && v5.writes==1);
  // CRC-valid but semantically invalid stored records may not reach runtime.
  for(unsigned kind=0;kind<4;++kind){
    MemoryStore invalid;auto cfg=defaults;std::uint64_t version=1;
    if(kind==0)cfg[1].id=1;
    if(kind==1)cfg[0].thresholds.low_critical=39;
    if(kind==2)cfg[0].thresholds.high_critical=65;
    if(kind==3)version=0;
    invalid.states[0]=ReadStatus::present;invalid.slots[0]=record(cfg,version);
    Controller ignored(invalid,defaults,key,apply,&b);ignored.load();
    assert(ignored.version()==0 && ignored.source()==4);
  }
  std::puts("PASS protocol, independent HMAC/CRC, replay, versions, dual-slot recovery and uncertain-write latch");
}
