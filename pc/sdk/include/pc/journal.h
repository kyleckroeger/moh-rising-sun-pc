#ifndef PC_JOURNAL_H
#define PC_JOURNAL_H

/* PC-only: the journal (pc/main/journal.cpp): a few lines a minute in the log about the levels played and the sounds
 * that start, stop or can't be played, for bug reports. Each begins with "journal" and the time played since the
 * level's start. What it remembers is the host's, not the game's. */

#include <dolphin/types.h>

#ifdef __cplusplus
extern "C" {
#endif

__attribute__((format(printf, 1, 2))) void pcJournal(const char* format, ...);

/* A level starts (the time begins again), and one of its updates is over. */
void pcJournalLevel(void);
void pcJournalUpdate(void);

/* The sounds that play from a stream (SoundEntryStream: ambience and speech), by the schedule's event number: one has
 * started in a slot; how it does at each update (ms of its request left); it is over; the game drops them all; and the
 * game has paused them or let them go on. */
void pcJournalStreamStart(u32 event, u32 alias, int slot, f32 volume);
void pcJournalStreamNow(u32 event, int left, f32 volume, BOOL fadingOut);
void pcJournalStreamEnd(u32 event);
void pcJournalStreamsDropped(void);
void pcJournalStreamsPaused(BOOL paused);

/* A sound that can't be played, and why; for each sound and number (the bank that is in, the
 * error) at most one line a minute. */
void pcJournalRefused(u32 alias, const char* why, int number);
/* One that plays from a bank that has been replaced (pc/old_banks.h); as often. */
void pcJournalOldBank(u32 alias, int bank, int current);

#ifdef __cplusplus
}
#endif

#endif
