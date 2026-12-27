#include "updatepearl.h"
#include "model.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <vector>

static int frames;
static float maxDemand=0;
static float check(const std::vector<float>& rgb,int n) {
  float sum=0,peak=0;
  for (float value:rgb) {
    assert(std::isfinite(value) && value>=0 && value<=1);
    sum+=value*value;
    peak=std::max(peak,value);
  }
  const float ma=n+120+sum*20;
  maxDemand=std::max(maxDemand,ma);
  // This check concerns the renderer's raw estimate, before the production limiter.
  assert(ma<=model::supplyFor(n)+0.1f);
  ++frames;
  return peak;
}
static void run(int n, uint32_t base) {
  using namespace pearl;
  Transfer s;
  Motion m;
  std::vector<float> rgb(n*3);
  assert(!m.draw(s,base,n,rgb.data()));
  s.start();
  float held=-1;
  for(uint32_t t=0;t<12000;++t) {
    if(t==70) s.accept(.04f);
    if(t==1130) s.accept(.42f); // very large burst
    if(t==2400) s.accept(.15f); // stale callback
    if(t==4300) s.accept(.57f);
    if(t>4900 && t%37==0) s.accept(.57f+(t-4900)/11300.0f);
    if(t==10500) s.accept(1);
    if(t==11300) s.accept(1.5f);
    float was=m.head;
    if(!m.draw(s,base+t,n,rgb.data())) continue;
    assert(m.head>=was && m.head<=s.target && m.head<=1);
    assert(m.head-was<=0.03401f && !m.finishing);
    if(t>3100 && t<4200) {
      if(held<0) held=m.head;
      assert(held==m.head && held==.42f);
    }
    check(rgb,n);
  }
  assert(m.head==1 && !m.finishing); // receiving every byte alone is insufficient
  s.complete(base+12000);
  bool mint=false;
  uint32_t blackAt=0;
  for(uint32_t t=12000;t<13500;++t){
    if(!m.draw(s,base+t,n,rgb.data())) continue;
    float top=check(rgb,n);
    if(t==12000) assert(top>0);
    if(n>=100 && t==12500){
      int g=0;
      for(int i=0;i<n;++i) if(rgb[3*i+1]>rgb[3*g+1])g=i;
      mint=(g>n/3 && g<2*n/3 && rgb[3*g+1]>rgb[3*g]);
    }
    if(m.dark){assert(top==0 && blackAt==0);blackAt=t-12000;}
  }
  assert(blackAt>=830 && blackAt<880 && (n<100 || mint));
  s.start();
  assert(m.draw(s,base+13600,n,rgb.data()) && m.head==0 && !m.dark);
  s.accept(.97f);
  assert(m.draw(s,base+14000,n,rgb.data()) && m.head<=.03401f);
  s.cancel();
  s.complete(base+14100);
  assert(!m.draw(s,base+14200,n,rgb.data()) && s.phase==Transfer::IDLE);
  s.start(); s.accept(1); s.complete(base+15000);
  assert(m.draw(s,base+15020,n,rgb.data()) && m.finishing);
  assert(m.draw(s,base+15910,n,rgb.data()) && m.dark && check(rgb,n)==0);
}
int main() {
  for(int n:{1,389,396,400,402,403,597,598,600,601,1008,1016,1200}) {
    maxDemand=0;
    run(n,0);
    run(n,UINT32_MAX-500);
    run(n,UINT32_MAX-12300);
    printf("%4d LEDs   peak modeled %.0f mA\n",n,maxDemand);
  }
  for (int n=1;n<=model::MAX_LEDS;++n) {
    pearl::Transfer s;
    s.start();
    std::vector<float> rgb(n*3);
    // Sample all lengths from floor to tip at the brightest part of a breath.
    for (int step=0;step<=24;++step) {
      pearl::Motion m;
      m.draw(s,0,n,rgb.data());
      m.head=s.target=step/24.0f;
      assert(m.draw(s,1309,n,rgb.data()));
      check(rgb,n);
    }
  }
  printf("%d status frames verified, including pauses, bursts, retries, completion, failure and clock rollover.\n",frames);
}
