#ifndef _TYPES_H_
#define _TYPES_H_

/* FPDoom port: fixed-width types (the original used unsigned long for
 * uint32, which is 64-bit on 64-bit hosts). */
#include <stdint.h>

typedef uint8_t  uint8;
typedef uint16_t uint16;
typedef uint32_t uint32;

typedef int8_t   int8;
typedef int16_t  int16;
typedef int32_t  int32;

/* Uppercase variants are defined in osd_cpu.h */

#endif /* _TYPES_H_ */
