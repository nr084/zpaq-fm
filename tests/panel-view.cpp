#include "panel_view.h"
#include <cassert>
#include <iostream>
int main(){
 using namespace zfm;
 for(auto i : {0ULL,1023ULL,1024ULL,1048576ULL,1073741824ULL,1099511627776ULL,~0ULL}) std::cout<<spaceAmount(i,false)<<" ";
 assert(spaceAmount(1024,false)=="1 KB");
 assert(spaceAmount(1048576,false)=="1 MB");
 assert(spaceAmount(1073741824ULL,false)=="1 GB");
 assert(spaceAmount(1099511627776ULL,false)=="1 TB");
 assert(spaceAmount(1234567890,false)=="1.15 GB");
 PanelView v;
 size_t cursor=12;
 v.wheel(cursor,80,24,2);assert(v.top==6 && cursor==12);
 v.wheel(cursor,80,24,31);assert(v.top==56 && cursor==56);
 v.wheel(cursor,80,24,-31);assert(v.top==0 && cursor==23);
 cursor=0;
 v.wheel(cursor,0,24,1);assert(!v.top && !cursor);
 v.wheel(cursor,3,24,1);assert(!v.top && !cursor);
 for(size_t n=1;n<130;++n)for(size_t rows=1;rows<60;++rows)for(size_t cur=0;cur<n;++cur){
   auto top=v.scroll(cur,n,rows);
   assert(top<=cur && cur-top<rows);
   for(size_t pos=top;pos<n && pos<top+rows;++pos)assert(v.scroll(pos,n,rows)==top);
 }
 assert(v.scroll(0,0,10)==0);
}
