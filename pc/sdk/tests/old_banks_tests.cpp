// The replaced sound banks that stay playable (pc/main/old_banks.cpp), with a stand-in for the sound library.
#include "test.hpp"

#include <pc/old_banks.h>
#include <pc/parity.h>

#include "../../main/old_banks.hpp"

#include <vector>

namespace {
std::vector<int> g_removed;
unsigned int g_parity = 0;
int g_banksThatFit = 100;  // how many kept ones leave room for the next
int g_swaps = 0;

void fresh() {
  pc::rebootOldBanks();
  g_removed.clear();
  g_parity = 0;
  g_banksThatFit = 100;
  g_swaps = 0;
}

int swap(int id, int next) {
  BOOL kept = FALSE;
  ++g_swaps;
  return pcOldBanksSwap(id, 100 + id, next, &kept);
}
}  // namespace

extern "C" int SNDbankremove(int bank) {
  g_removed.push_back(bank);
  return 0;
}
extern "C" void SNDSYS_entercritical(void) {}
extern "C" void SNDSYS_leavecritical(void) {}
int SNDARAM_alloc(int) { return g_swaps - static_cast<int>(g_removed.size()) <= g_banksThatFit ? 32 : 0; }
void SNDARAM_free(unsigned int) {}
extern "C" unsigned int pcParityVsyncs(void) { return g_parity; }

TEST(old_banks, the_latest_stay_and_the_oldest_goes) {
  fresh();
  for (int id = 1; id <= 6; ++id) {
    CHECK(swap(id, id + 1) == -1);
  }
  CHECK(g_removed == std::vector<int>{101});
  CHECK(pcOldBanksLook(0) && pcOldBanksId() == 6);
  CHECK(pcOldBanksLook(4) && pcOldBanksId() == 2);
  CHECK(!pcOldBanksLook(5) && !pcOldBanksLooking());
  pcOldBanksDrop();
  CHECK(g_removed.size() == 6);
  CHECK(!pcOldBanksLook(0));
}

TEST(old_banks, one_that_is_still_here_comes_back) {
  fresh();
  swap(1, 2);
  swap(2, 3);
  CHECK(swap(3, 1) == 101);
  CHECK(g_removed.empty());
  CHECK(pcOldBanksLook(0) && pcOldBanksId() == 3);
  CHECK(pcOldBanksLook(1) && pcOldBanksId() == 2);
  CHECK(!pcOldBanksLook(2));
}

TEST(old_banks, a_header_never_lands_on_a_kept_one) {
  fresh();
  char own = 0;
  std::vector<void*> places;  // where the header of bank 1, 2... is
  CHECK(pcOldBanksMemory(&own) == &own);
  places.push_back(&own);
  for (int id = 1; id <= 20; ++id) {
    swap(id, id + 1);
    void* next = pcOldBanksMemory(&own);
    for (size_t i = places.size() > 5 ? places.size() - 5 : 0; i < places.size(); ++i) {
      CHECK(places[i] != next);
    }
    places.push_back(next);
  }
  // Back to the one before, and on to a new one: both of theirs are in use.
  CHECK(swap(21, 20) == 120);
  swap(20, 30);
  void* next = pcOldBanksMemory(&own);
  CHECK(next != places[19] && next != places[20]);
}

TEST(old_banks, no_room_drops_the_oldest) {
  fresh();
  g_banksThatFit = 2;
  swap(1, 2);
  swap(2, 3);
  CHECK(g_removed.empty());
  swap(3, 4);
  CHECK(g_removed == std::vector<int>{101});
  g_banksThatFit = -100;  // none ever: an end, not a loop
  swap(4, 5);
  CHECK(!pcOldBanksLook(0));
}

TEST(old_banks, only_the_bank_of_the_mask_is_found) {
  fresh();
  swap(8, 9);
  int skipped = 0;
  CHECK(pcOldBanksHandle(0x80, &skipped) == -12);  // not looking
  CHECK(pcOldBanksLook(0));
  CHECK(pcOldBanksHandle(0x80, &skipped) == 108 && skipped == 0);
  CHECK(pcOldBanksHandle(0x185, &skipped) == 108 && skipped == 2);
  CHECK(pcOldBanksHandle(0x40000100, &skipped) == -12 && skipped == 2);
  pcOldBanksLook(-1);
}

TEST(old_banks, a_parity_run_keeps_none) {
  fresh();
  g_parity = 2;
  BOOL kept = TRUE;
  CHECK(pcOldBanksSwap(8, 108, 9, &kept) == -1 && !kept);
  CHECK(!pcOldBanksLook(0));
  char own = 0;
  CHECK(pcOldBanksMemory(&own) == &own);
}
