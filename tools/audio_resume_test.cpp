#include "mediaengine/audio/audio_sync/resume_cursor.h"
#include "mediaengine/audio/audio_sync/source_silence_policy.h"
#include <cassert>
#include <cstdio>
int main() {
 using namespace ce::audio;
 for(int rate:{44100,48000}){
  const int64_t exported=rate*6;
  for(int ms:{10,384,3400,5500}){
   auto previous=exported-rate*ms/1000;
   auto cursor=ResolveSourceTimelineWriteCursor(previous,exported);
   auto adjust=[&](int64_t packet){
    return ComputeStartupAwarePacketTimelineAdjustment(packet,cursor,rate/1000,rate*150/1000,rate/250,rate/200,false);
   };
   assert(adjust(exported+cursor-previous).gapSamples==exported-previous);
   for(int lead:{0,rate/100,-rate/200}){
    auto start=exported+lead;
    auto shift=ResumeOffset(previous,cursor,start);
    auto a=adjust(start+shift);
    assert(a.gapSamples==(lead>0?lead:0) && a.overlapSamples==0);
   }
   assert(ResumeOffset(previous,cursor,previous-1)==cursor-previous);
  }
  int64_t offset=0;
  for(int i=1;i<=100;i++){
   int64_t edge=int64_t(rate)*i;
   offset+=ResumeOffset(edge-rate/2,edge,edge+offset);
  }
  assert(offset==0);
 }
 puts("PASS 44.1/48 kHz: 10, 384, 3400, 5500 ms gaps, early/late packets and 100 resumes");
}
