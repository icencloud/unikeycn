#pragma once
// Stub để test engine trên Linux
#include <cstring>
#include <cctype>
#include <cstdint>
typedef uint32_t DWORD; typedef uint16_t WORD; typedef unsigned char BYTE; typedef unsigned int UINT;
typedef void *HWND,*HHOOK,*HICON,*HINSTANCE,*HKL; typedef long LRESULT, LPARAM; typedef unsigned long WPARAM;
#define CALLBACK
#define WM_USER 0x400
#define MAKEWORD(a,b) ((WORD)(((BYTE)(a))|((WORD)((BYTE)(b))<<8)))
#define LOBYTE(w) ((BYTE)(w))
#define HIBYTE(w) ((BYTE)((WORD)(w)>>8))
typedef short SHORT; typedef char TCHAR;
#define VK_SHIFT 0x10
#define VK_CAPITAL 0x14
inline SHORT GetKeyState(int){return 0;}
#define max(a,b) ((a)>(b)?(a):(b))
#include <cstdlib>
#define _TEXT(x) x
#define _T(x) x
#define CP_US_ANSI_STUB
inline int WideCharToMultiByte(int,int,const void*,int,char*,int,const void*,void*){return 0;}
