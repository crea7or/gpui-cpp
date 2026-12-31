#pragma once
// Include in exactly one translation unit of a standalone cost probe.
#include <cstdlib>
#include <malloc.h>
#include <new>
struct Counts {
  size_t calls{}, bytes{};
};
thread_local Counts* counter;
static void record(size_t n) {
  if (counter) {
    ++counter->calls;
    counter->bytes += n;
  }
}
void* operator new(size_t n) {
  record(n);
  if (auto p = std::malloc(n ? n : 1))
    return p;
  throw std::bad_alloc();
}
void* operator new[](size_t n) {
  return ::operator new(n);
}
void operator delete(void* p) noexcept {
  std::free(p);
}
void operator delete[](void* p) noexcept {
  std::free(p);
}
void operator delete(void* p, size_t) noexcept {
  std::free(p);
}
void operator delete[](void* p, size_t) noexcept {
  std::free(p);
}
void* operator new(size_t n, std::align_val_t a) {
  record(n);
  if (auto p = _aligned_malloc(n ? n : 1, size_t(a)))
    return p;
  throw std::bad_alloc();
}
void* operator new[](size_t n, std::align_val_t a) {
  return ::operator new(n, a);
}
void operator delete(void* p, std::align_val_t) noexcept {
  _aligned_free(p);
}
void operator delete[](void* p, std::align_val_t) noexcept {
  _aligned_free(p);
}
void operator delete(void* p, size_t, std::align_val_t) noexcept {
  _aligned_free(p);
}
void operator delete[](void* p, size_t, std::align_val_t) noexcept {
  _aligned_free(p);
}
