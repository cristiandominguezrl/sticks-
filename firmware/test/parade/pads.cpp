// Compare the real heroPaint output to the app, before power and gamma limits.
#include "parade.h"

#include <cassert>
#include <cstdio>
#include <initializer_list>
using namespace parade;

int main() {
  static_assert(HERO_COUNT == 8, "Check the Live pad mapping");
  const uint32_t start = 0xfffffc00u;
  const uint8_t amber[] = {255,150,40}, pink[] = {255,70,150};
  const uint8_t color[] = {88,108,224}, light[] = {129,144,231};
  float rgb[3*1200];
  for (int hero=0; hero<HERO_COUNT; ++hero) {
    for (int pixels : {17,598,1016,1200}) for (int pos : {1,2,4}) {
      const bool withColor = pixels==598 || pixels==1200;
      const auto& hit = HEROES[hero];
      const int hold = hit.hold ? (pixels==17 ? 12000 : 3000) : 0;
      const int end = hold==12000 ? 15100 : 4500;
      HeroState state;
      heroHit(state,hero,true,start);
      if (hit.hold) {
        for (int t=250; t<=hold; t+=250) heroHit(state,hero,true,start+t);
        heroHit(state,hero,false,start+hold);
      }
      bool seen = false;
      for (int t=-1; t<=end; t+=37) {
        for (int i=0; i<3*pixels; ++i) rgb[i]=.25f;
        const int32_t beat = pos==2 ? t*1024/470 : NO_BEAT;
        heroPaint(state,start+t,pos,4,pixels,withColor?color:amber,withColor?light:pink,rgb,nullptr,beat);
        printf("%s %d %d %d %d %d",hit.id,t,pos-1,pixels,hold,withColor);
        for (int i=0; i<pixels; i+=1+pixels/23) {
          const float* p = rgb + 3*i;
          printf(" %.8g %.8g %.8g",p[0],p[1],p[2]);
          for (int k=0;k<3;++k) {
            assert(p[k]>=0 && p[k]<16);
            if (p[k]!=.25f) seen=true;
          }
        }
        puts("");
      }
      assert(seen);
      assert(!heroTidy(state,start+end,4));
    }
  }
}
