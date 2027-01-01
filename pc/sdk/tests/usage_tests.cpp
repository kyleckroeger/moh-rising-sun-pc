// The count of what the process holds (pc/main/process_usage.cpp), made at every level change.
#include "../../main/process_usage.hpp"

#include "test.hpp"

#include <atomic>
#include <thread>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

// A graphics driver has heaps of its own, which it uses without their lock and destroys as it likes.
TEST(usage, others_heaps_may_change_and_go_meanwhile) {
  std::atomic<bool> stop{false};
  std::vector<std::thread> drivers;
  for (int t = 0; t < 4; ++t) {
    drivers.emplace_back([&stop] {
      while (!stop) {
        HANDLE heap = HeapCreate(HEAP_NO_SERIALIZE, 0, 0);
        void* blocks[64] = {};
        for (int i = 0; i < 512; ++i) {
          void*& block = blocks[i % 64];
          if (block != nullptr) {
            HeapFree(heap, 0, block);
          }
          block = HeapAlloc(heap, 0, 1000u + 997u * static_cast<unsigned>(i % 61));
        }
        HeapDestroy(heap);
      }
    });
  }
  for (int i = 0; i < 300; ++i) {
    pc::processUsage();
  }
  stop = true;
  for (std::thread& t : drivers) {
    t.join();
  }
}

TEST(usage, counts_what_malloc_and_new_hold) {
  const pc::ProcessUsage before = pc::processUsage();
  std::vector<std::vector<char>> held(100, std::vector<char>(10000));
  const pc::ProcessUsage after = pc::processUsage();
  CHECK(after.heapBytes >= before.heapBytes + 1000000);
  CHECK(after.heapBlocks >= before.heapBlocks + 100);
  CHECK(after.heapCommitted > 0);
}
