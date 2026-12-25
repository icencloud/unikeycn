#include <string>
#include <map>
#include <vector>
#include <algorithm>
#include <cassert>
#include <cstdio>
#define min(a,b) ((a)<(b)?(a):(b))
#define max(a,b) ((a)>(b)?(a):(b))
#include "../suggest.h"
int main(){ Suggester s;
 s.Add(L"báo cáo",3,false); s.Add(L"bản vẽ",2);
 auto h=s.Query(L"ba"); assert(h[0].text==L"bản vẽ" && h[1].text==L"báo cáo");   // từ hay dùng đứng đầu
 s.english={L"banner"}; assert(s.Query(L"ban").size()==1);                        // V: không có từ điển Anh
 s.SetMode(false); h=s.Query(L"ban"); assert(h.size()==1 && h[0].text==L"banner"); // E: không có từ Việt
 s.SetMode(true); assert(s.Query(L"ban")[0].text==L"bản vẽ"); puts("suggest OK"); }
