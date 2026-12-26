#include "fixed_stack.hpp"

#include <cstdio>
#include <cstdlib>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace pc {

namespace {

constexpr size_t kSize = 8u << 20;  // as the fiber's own (inplace_restart.cpp)
constexpr DWORD kAllocation = 0x1478;  // the thread block's DeallocationStack

bool g_use = false;
bool g_on = false;
NT_TIB g_own{};
DWORD64 g_ownAllocation = 0;

void setBounds(void* base, void* limit, DWORD64 allocation) {
  auto* tib = reinterpret_cast<NT_TIB*>(NtCurrentTeb());
  tib->StackBase = base;
  tib->StackLimit = limit;
  __writegsqword(kAllocation, allocation);
}

}  // namespace

void useFixedStack() { g_use = true; }

void callOnFixedStack(void (*run)()) {
  if (!g_use) {
    run();
    return;
  }
  // All of it is new, and so zero, each time the game starts. The caller's stack isn't this one, so it can go.
  auto* const at = reinterpret_cast<unsigned char*>(static_cast<uintptr_t>(kFixedStackHigh) << 32);
  VirtualFree(at, 0, MEM_RELEASE);
  if (VirtualAlloc(at, kSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE) != at) {
    std::fprintf(stderr, "can't get the fixed stack (error %lu)\n", GetLastError());
    std::exit(1);
  }
  g_own = *reinterpret_cast<NT_TIB*>(NtCurrentTeb());
  g_ownAllocation = __readgsqword(kAllocation);
  setBounds(at + kSize, at, reinterpret_cast<uintptr_t>(at));
  g_on = true;
  unsigned char* top = at + kSize - 64;  // 16-byte aligned, with the callee's 32 bytes of home space above it
  __asm__ volatile(
      "movq %%rsp, %%rbx\n\t"
      "movq %[top], %%rsp\n\t"
      "callq *%[run]\n\t"
      "movq %%rbx, %%rsp\n\t"
      : [top] "+r"(top), [run] "+r"(run)
      :
      : "rbx", "rax", "rcx", "rdx", "r8", "r9", "r10", "r11", "xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5", "cc",
        "memory");
  leaveFixedStack();
}

void leaveFixedStack() {
  if (g_on) {
    g_on = false;
    setBounds(g_own.StackBase, g_own.StackLimit, g_ownAllocation);
  }
}

}  // namespace pc
