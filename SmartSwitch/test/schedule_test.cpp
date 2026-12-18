#include "../src/schedule.h"
#include <initializer_list>
#include <cassert>
int main(){
  assert(relayCooldownMs(1000,1000)==1000);
  assert(relayCooldownMs(1999,1000)==1);
  assert(relayCooldownMs(2000,1000)==0);
  assert(relayCooldownMs(4294967296ULL+250,4294967296ULL)==750);
  assert(relayCooldownMs(5000,1000)==0);
  assert(relayOutputLevel(true,false)&&!relayOutputLevel(false,false));
  assert(!relayOutputLevel(true,true)&&relayOutputLevel(false,true));
  assert(allowedPin(23)&&allowedPin(32));
  for(int x:{0,2,4,5,6,12,15,16,17,34,39})assert(!allowedPin(x));
  ScheduleEvent on{true,2,360,true}, off{true,2,1080,false};
  assert(matchesSchedule(on,1,360));assert(!matchesSchedule(on,0,360));assert(!matchesSchedule(on,1,361));assert(!overlap(on,off));
  assert(overlap(on,ScheduleEvent{true,2,360,false}));
  assert(!matchesSchedule(ScheduleEvent{false,127,360,true},1,360));
  int64_t t=-1;assert(!advanceMinute(t,100));assert(!advanceMinute(t,100));assert(advanceMinute(t,101));assert(!advanceMinute(t,99));assert(!advanceMinute(t,101));assert(advanceMinute(t,120));
}
