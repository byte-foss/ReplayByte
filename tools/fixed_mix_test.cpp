#include "mediaengine/audio/fixed_mix.h"
#include <cassert>
#include <cstdio>
int main(){
 using namespace ce::audio;
 SourceMeter system,mic;
 const float desktop[]={.4f,.4f,.4f,.4f,.4f,.4f};
 const float voice[]={0,.04f,-.04f,.8f,-.8f,0};
 float out[6]={};
 system.Add(out,desktop,6,6,35);
 mic.Add(out,voice,6,6,250);
 for(int i=0;i<6;i++)assert(std::abs(out[i]-voice[i]*2.5f-.14f)<1e-6);
 assert(system.samples==6 && mic.samples==6 && system.peak==.4f && mic.peak==.8f);
 ClipOutput(out,6);
 float expected[]={.14f,.24f,.04f,1,-1,.14f};
 for(int i=0;i<6;i++)assert(std::abs(out[i]-expected[i])<1e-6);
 float muted[6]={};
 mic.Add(muted,voice,6,6,0);
 system.Add(muted,desktop,6,6,35);
 for(float v:muted)assert(std::abs(v-.14f)<1e-6);
 puts("PASS fixed simultaneous gains, mute, positive/negative overload and immediate recovery");
}
