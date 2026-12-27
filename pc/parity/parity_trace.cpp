// The parity trace: one source that the original's compiler builds into the original game (tools/original.py, for
// Dolphin) and that the port builds too (--parity), so that both play the same script from the moment the player has
// control and print the same state of the game, through the same names at each compiler's own offsets.
//
// Every update after that moment ("PT 0") the pad follows script(). Before it, A is pressed now and then, for the
// movies and messages of the way in, which take other times on both sides. At PT 0 the random generator is seeded.
//   PT u S  the random generator, the update's length, the scene's and the AI's counts, the sound banks there are
//   PT u P  the player: position, velocity, yaw, pitch, health, flags, weapon, rounds in it and in reserve
//   PT u A  each AI object in the list's order: its state and position
// A float is printed as its IEEE bits. tools/original.py compares two traces.
#include "profile.h"
#include <map>
#include "GameSettings.h"
#include "PlayerObject.h"
#include "CAIObject.h"
#include "Scene.h"
#include "EAPad.h"
#include "SoundManager.h"

extern "C" {
int sprintf(char *, const char *, ...);
void srand(unsigned int);
unsigned int ParityRandom(void);     // the generator's state
void ParityPrint(const char *line);
int ParityEvery(void);               // updates from one record to the next
int ParityLength(void);              // the updates to play
void ParityPad(PADStatus *pads);
}
extern float g_frameDel;

static int s_update = -1;
static unsigned int s_before = 0;

static unsigned int Bits(float value) {
    union { float f; unsigned int u; } both;
    both.f = value;
    return both.u;
}

// One of the script's rounds is 300 updates (10 s): walk, turn, fire, reload, strafe, jump, crouch, aim, melee, back.
static void Script(unsigned int update, PADStatus &pad) {
    unsigned int round = update / 300, at = update % 300;
    int side = round & 1 ? -1 : 1;
    if (at >= 10 && at < 70) pad.stickY = 100;
    if (at >= 50 && at < 70) pad.substickX = 60 * side;
    if (at >= 75 && at < 95) { pad.triggerRight = 255; pad.button |= PAD_TRIGGER_R; }
    if (at >= 100 && at < 104) pad.button |= PAD_BUTTON_A;
    if (at >= 130 && at < 160) pad.stickX = 100 * side;
    if (at >= 165 && at < 169) pad.button |= PAD_BUTTON_Y;
    if (at >= 185 && at < 189) pad.button |= PAD_BUTTON_B;
    if (at >= 200 && at < 235) { pad.triggerLeft = 255; pad.button |= PAD_TRIGGER_L; }
    if (at >= 205 && at < 215) pad.substickY = 40;
    if (at >= 215 && at < 225) pad.substickY = -40;
    if (at >= 220 && at < 226) { pad.triggerRight = 255; pad.button |= PAD_TRIGGER_R; }
    if (at >= 240 && at < 244) pad.button |= PAD_BUTTON_B;
    if (at >= 250 && at < 254) pad.button |= PAD_BUTTON_LEFT;
    if (at >= 260 && at < 290) { pad.stickY = -80; pad.stickX = 60 * side; }
}

static void Record(unsigned int u) {
    char line[256];
    CPlayerObject *p = g_pPlayers[0];
    int count = 0;
    CAIObject *ai;
    for (ai = CAIObject::GetGlobalListStart(); ai; ai = ai->nextGlobal) ++count;
    unsigned int banks = 0;
    int b;
    for (b = 1; b <= 32; ++b)
        if (g_SoundMan.GetBankManager().banks[b] != -12) banks |= 1u << (b - 1);
    sprintf(line, "PT %u S rand=%08x del=%08x nodes=%d static=%d ai=%d banks=%08x\n", u, ParityRandom(), Bits(g_frameDel),
            g_scene.nodeCount, g_scene.staticObjectCount, count, banks);
    ParityPrint(line);
    if (p) {
        sprintf(line, "PT %u P pos=%08x,%08x,%08x vel=%08x,%08x,%08x yaw=%08x pitch=%08x hp=%08x path=%08x clip=%d left=%d\n", u,
                Bits(p->position.x), Bits(p->position.y), Bits(p->position.z), Bits(p->velocity.x), Bits(p->velocity.y),
                Bits(p->velocity.z), Bits(p->yaw), Bits(p->pitch), Bits(p->GetHitpoints()), (unsigned int)p->pathBits.climbing << 1 | (unsigned int)p->pathBits.crouched,
                p->currentWeapon ? p->GetCurrentWeaponClipAmoCount() : -1, p->currentWeapon ? p->GetCurrentWeaponReserveAmoCount() : -1);
        ParityPrint(line);
    }
    int i = 0;
    for (ai = CAIObject::GetGlobalListStart(); ai; ai = ai->nextGlobal, ++i) {
        CVector3 at(0.0f, 0.0f, 0.0f);
        if (ai->sceneNode) ai->sceneNode->GetPosition(at);
        sprintf(line, "PT %u A %d state=%d pos=%08x,%08x,%08x\n", u, i, (int)ai->highLevelState, Bits(at.x), Bits(at.y), Bits(at.z));
        ParityPrint(line);
    }
}

// From iPAD_update, once an update: fills the pads, and prints the state as the update finds it.
void ParityPad(PADStatus *pads) {
    PADStatus &pad = pads[0];
    int i;
    for (i = 0; i < 4; ++i) {
        pads[i].button = 0;
        pads[i].stickX = pads[i].stickY = pads[i].substickX = pads[i].substickY = 0;
        pads[i].triggerLeft = pads[i].triggerRight = pads[i].analogA = pads[i].analogB = 0;
        pads[i].err = i ? -1 : 0;
    }
    if (s_update < 0) {
        if (!g_GameFlow.unknown_0 || g_GameFlow.levelIsShell || !g_pPlayers[0]) {
            if (++s_before % 40 < 4) pad.button = PAD_BUTTON_A;
            return;
        }
        ParityPrint("PT 0 B\n");
        srand(0x1234);
    }
    ++s_update;
    if (s_update > ParityLength()) return;
    if (s_update == ParityLength()) {
        ParityPrint("PT END\n");
        return;
    }
    if (s_update % ParityEvery() == 0) Record(s_update);
    Script(s_update, pad);
    if (pad.button & PAD_BUTTON_A) pad.analogA = 255;
    if (pad.button & PAD_BUTTON_B) pad.analogB = 255;
}
