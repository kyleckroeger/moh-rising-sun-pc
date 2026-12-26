// The Game Boy Advance link (the SDK's GBA library). No GBA is ever connected: every call answers "not ready", as on a
// GameCube with nothing but controllers in its ports.

#include <dolphin/types.h>

namespace {
constexpr s32 kNotReady = 1;  // GBA_NOT_READY
}

extern "C" {

void GBAInit(void) {}
s32 GBAGetStatus(s32, u8*) { return kNotReady; }
s32 GBAReset(s32, u8*) { return kNotReady; }
s32 GBARead(s32, u8*, u8*) { return kNotReady; }
s32 GBAWrite(s32, u8*, u8*) { return kNotReady; }
s32 GBAJoyBoot(s32, s32, s32, u8*, s32, u8*) { return kNotReady; }

}  // extern "C"
