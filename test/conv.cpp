#include <initializer_list>
#include <cstdio>
#include <cstring>
#include "vnconv.h"
int main(){
  const char *src="Đường thép tiếng Việt HÀN";
  for(int cs: {20,40}){ unsigned char a[512],b[512]; int in=strlen(src),n=512;
    int r=VnConvert(1,cs,(BYTE*)src,a,in,n); int in2=n,m=512; int r2=VnConvert(cs,1,a,b,in2,m);
    printf("%d %d %d %.*s\n",cs,r,r2,m,b); }
}
