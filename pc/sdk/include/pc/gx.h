#ifndef PC_GX_H
#define PC_GX_H

/* PC-only additions to GX (pc/sdk/gx). Game code reaches them through
 * pc/game_prelude.h. */

#include <dolphin/gx.h>
#include <dolphin/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/* GXCopyDisp, with a hook that runs before the copy: the copy may clear the
 * EFB, so this is the last point at which a whole frame can be captured. */
typedef void (*PCGXCopyHook)(void);
PCGXCopyHook pcGXSetCopyHook(PCGXCopyHook hook);
void pcGXCopyDisp(void* dest, GXBool clear);

/* GXDrawDone, which on the GameCube puts the thread to sleep until the graphics
 * chip's interrupt: Aurora's blocks the host thread with the whole game on it, for
 * as long as a shader takes to compile, and the sound runs dry. Aurora only takes
 * commands for it inside a frame: the platform says when one is open. */
void pcGXDrawDone(void);
void pcGXSetFrameOpen(BOOL open);

/* The write-gather pipe pointed at memory instead of the graphics FIFO. On the
 * GameCube that streams whole cache lines to RAM; here pcWGPipe's writes go to
 * the address, big-endian, as the hardware's would. */
void GXRedirectWriteGatherPipe(void* ptr);
void GXRestoreWriteGatherPipe(void);

/* What pcWGPipe's members call: one write of 1, 2 or 4 bytes to the pipe. */
void pcGXPipeWrite(u32 value, u32 size);

#ifdef __cplusplus
}
#endif

#endif
