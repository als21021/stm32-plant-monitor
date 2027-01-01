/*
 * FatFs integer.h 대체 (gcc -include로 먼저 포함)
 * 64비트 PC에서는 unsigned long이 8바이트라 DWORD가 32비트가 아니게 되므로 다시 정의한다
 */
#ifndef _FF_INTEGER
#define _FF_INTEGER

#include <stdint.h>

typedef int       INT;
typedef unsigned  UINT;
typedef uint8_t   BYTE;
typedef int16_t   SHORT;
typedef uint16_t  WORD;
typedef uint16_t  WCHAR;
typedef int32_t   LONG;
typedef uint32_t  DWORD;
typedef uint64_t  QWORD;

#endif
