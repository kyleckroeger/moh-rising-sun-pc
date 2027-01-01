#ifndef PC_PARITY_H
#define PC_PARITY_H

/* A parity run (--parity FILE): the port plays the script of pc/parity/parity_trace.cpp under the same conditions as
 * the original does in Dolphin (pc/parity/original_probe.cpp, tools/original.py), and writes the same trace to FILE.
 * Otherwise every hook leaves the game as it is. */

#include <dolphin/types.h>

#ifdef __cplusplus
extern "C" {
#endif

struct PADStatus;

/* From iPAD_update: TRUE if the script filled the controllers' status for this update. */
BOOL pcParityPad(struct PADStatus *pads);
/* From CScreenEAGL::Wait: how many retraces every update lasts, or 0 for as many as pass. */
unsigned int pcParityVsyncs(void);
/* From MathFunSRandom: the seed to use for the game's. */
unsigned int pcParitySeed(unsigned int seed);

/* From rand: with --parity-draws, prints who calls it. */
void pcParityDraw(void);
/* With --parity-draws, from BSOpCodeFunc_BIFNCALL: a function a script calls (its CRC, the object, its thread's
 * state), and what is on the stack after it. */
BOOL pcParityDraws(void);
/* With --parity-bot: a function a script calls, before it does. */
void pcParityScript(unsigned int crc, const int *args, int count);
void pcParityCall(int crc, int object, int state);
void pcParityValue(int value);
/* The same for the sounds looked for: the name's CRC and the sound zone. */
void pcParitySound(unsigned int crc, int zone);

/* One of the game's fixed pools has run out, which the game never says: the log names it, once a run. */
void pcPoolEmpty(const char *pool);

/* --parity-difficulty: the level's, or 0 to leave it. */
int pcParityDifficulty(void);

/* What the trace asks of either side; ParityPad is its once-an-update call. */
unsigned int ParityRandom(void);
void ParityPrint(const char *line);
int ParityEvery(void);
int ParityLength(void);
int ParityGoto(int update, float *place);
int ParityBot(int step, float *command);
void ParityScript(unsigned int crc, const int *args, int count);
const void *ParityPointer(int slot);
void ParityPad(struct PADStatus *pads);

#ifdef __cplusplus
}
#endif

#endif
