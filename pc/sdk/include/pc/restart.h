#ifndef PC_RESTART_H
#define PC_RESTART_H

/* The hand-off between the game's programs that MohLoaderGc::LoadModule uses (pc/main/restart.cpp). */

#ifdef __cplusplus
extern "C" {
#endif

/* The size of what the GameCube keeps between programs (Moh3.cpp's g_pPersistent: 0x32204 bytes), rounded up. */
#define PC_RESTART_BLOCK_SIZE 0x34000

void* pcRestartBlock(void);

/* Starts the process again with the block's contents kept. Doesn't return. */
#ifdef __cplusplus
[[noreturn]]
#endif
void pcRestartGame(void);

#ifdef __cplusplus
}
#endif

#endif
