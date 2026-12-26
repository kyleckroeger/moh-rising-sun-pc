/* Aurora's header relies on <dolphin/gx.h> having included the structs; the game includes it alone. */
#ifndef PC_GX_GXPIXEL_H
#define PC_GX_GXPIXEL_H
#include <dolphin/types.h>
#include <dolphin/gx/GXStruct.h>
#include_next <dolphin/gx/GXPixel.h>
#ifdef __cplusplus
extern "C"
#endif
/* Not in Aurora (pc/sdk/gx/gx.cpp). */
void GXInitFogAdjTable(GXFogAdjTable* table, u16 width, const f32 projmtx[4][4]);
#endif
