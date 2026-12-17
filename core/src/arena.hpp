// One bump allocator for the whole core.
//
// The engine allocates a few large buffers per render and frees them all together, so a bump
// pointer with marks is all it needs: allocation is a pointer increment, nothing fragments, and
// the browser side resets to a mark before each new render. In WebAssembly the arena is the
// module's linear memory above __heap_base, grown a page at a time; natively it is one large
// reservation, so the same code runs in the unit tests.
#pragma once

namespace ss {

using size_t_ = unsigned long;

#if defined(__wasm__)
extern "C" unsigned char __heap_base;
struct Arena {
  size_t_ top = 0;
  size_t_ base() { return (size_t_)&__heap_base; }
  bool ensure(size_t_ end) {
    size_t_ have = __builtin_wasm_memory_size(0) * 65536ul;
    if (end <= have) return true;
    size_t_ pages = (end - have + 65535ul) / 65536ul;
    return __builtin_wasm_memory_grow(0, pages) != (size_t_)-1;
  }
};
#else
extern "C" void* malloc(unsigned long);
struct Arena {
  size_t_ top = 0;
  unsigned char* block = nullptr;
  static constexpr size_t_ kReserve = 3ul << 30;  // virtual reservation; pages commit on touch
  size_t_ base() {
    if (!block) block = (unsigned char*)malloc(kReserve);
    return (size_t_)block;
  }
  bool ensure(size_t_ end) { return end - base() <= kReserve; }
};
#endif

inline Arena& arena() {
  static Arena a;
  return a;
}

// Returns zeroed, 16-byte aligned memory, or nullptr when the memory cannot grow.
inline void* alloc_bytes(size_t_ n) {
  Arena& a = arena();
  if (a.top == 0) a.top = (a.base() + 15ul) & ~15ul;
  size_t_ start = (a.top + 15ul) & ~15ul;
  size_t_ end = start + n;
  if (!a.ensure(end)) return nullptr;
  a.top = end;
  __builtin_memset((void*)start, 0, n);
  return (void*)start;
}

template <class T>
inline T* alloc(size_t_ count) {
  return (T*)alloc_bytes(count * sizeof(T));
}

inline size_t_ mark() {
  Arena& a = arena();
  if (a.top == 0) a.top = (a.base() + 15ul) & ~15ul;
  return a.top;
}
inline void release(size_t_ m) { arena().top = m; }

}  // namespace ss
