#ifndef COMPAT_STDSTRING_H
#define COMPAT_STDSTRING_H
static inline int string_is_empty(const char *s) { return !s || !*s; }
#endif
