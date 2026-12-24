#include <string>
#include <cstdio>

#include "keyhook.h"
#include "vietkey.h"
#include "encode.h"
static SharedMem sh; SharedMem *pShMem=&sh; unsigned char KeyState[256];
int main(){
  sh.vietKey=1; sh.options.freeMarking=1; sh.keyMode=UNICODE_CHARSET; sh.inMethod=TELEX_INPUT;
  BuildCodeTable(UNICODE_CHARSET,TELEX_INPUT,&sh.codeTable);
  sh.codeTable.encoding=UNICODE_UCS2; sh.codeTable.singleBackspace=1;
  VietKey k; k.setCodeTable(&sh.codeTable);
  for(const char* in: {"tieengs Vieetj","dduwowngf","Xin chaof banj","dduowngf","truowcs","nguowif","thuowr","quown","dduongwf","DDUOWNGF","tuwjowng","tuwowngj","tuwowjng","tujwowng","TUWJOWNG","nguwfoi","dduwfong","hoaf","toans","muaf","cuar","quys","gias","thuyeenf","khuyur","ddieenj","chuyeenr","hoangf"}){
    std::u32string o; k.clearBuf();
    for(const char*p=in;*p;p++){ k.process(*p); k.fixUO();
      if(k.backs||k.keysPushed){o.resize(o.size()-k.backs); for(int i=0;i<k.keysPushed;i++)o+=k.uniPush[i];}
      else o+=*p; }
    printf("%s => ",in); for(char32_t c:o){ if(c<128)putchar(c); else if(c<0x800){putchar(0xC0|c>>6);putchar(0x80|(c&63));} else {putchar(0xE0|c>>12);putchar(0x80|((c>>6)&63));putchar(0x80|(c&63));}} puts("");
  }
}
