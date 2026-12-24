#include <cassert>
#include <algorithm>
#include <string>
#include <map>
#include <vector>
#define min(a,b) ((a)<(b)?(a):(b))
#define max(a,b) ((a)>(b)?(a):(b))
#include <cstdio>
#include "../suggest.h"
int main(){ Suggester s; s.Add(L"máy cắt laser",3); s.Add(L"bản vẽ kỹ thuật",3);
 auto h=s.Query(L"gửi ban v"); assert(!h.empty() && h[0].text==L"bản vẽ kỹ thuật" && h[0].replace==5);
 assert(s.Query(L"may c")[0].text==L"máy cắt laser");
 s.Learn(L"báo giá"); s.Learn(L"báo giá"); assert(!s.Query(L"bao g").empty());
 s.Learn(L"abc123"); assert(!s.dict.count(L"abc123")); s.viet=false; s.common={L"quotation"}; s.english={L"quota",L"quotable",L"quotation",L"quote"};
 auto q=s.Query(L"the quo"); assert(q.size()==4 && q[0].text==L"quotation" && q[1].text==L"quota" && q[0].replace==3); puts("suggest OK"); }
