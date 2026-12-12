/* Minimum de support C++ sans libstdc++ : new/delete au-dessus de malloc/free. */
#include <stdlib.h>
#include <stddef.h>
void *operator new(size_t n) { return malloc(n ? n : 1); }
void *operator new[](size_t n) { return malloc(n ? n : 1); }
void operator delete(void *p) { free(p); }
void operator delete[](void *p) { free(p); }
extern "C" void __cxa_pure_virtual(void) { for (;;) {} }
