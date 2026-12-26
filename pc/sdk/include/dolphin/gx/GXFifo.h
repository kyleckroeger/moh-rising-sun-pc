/* Aurora's header relies on <dolphin/gx.h> having included the structs; the game includes it alone. */
#ifndef PC_GX_GXFIFO_H
#define PC_GX_GXFIFO_H
#include <dolphin/types.h>
#include <dolphin/gx/GXStruct.h>
#include_next <dolphin/gx/GXFifo.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Not in Aurora (pc/sdk/gx/gx.cpp). There is no hardware FIFO to stop, so it is never called. */
typedef void (*GXBreakPtCallback)(void);
GXBreakPtCallback GXSetBreakPtCallback(GXBreakPtCallback cb);
#ifdef __cplusplus
}
#endif
#endif
