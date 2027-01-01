// The original's side of the parity trace (parity_trace.cpp): the functions tools/original.py puts in place of the
// original's, by name. Built by the original's compiler, never by the port.
#include "profile.h"
#include <map>
#include "LoopScreen.h"
#include "SoldierObject.h"
#include "SoundManager.h"
#include "EAPad.h"
#include "EAGLRenderContext.h"
#include <dolphin/vi.h>
#include <stdlib.h>
#include <reent.h>

extern "C" {
void OSReport(const char *, ...);
void ParityPad(PADStatus *);
}
extern unsigned int g_WaitFrameNum;
extern volatile int g_bSwap;
extern int g_beginEndNestLevel;
extern bool g_bMathFunRandomSeeded;
extern char *__OSArenaLo;
extern char ProbeEnd[]; // the end of this probe's memory, from the linker

// Newlib's pointer to its state, which its header puts in the small data that this file can't reach.
extern struct _reent *Newlib[] __asm__("_impure_ptr");
extern "C" unsigned int ParityRandom(void) { return Newlib[0]->_new._reent._rand_next; }
extern "C" void ParityPrint(const char *line) { OSReport("%s", line); }
extern "C" int ParityEvery(void) { return PARITY_EVERY; }
extern "C" int ParityLength(void) { return PARITY_LENGTH; }
extern "C" int ParityTour(void) { return PARITY_TOUR; }
extern "C" int ParityGoto(int update, float *place) {
    static const float places[][6] = {{-1.0f}, PARITY_GOTO}; // an update, x, y, z, yaw, pitch
    int count = sizeof(places) / sizeof(places[0]);
    for (int i = 1; i < count; ++i)
        if ((int)places[i][0] == update)
            for (int k = 0; k < 5; ++k) place[k] = places[i][k + 1];
    return count > 1;
}

extern "C" int ParityBot(int step, float *command) {
#if PARITY_BOT
    static const float commands[][6] = {
#include "bot.inc"
    };
    if (step >= (int)(sizeof(commands) / sizeof(commands[0]))) return 0;
    for (int k = 0; k < 6; ++k) command[k] = commands[step][k];
    return 1;
#else
    return 0;
#endif
}

// replaces: OSSetArenaLo
extern "C" void OSSetArenaLo(char *low) { __OSArenaLo = low < ProbeEnd ? ProbeEnd : low; }

#if PARITY_MATHS
// The maths library's results on arguments of every size, for tests/newlib_math_tests.cpp.
#include <math.h>
static int g_argument = 0x2003;
static double Argument(double limit) {
    g_argument = g_argument * 1103515245 + 12345;
    int scale = (unsigned int)g_argument >> 29; // some small ones
    g_argument = g_argument * 1103515245 + 12345;
    return g_argument / 2147483648.0 * limit / (1 << scale * 2);
}
static double Positive(double limit) { double x = Argument(limit); return x < 0 ? -x : x; }
static unsigned int Word(float x) { return *(unsigned int *)&x; }
static unsigned int High(double x) { return ((unsigned int *)&x)[0]; }
static unsigned int Low(double x) { return ((unsigned int *)&x)[1]; }
#define F1(f, x) { float a = x; OSReport("NM " #f " %08x = %08x\n", Word(a), Word(f(a))); }
#define F2(f, x, y) { float a = x, b = y; OSReport("NM " #f " %08x %08x = %08x\n", Word(a), Word(b), Word(f(a, b))); }
#define D1(f, x) { double a = x, r = f(a); OSReport("NM " #f " %08x%08x = %08x%08x\n", High(a), Low(a), High(r), Low(r)); }
#define D2(f, x, y) { double a = x, b = y, r = f(a, b); \
    OSReport("NM " #f " %08x%08x %08x%08x = %08x%08x\n", High(a), Low(a), High(b), Low(b), High(r), Low(r)); }
static void Maths() {
    for (int i = 0; i < 150; ++i) {
        double turn = i % 3 ? 4.0 : 3000.0;
        F1(sinf, Argument(turn)) F1(cosf, Argument(turn)) F1(tanf, Argument(turn))
        F1(asinf, Argument(1.0)) F1(acosf, Argument(1.0)) F1(atanf, Argument(50.0)) F1(floorf, Argument(5000.0))
        F2(atan2f, Argument(100.0), Argument(100.0)) F2(fmodf, Argument(1000.0), Positive(10.0))
        F2(powf, Positive(20.0), Argument(8.0))
        D1(sin, Argument(turn)) D1(cos, Argument(turn)) D1(tan, Argument(turn))
        D1(asin, Argument(1.0)) D1(acos, Argument(1.0)) D1(atan, Argument(50.0)) D1(floor, Argument(5000.0))
        D1(ceil, Argument(5000.0)) D1(exp, Argument(20.0)) D1(log, Positive(5000.0)) D1(log10, Positive(5000.0))
        D2(atan2, Argument(100.0), Argument(100.0)) D2(fmod, Argument(1000.0), Positive(10.0))
        D2(pow, Positive(20.0), Argument(8.0))
    }
    OSReport("PT END\n");
}
#endif

// replaces: MathFunSRandom__FUi
void MathFunSRandom(unsigned int) {
#if PARITY_MATHS
    static bool done = false;
    if (!done) Maths();
    done = true;
#endif
    srand(0x1234);
    g_bMathFunRandomSeeded = true;
}

// Mouths stay shut: how far a voice has played depends on the disc's and the sound's timing, and a mouth's animation
// takes random numbers.
// replaces: SetLipsynchBlendWeight__14CSoldierObjectf
void CSoldierObject::SetLipsynchBlendWeight(float) { lipsyncBlendWeight = 0.0f; }

// Sounds are there while another bank loads: how long that takes is the disc's matter, and a sound that isn't there
// takes fewer random numbers.
// replaces: GetBankHandle__7BankManR14SoundEntryBank
int BankMan::GetBankHandle(SoundEntryBank &entry) {
    for (int i = 1; i <= 32; i++) {
        if (entry.bankMask & (1 << (i - 1))) {
            if (banks[i] != -12) return banks[i];
            entry.field_dc++;
        }
    }
    return -12;
}

// replaces: iPAD_update__Fv
void iPAD_update() { ParityPad(gPadStatus); }

// replaces: Wait__11CScreenEAGL
// Every update is PARITY_VSYNCS retraces long, whatever the CPU's work took.
int CScreenEAGL::Wait() {
    static unsigned int frame = 0;
    unsigned int passed = VIGetRetraceCount() - g_WaitFrameNum;
    if (passed > PARITY_VSYNCS) OSReport("SLIP %u %u\n", frame, passed);
    ++frame;
    while (VIGetRetraceCount() - g_WaitFrameNum < PARITY_VSYNCS) {}
    if (g_bSwap) {
        m_sFrameNum = VIGetRetraceCount();
        context->EndFrame();
        --g_beginEndNestLevel;
        context->BeginFrame();
        ++g_beginEndNestLevel;
    }
    g_WaitFrameNum = m_sFrameNum;
    return PARITY_VSYNCS;
}

// The match for a multiplayer level, as the port's --match sets it up (Moh3.cpp, PCSetUpMatch).
#if PARITY_MATCH
#include "GameSettings.h"
static void SetUpMatch(int map) {
    static const int want[] = {PARITY_MATCH_LIST}; // teams, friendly fire, weapons, minutes, kills, bots, character, skins
    SCoreGameSettings *settings = g_GameSettings.profile;
    SMPSetup &match = settings->mpSetup;
    match.flags |= 0x40000000;
    if (want[0]) match.flags |= 0x01000000;
    else match.flags &= ~0x01000000;
    if (want[1]) match.flags |= 0x80000000;
    else match.flags &= 0x7fffffff;
    match.mission = 2;
    match.weaponSet = want[2];
    match.map = map;
    match.playerCount = 1;
    match.timeLimit = want[3];
    match.scoreLimit = want[4];
    match.bots = want[5];
    match.players[0].bodyIndex = want[6] % 15;
    match.players[0].restartIndex = want[6] >= 15;
    for (int slot = 0; slot < 8; ++slot) {
        settings->botSlots[slot].human = slot == 0;
        settings->botSlots[slot].skin = slot == 0 ? 0 : slot > match.bots ? -1 : want[6 + slot];
    }
}
// calls: InitCORE__Fv Init__13CGameSettings
extern "C" void InitThenMatch(CGameSettings *settings) {
    settings->Init();
    settings->SetCurrentMissionAndLevel(2, PARITY_MAP);
    SetUpMatch(PARITY_MAP);
}
// calls: main SetCurrentMissionAndLevel__13CGameSettingsUiUi
extern "C" void LevelThenMatch(CGameSettings *settings, unsigned int mission, unsigned int level) {
    settings->SetCurrentMissionAndLevel(mission, level);
    SetUpMatch(level);
}
#endif

#if PARITY_BOT
#include "ScriptBuiltins.h"
#include "ScriptRuntime.h"
extern int *g_piIP;
extern int *g_piStackTop;
extern void *g_pObj;
extern "C" void ParityScript(unsigned int, const int *, int);
extern "C" const void *ParityPointer(int slot) { return (const void *)slot; }
// replaces-if-bot: BSOpCodeFunc_BIFNCALL__Fv
void BSOpCodeFunc_BIFNCALL() {
    g_iCurrentBIFIndex = (short)(*g_piIP >> 16);
    int count = g_pBuiltInFunctions[g_iCurrentBIFIndex].argumentCount;
    ParityScript(g_pBuiltInFunctions[g_iCurrentBIFIndex].crc, g_piStackTop - (count - 1), count);
    g_pBuiltInFunctions[g_iCurrentBIFIndex].function(&g_piStackTop, g_pObj);
    ++g_piIP;
}
#else
extern "C" const void *ParityPointer(int) { return 0; }
#endif
#if PARITY_DRAWS && !PARITY_BOT
#include "ScriptBuiltins.h"
#include "ScriptRuntime.h"
extern int *g_piIP;
extern int *g_piStackTop;
extern void *g_pObj;
extern BSMachineThread_struct *g_pbmtThread;

// What the scripts call: the function's CRC, the object, its thread's state, and what is on the stack after it.
// replaces-if-draws: BSOpCodeFunc_BIFNCALL__Fv
void BSOpCodeFunc_BIFNCALL() {
    g_iCurrentBIFIndex = (short)(*g_piIP >> 16);
    int crc = g_pBuiltInFunctions[g_iCurrentBIFIndex].crc;
    BSObject *object = (BSObject *)g_pObj;
    OSReport("PT 0 C %08x %d %d\n", crc, object ? object->queueIdentity : -1, g_pbmtThread->stateId);
    g_pBuiltInFunctions[g_iCurrentBIFIndex].function(&g_piStackTop, g_pObj);
    OSReport("PT 0 V %08x\n", *g_piStackTop);
    ++g_piIP;
}

// The sounds looked for.
// replaces-if-draws: SearchForAlias__9cSoundManUi
int cSoundMan::SearchForAlias(unsigned int crc) {
    OSReport("PT 0 N %08x zone=%d\n", crc, soundZone);
    short low = 0, high = rowCount - 1;
    while (low <= high) {
        short middle = (low + high) / 2;
        if (aliases[middle].crc == crc) return middle;
        if (aliases[middle].crc > crc) high = middle - 1;
        else low = middle + 1;
    }
    return -1;
}

// Who draws random numbers: a line with the return addresses of each call.
// replaces-if-draws: rand
extern "C" int rand(void) {
    unsigned int **frame;
    __asm__("mr %0,1" : "=r"(frame));
    unsigned int at[6];
    for (int i = 0; i < 6; ++i) {
        frame = (unsigned int **)*frame;
        at[i] = frame ? (unsigned int)frame[1] : 0;
        if (!frame) for (; i < 6; ++i) at[i] = 0;
    }
    OSReport("PT 0 R %08x %08x %08x %08x %08x %08x\n", at[0], at[1], at[2], at[3], at[4], at[5]);
    unsigned int &next = Newlib[0]->_new._reent._rand_next;
    next = next * 1103515245 + 12345;
    return next & 0x7fffffff;
}
#endif
