#include "pearlwire.h"
#include "model.h"
#include <cassert>
#include <cstdio>
#include <vector>
#include <algorithm>

static unsigned bit(const uint8_t* data, size_t k) {
  return (data[k/8] >> (7-k%8)) & 1;
}

int main() {
  using namespace pearlwire;
  std::vector<uint8_t> source(model::MAX_LEDS*3);
  std::vector<uint8_t> result(length(model::MAX_LEDS)+2);
  for (size_t i=0;i<source.size();++i) source[i]=uint8_t(i*47+69);
  const double period=1e9/HZ;
  assert(period>390 && period<430 && period*QUIET*8>=300000);
  assert(!encode(nullptr,1,result.data(),result.size()));
  assert(!encode(source.data(),0,result.data(),result.size()));
  assert(!encode(source.data(),1,nullptr,result.size()));
  assert(!encode(source.data(),SIZE_MAX,result.data(),result.size()));
  assert(length(1200)==10992);
  size_t total=0;
  for (int n=model::MAX_LEDS; n>0; --n) {
    const size_t len=length(n), payload=n*9;
    assert(len%4==0);
    std::fill(result.begin(),result.end(),0xa5);
    uint8_t* buf=result.data()+1;
    assert(!encode(source.data(),n,buf,len-1));
    assert(encode(source.data(),n,buf,len));
    assert(result.front()==0xa5 && result[len+1]==0xa5);
    for(size_t i=0;i<QUIET;++i)assert(buf[i]==0);
    for(size_t i=QUIET+payload;i<len;++i)assert(buf[i]==0);
    for(int i=0;i<3*n*8;i++){
      const size_t start=i*3;
      assert(bit(buf+QUIET,start)==1);
      assert(bit(buf+QUIET,start+1)==bit(source.data(),i));
      assert(bit(buf+QUIET,start+2)==0);
      ++total;
    }
  }
  printf("Passed all 1..%d lengths, %zu bits round-tripped with padding and guard checks.\n",model::MAX_LEDS,total);
}
