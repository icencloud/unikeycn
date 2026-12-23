#include <cassert>
#include <cstdio>
#include "../parse.h"
int main(){ assert(ParseTranslation(L"[[[\"A\\n\",\"x\",null],[\"\\u4f60\",\"y\"]],null,\"vi\"]")==L"A\n\x4f60"); puts("parse OK"); }
struct J { J(){ std::wstring r=L"[{\"translations\":[{\"text\":\"\\u4f60\\\"a\"}]}]"; size_t p=r.find(L"\"text\":"); assert(JsonString(r,r.find(L'"',p+7))==L"\x4f60\"a"); puts("azure parse OK"); } } j;
