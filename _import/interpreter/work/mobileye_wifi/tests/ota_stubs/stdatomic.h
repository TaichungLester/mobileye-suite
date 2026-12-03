#pragma once
#include <stdbool.h>
// Single-thread test replacement only; firmware uses ESP-IDF C11 atomics.
typedef bool atomic_bool;
#define atomic_load(p) (*(p))
#define atomic_store(p,v) (*(p)=(v))
static inline bool test_atomic_exchange(bool *p,bool v) {bool old=*p;*p=v;return old;}
#define atomic_exchange(p,v) test_atomic_exchange((p),(v))
