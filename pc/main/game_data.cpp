// The game's variables that no source file of the decomp defines: it keeps them
// in GameCube assembly (extern/decomp/src/data) or only declares them. Types and
// names are the game's; initial values are the original executable's, which
// research_notes/check_game_data.py compares.
//
// Built with the game's compiler flags (tools/game_flags.py), so that these are
// among the game's globals (.gdata and .gbss). Everything here is initialised at
// compile time: the game's constructors may use any of it.

#include <array>
#include <map>
#include <vector>

#include <dolphin/os.h>
#include <dolphin/os/OSAlarm.h>
#include <dolphin/pad.h>
#include <pc/si.h>

#include "AnimShape.h"
#include "CAIStatus.h"
#include "CharacterPool.h"
#include "CharacterTask.h"
#include "EACore.h"
#include "EAGLAnim/AnimCore.h"
#include "EAGLAnim/MemoryPoolManager.h"
#include "EAGLAnim/RawPoseMath.h"
#include "EAGLFont.h"
#include "EAGLLoading.h"
#include "EAGLMaterial.h"
#include "EAGLTransform.h"
#include "EAPad.h"
#include "FETypeNode.h"
#include "FontDriver.h"
#include "GameSettings.h"
#include "MemClass.h"
#include "PackageHandlers.h"
#include "PathTrack.h"
#include "SNDGlobals.h"
#include "SNDMixer.h"
#include "Screen.h"
#include "Shell.h"
#include "SndMicroTalk.h"
#include "TARExtension.h"

#include "original_data.hpp"

// --- Artwork, read from the player's disc (original_data.hpp) -----------------

namespace EAGLInternal {
alignas(32) unsigned char failed_shape[16464];
}
// src/eagl_loading/EAGLLoader.cpp's own copy of the same picture.
extern unsigned char failed_shape[16464];
alignas(32) unsigned char failed_shape[16464];

extern "C" char FONTstandfile[7408];
alignas(32) char FONTstandfile[7408];

extern char g_sIconData[2048], g_sBannerData[6144];
alignas(32) char g_sIconData[2048];
alignas(32) char g_sBannerData[6144];

namespace pc {
const OriginalData originalData[kOriginalDataCount] = {
    {"failed_shape", 0x802c7fc0, sizeof(::failed_shape), ::failed_shape},
    {"failed_shape", 0x802ce360, sizeof(EAGLInternal::failed_shape), EAGLInternal::failed_shape},
    {"FONTstandfile", 0x802d3360, sizeof(FONTstandfile), FONTstandfile},
    {"g_sIconData", 0x802c5d94, sizeof(g_sIconData), g_sIconData},
    {"g_sBannerData", 0x802c6594, sizeof(g_sBannerData), g_sBannerData},
};
}  // namespace pc

// --- The debugging host's files (SN's file server) ----------------------------

// In the original each is a branch to one routine, which the debugger replaces.
// Without a debugger that prints this and returns -1.
namespace {
int fileServerUnavailable() {
  OSReport("File server function not available in non debug mode\n");
  return -1;
}
}  // namespace

extern "C" {
void PCinit() { fileServerUnavailable(); }
int PCopen(const char*, int, int) { return fileServerUnavailable(); }
int PCcreat(const char*, int) { return fileServerUnavailable(); }
int PCclose(int) { return fileServerUnavailable(); }
int PClseek(int, int, int) { return fileServerUnavailable(); }
int PCread(int, void*, int) { return fileServerUnavailable(); }
int PCwrite(int, void*, int) { return fileServerUnavailable(); }
}

// --- EA's libraries: start-up, memory, timers, controllers, files -------------

// src/ea/cpudetect.cpp's.
struct CPUInfo {
  unsigned long long clock;
  char name[16];
};
extern CPUInfo cpuinfo;
CPUInfo cpuinfo;

extern int debugexit;
int debugexit;

extern "C" {
extern void (*REALabortmessage)(const char*, ...);
extern char* REALabortfilename;
extern int REALabortlinenum;
void (*REALabortmessage)(const char*, ...) = SYSTEM_abortmessage;
char* REALabortfilename;
int REALabortlinenum;
}

MEMCLASS* memclass[64];
int mb_default;
int (*MEM_allocfailcallback)(const char* name, int size, int flags);

extern int g_numSmallPools, g_maxSmallSize;
int g_numSmallPools = 5;
int g_maxSmallSize = 64;

extern OSAlarm Alarm;
extern char bIsAlarmInited, bIsTimerInited;
extern int tickval;
OSAlarm Alarm;
char bIsAlarmInited;
char bIsTimerInited;
int TIMERhz;
int tickval;
extern "C" {
extern volatile int ticks, libticks, vblticks;
extern void (*tmrsub[8])(void);
extern void (*vbltmrsub[8])(void);
volatile int ticks;
volatile int libticks;
volatile int vblticks;
void (*tmrsub[8])(void);
void (*vbltmrsub[8])(void);
}

extern OSThread* g_thMain;
OSThread* g_thMain;

extern volatile PADStatus vgPadStatus[4];
extern int giPADStarted;
extern PADSamplingCallback OldCallBack;
PADStatus gPadStatus[4];
volatile PADStatus vgPadStatus[4];
int giPADStarted;
PADSamplingCallback OldCallBack;

// src/ea/hlafile.cpp's.
struct REQUESTSTRUCTtag;
struct REQUESTQUEUE {
  REQUESTSTRUCTtag* head;
  REQUESTSTRUCTtag* tail;
};
extern int numrequests;
extern REQUESTQUEUE freequeue;
// The original has two of these, one for hlafile.cpp and one for stream.cpp.
int numrequests;
REQUESTQUEUE freequeue;

// src/ea/printstr.cpp's.
struct PrintChannel {
  const char* name;
  unsigned int enabled : 1;
  unsigned int group : 1;
  unsigned int flags : 30 = 0;
};
extern PrintChannel PRINTchannellist[64];
extern int PRINTinitialized;
PrintChannel PRINTchannellist[64] = {
    {"all", 1, 1},      {"real", 0, 1},   {"alert", 1, 1}, {"general", 0, 1}, {"memory", 0, 1}, {"connection", 0, 1},
    {"graphics", 0, 1}, {"file", 0, 1},   {"input", 0, 1}, {"system", 0, 1},  {"3d", 0, 1},     {"font", 0, 1},
    {"codec", 0, 1},    {"math", 0, 1},   {"eagl", 0, 1},  {"capture", 0, 1},
};
int PRINTinitialized;

// --- Fonts, shapes and EAGL ---------------------------------------------------

extern FONTDRIVER FONTnulldriver;
extern FONT* FONTstand;
FONTDRIVER* FONTcurrentdriver = &FONTnulldriver;
FONTDRIVEREXT FONTcurrentdriverext;
FONT* FONTstand;

extern "C" void* (*SHAPE_memallocalign)(const char*, int, int, int, int);
void* (*SHAPE_memallocalign)(const char*, int, int, int, int) = MEM_allocalign;

extern const char* SHAPE_SYMBOLPREFIX;
const char* SHAPE_SYMBOLPREFIX = "shape_";

// Bits per pixel by shape type.
extern "C" unsigned char shapetypetobpp[128];
unsigned char shapetypetobpp[128] = {
    0, 4, 8, 15, 24, 32, 16, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    4, 8, 8, 16, 16, 15, 32, 0, 4, 8, 16, 0, 12, 0, 4, 0,
    15, 32, 24, 0, 24, 0, 0, 0, 0, 16, 32, 0, 32, 15, 32, 0,
    16, 16, 15, 32, 0, 0, 0, 0, 32, 15, 0, 0, 0, 0, 0, 0,
    4, 8, 15, 24, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 4, 8, 15, 16, 16, 24, 32, 0,
    4, 8, 8, 0, 8, 16, 24, 16, 16, 0, 32, 0, 12, 16, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 16, 4, 4, 8, 0, 32, 15, 24,
};

namespace EAGL {
extern FONTDRIVER EAGLdriver;
extern FONTDRIVEREXT EAGLdriverext;
FONTDRIVER EAGLdriver = {
    EAGLFont::draw,
    EAGLFont::startdraw,
    EAGLFont::enddraw,
    // FONTDRIVER has these two take void*; FONT_create and FONT_destroy pass the font.
    reinterpret_cast<void (*)(void*)>(EAGLFont::createfont),
    reinterpret_cast<void (*)(void*)>(EAGLFont::destroyfont),
};
// FONT_installdriverextensions copies as many bytes as the first member says.
FONTDRIVEREXT EAGLdriverext = {sizeof(FONTDRIVEREXT), EAGLFont::drawarray, nullptr, nullptr, {}};

unsigned int INIT_TABLE_SIZE = 256;
}  // namespace EAGL

namespace EAGLInternal {
// Bytes after each draw command's own, by command (src/eagl/pcode.cpp).
extern unsigned char pcodestride[10];
unsigned char pcodestride[10] = {1, 1, 6, 0, 2, 0, 0, 9, 2, 0};
}  // namespace EAGLInternal

unsigned char* gpDisplayList;
int gDisplayListSize;

extern const MATRIX4 identitymatrix4;
const MATRIX4 identitymatrix4 = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};

AnimShape* AnimShape::ms_pShapes;

// The size of a key, by its type.
extern unsigned int FEKeyTypeSize[7];
unsigned int FEKeyTypeSize[7] = {4, 4, 4, 8, 12, 16, 16};

// --- Animation ----------------------------------------------------------------

namespace EAGLAnim {
// src/eagl_anim/SystemCmn.cpp has the class; only the name counts here.
class FnAnimFactory {
 public:
  static FnAnimFactory* mpFactory;
};
FnAnimFactory* FnAnimFactory::mpFactory;

bool FnAnim::gReverseDeltaSumEnabled = true;

MemoryPoolManager* MemoryPoolManager::gDefaultMemoryManager;
MemoryPoolManager* MemoryPoolManager::gMemoryManager;
char* MemoryPoolManager::gMemoryPool;
char* MemoryPoolManager::gMemoryPoolFree;
unsigned int MemoryPoolManager::gMemoryPoolSize;
unsigned short MemoryPoolManager::gMaxIdx;
char* MemoryPoolManager::gFreeList[26];
char* MemoryPoolManager::gSizeFreeList[256];

float qt0[7];
}  // namespace EAGLAnim

namespace EALA {
namespace Character {
Animation* Animation::m_pHead;
PoolAllocator* PoolAllocator::m_pHead;
}  // namespace Character
}  // namespace EALA

// --- The game -----------------------------------------------------------------

CAIObject* CAIStatus::s_paioAttacker;
CAITarget* CAIStatus::s_pTarget;

unsigned int CScreen::m_sWidth;
int CScreen::m_sHeight;
float CScreen::m_sWidthScale;
float CScreen::m_sHeightScale;

extern unsigned int g_ScreenWidth, g_ScreenHeight;
extern float g_fAuthoredWidth, g_fAuthoredHeight;
unsigned int g_ScreenWidth = 640;
unsigned int g_ScreenHeight = 448;
float g_fAuthoredWidth = 640.0f;
float g_fAuthoredHeight = 480.0f;

SProfileScanEntry HandlerMPProfile::m_profiles[256];

extern unsigned int g_uSlotLabels[20];
unsigned int g_uSlotLabels[20];

class ISceneNode;
extern ISceneNode* g_pDirectHitNode;
extern bool g_bDisablePassThru, g_bIsRubberGrenadeCheatEnabled, g_bEnableRealisticBulletMomentum;
ISceneNode* g_pDirectHitNode;
bool g_bDisablePassThru = true;
bool g_bIsRubberGrenadeCheatEnabled;
bool g_bEnableRealisticBulletMomentum = true;

// src/game/screenshot.c's: a screenshot made of several.
struct SampleOffset;
extern unsigned int g_curShot, g_shotsToSend, g_samplesPerPixel, g_curSamplesPerPixel;
extern SampleOffset* g_poissonDiscSamples;
extern int g_poissonNumSamples;
extern float g_pixelWidth;
unsigned int g_shotsToSend;
unsigned int g_curShot;
unsigned int g_samplesPerPixel = 1;
unsigned int g_curSamplesPerPixel;
SampleOffset* g_poissonDiscSamples;
int g_poissonNumSamples;
float g_pixelWidth = 1.0f;

// src/game/ObjectList.cpp's: the Game Boy Advance link.
struct GameObject {
  int type, x, y, z;
};
extern GameObject GameObjects[64];
extern int gCurrentMapNumber;
GameObject GameObjects[64];
int gCurrentMapNumber;

namespace {

// How two kinds of object collide, one row per kind: a digit for it and each kind before it.
constexpr const char* kCollisionRows[45] = {
    "0",
    "11",
    "232",
    "1010",
    "11000",
    "232112",
    "1010000",
    "23201212",
    "000010100",
    "1010000001",
    "11000000000",
    "101000000000",
    "0001000001000",
    "23210212010102",
    "010000000000000",
    "0100000001110000",
    "00011010011100000",
    "010000000000000000",
    "1001101001010000000",
    "01010000010000000000",
    "100000000000000000000",
    "0000100000100000000000",
    "00001000001100000000000",
    "012112120111020000000000",
    "1131111001110300000000000",
    "20000000000000000000000000",
    "010000000000000000000000000",
    "0000100000100000000000000000",
    "00010000000000000000000000000",
    "000100000100000000000000000000",
    "1000000000000000000000000000000",
    "11021000021000100000001000000000",
    "100000001000000000000010000001000",
    "1102100002100010000000100000000000",
    "10000000100000000000001000000100000",
    "110210000210001000000010000000000000",
    "1000000010000000000000100000010000000",
    "11021000021000100000001000000000000000",
    "100000001000000000000010000001000000000",
    "1102100002100010000000100000000000000000",
    "10000000100000000000001000000100000000000",
    "110210000210001000000010000000000000000000",
    "1000000010000000000000100000010000000000000",
    "11021000021000100000001000000000000000000000",
    "100000001000000000000010000001000000000000000",
};

constexpr auto makeCollisionTable() {
  std::array<unsigned char, 45 * 46 / 2> t{};
  int at = 0;
  for (const char* row : kCollisionRows) {
    for (; *row != 0; ++row) {
      t[at++] = static_cast<unsigned char>(*row - '0');
    }
  }
  return t;
}

// The state each input event of a controller starts from.
constexpr auto makeEventTable() {
  struct Run {
    int count;
    unsigned char flags, deadZone;
  };
  constexpr Run runs[] = {
      {1, 0x12, 0}, {5, 0x02, 0}, {2, 0x05, 2}, {2, 0x0d, 2}, {3, 0x02, 0}, {1, 0x01, 0}, {1, 0x02, 0}, {1, 0x01, 0},
      {2, 0x05, 2}, {3, 0x02, 0}, {2, 0x00, 0}, {6, 0x0d, 2}, {10, 0x02, 0}, {12, 0x01, 2}, {1, 0x02, 0},
      {3, 0x00, 0}, {30, 0x02, 0}, {6, 0x05, 0}, {9, 0x02, 0}, {1, 0x00, 0}, {28, 0x02, 0}, {5, 0x05, 2},
      {8, 0x02, 0}, {4, 0x05, 2}, {1, 0x02, 0}, {3, 0x00, 0}, {1, 0x02, 0}, {2, 0x01, 0}, {5, 0x02, 0}, {2, 0x01, 2},
      {7, 0x02, 0}, {1, 0x01, 2}, {10, 0x02, 0}, {3, 0x00, 0},
  };
  std::array<CInputEvent, 181> t{};
  int at = 0;
  for (const Run& run : runs) {
    for (int i = 0; i < run.count; ++i) {
      t[at].flags = run.flags;
      t[at++].deadZone = run.deadZone;
    }
  }
  return t;
}

using Keymap = std::array<KEYMAP, 64>;
constexpr Keymap kDefaultKeymap = {{
    {0, 0xd00}, {6, 18}, {7, 17}, {8, 15}, {9, 16}, {10, 0x800}, {11, 0x200}, {12, 0x100}, {13, 1}, {14, 0x100},
    {15, 0}, {16, 16}, {17, 15}, {18, 0x400}, {19, 1}, {20, 0xffff}, {21, 0xffff}, {22, 16}, {112, 0x1000}, {113, 2},
    {114, 8}, {115, 4}, {116, 1}, {117, 2}, {118, 0x200}, {119, 0x100}, {120, 0x400}, {121, 0x800}, {122, 64},
    {123, 32}, {124, 0xffff}, {125, 0xffff}, {126, 0xffff}, {127, 0xffff}, {128, 16}, {129, 17}, {130, 18},
    {131, 15}, {132, 16}, {133, 20}, {65535, 0xffff},
}};

// The CRC-32 of each byte (src/crc.cpp).
constexpr auto makeCrcTable() {
  std::array<unsigned int, 256> t{};
  for (unsigned int i = 0; i < 256; ++i) {
    unsigned int crc = i;
    for (int bit = 0; bit < 8; ++bit) {
      crc = (crc & 1) != 0 ? (crc >> 1) ^ 0xedb88320u : crc >> 1;
    }
    t[i] = crc;
  }
  return t;
}

}  // namespace

// The sources declare these as arrays, which std::array is in memory.
extern std::array<unsigned char, 1035> g_theCollisionTable;
extern std::array<CInputEvent, 181> masterEventTable;
extern Keymap g_keymap;
extern std::array<Keymap, 4> g_config_keymap;
extern const std::array<unsigned int, 256> crcTable;
constinit std::array<unsigned char, 1035> g_theCollisionTable = makeCollisionTable();
constinit std::array<CInputEvent, 181> masterEventTable = makeEventTable();
constinit Keymap g_keymap = kDefaultKeymap;
constinit std::array<Keymap, 4> g_config_keymap = {kDefaultKeymap, kDefaultKeymap, kDefaultKeymap, kDefaultKeymap};
constexpr std::array<unsigned int, 256> crcTable = makeCrcTable();

// --- The MAD video decoder (src/ea/maddec.cpp) --------------------------------

extern const unsigned char* maddataptr;
extern unsigned int madshiftreg;
extern int madbitcount, initflag, motionframe;
const unsigned char* maddataptr;
unsigned int madshiftreg;
int madbitcount;
int initflag;
int motionframe;

// madinit fills these.
extern int madvlctbl1[512], madvlctbl2[256], madvlctbl3[256], madvlctbl4[64];
extern unsigned char clipbiastbl[512];
int madvlctbl1[512];
int madvlctbl2[256];
int madvlctbl3[256];
int madvlctbl4[64];
unsigned char clipbiastbl[512];

extern int madquant[64], luma[4 * 64], chroma[2 * 64];
int madquant[64];
int luma[4 * 64];
int chroma[2 * 64];

namespace {

// A variable-length code: its width with the sign bit, how many zeros precede the coefficient, and its value.
struct MadCode {
  int width, run, level, prefix;
};

// A table of codes as madinit reads them: four words each, and each code twice, for the two signs.
template <int Size>
struct MadTable {
  std::array<int, Size> words{};
  int at = 0;

  constexpr void word(int width, int value, int code) {
    words[at] = width;
    words[at + 1] = value;
    words[at + 3] = code;
    at += 4;
  }
  constexpr void pair(MadCode c) {
    word(c.width, (c.run << 10) + c.level, c.prefix << (17 - c.width));
    word(c.width, (c.run << 10) + 1024 - c.level, (2 * c.prefix + 1) << (16 - c.width));
  }
  // Codes in a row, whose level (or run) goes up as the prefix goes down.
  constexpr void band(MadCode c, int count, bool byRun = false) {
    for (int i = 0; i < count; ++i) {
      pair({c.width, c.run + (byRun ? i : 0), c.level + (byRun ? 0 : i), c.prefix - i});
    }
  }
};

constexpr auto makeMadCodes1() {
  constexpr MadCode codes[] = {
      {3, 0, 1, 3}, {4, 1, 1, 3}, {5, 0, 2, 4}, {5, 2, 1, 5}, {6, 0, 3, 5}, {6, 3, 1, 7}, {6, 4, 1, 6}, {7, 1, 2, 6},
      {7, 5, 1, 7}, {7, 6, 1, 5}, {7, 7, 1, 4}, {8, 0, 4, 6}, {8, 2, 2, 4}, {8, 8, 1, 7}, {8, 9, 1, 5},
      {9, 0, 5, 38}, {9, 0, 6, 33}, {9, 1, 3, 37}, {9, 3, 2, 36}, {9, 10, 1, 39}, {9, 11, 1, 35}, {9, 12, 1, 34},
      {9, 13, 1, 32}, {11, 0, 7, 10}, {11, 1, 4, 12}, {11, 2, 3, 11}, {11, 4, 2, 15}, {11, 5, 2, 9}, {11, 14, 1, 14},
      {11, 15, 1, 13}, {11, 16, 1, 8}, {13, 0, 8, 29}, {13, 0, 9, 24}, {13, 0, 10, 19}, {13, 0, 11, 16},
      {13, 1, 5, 27}, {13, 2, 4, 20}, {13, 3, 3, 28}, {13, 4, 3, 18}, {13, 6, 2, 30}, {13, 7, 2, 21}, {13, 8, 2, 17},
      {13, 17, 1, 31}, {13, 18, 1, 26}, {13, 19, 1, 25}, {13, 20, 1, 23}, {13, 21, 1, 22},
  };
  MadTable<95 * 4> t;
  t.word(2, 0xfe00, 2 << 14);  // the end of a block
  for (const MadCode& c : codes) {
    t.pair(c);
  }
  return t.words;
}

// Longer codes, without the eight zeros they start with.
constexpr auto makeMadCodes2() {
  MadTable<128 * 4> t;
  t.band({6, 0, 12, 26}, 4);
  t.band({6, 1, 6, 22}, 2);
  t.pair({6, 2, 5, 20});
  t.pair({6, 3, 4, 19});
  t.pair({6, 5, 3, 18});
  t.band({6, 9, 2, 17}, 2, true);
  t.band({6, 22, 1, 31}, 5, true);
  t.band({7, 0, 16, 31}, 16);
  t.band({8, 0, 32, 24}, 9);
  t.band({8, 1, 8, 31}, 7);
  t.band({9, 1, 15, 19}, 4);
  t.pair({9, 6, 3, 20});
  t.band({9, 11, 2, 26}, 6, true);
  t.band({9, 27, 1, 31}, 5, true);
  return t.words;
}

// Where each coefficient goes: along the block's diagonals, turning at each end.
constexpr auto makeZigzag() {
  std::array<int, 64> t{};
  int at = 0;
  for (int sum = 0; sum < 15; ++sum) {
    const int low = sum < 8 ? 0 : sum - 7;
    const int high = sum < 8 ? sum : 7;
    for (int i = low; i <= high; ++i) {
      t[at++] = (sum & 1) != 0 ? 8 * (sum - i) + i : 8 * i + (sum - i);
    }
  }
  return t;
}

// The inverse transform's scale, with 13 fractional bits: g(row) * g(column), where g(0) is 1 and
// g(k) is 1 / (sqrt(2) * cos(k * pi / 16)), here with 17.
constexpr auto makeIdctPrescale() {
  constexpr long long g[8] = {131072, 94498, 100318, 111468, 131072, 166823, 242189, 475072};
  std::array<int, 64> t{};
  for (int i = 0; i < 64; ++i) {
    t[i] = static_cast<int>((g[i / 8] * g[i % 8] + (1 << 20)) >> 21);
  }
  return t;
}

}  // namespace

extern const std::array<int, 95 * 4> encodetbl1;
extern const std::array<int, 128 * 4> encodetbl2;
extern const std::array<int, 64> zigzag;
extern std::array<int, 64> idctprescale;
constexpr std::array<int, 95 * 4> encodetbl1 = makeMadCodes1();
constexpr std::array<int, 128 * 4> encodetbl2 = makeMadCodes2();
constexpr std::array<int, 64> zigzag = makeZigzag();
constinit std::array<int, 64> idctprescale = makeIdctPrescale();

extern const int quanttbl[64];
const int quanttbl[64] = {
    8,  16, 19, 22, 26, 27, 29, 34,  //
    16, 16, 22, 24, 27, 29, 34, 37,  //
    19, 22, 26, 27, 29, 34, 34, 38,  //
    22, 22, 26, 27, 29, 34, 37, 40,  //
    22, 26, 27, 29, 32, 35, 40, 48,  //
    26, 27, 29, 32, 35, 40, 48, 58,  //
    26, 27, 29, 34, 38, 46, 56, 69,  //
    27, 29, 35, 38, 46, 56, 69, 83,
};

// --- Sound --------------------------------------------------------------------

extern "C" {
void (*MIXinitfn)(SNDMIXOPTS*);
void (*MIXrestorefn)(void);
void (*MIXaudioslicefn)(void** out, int samples);
void (*MIXplayinitfn)(int, int, int, void*, void*, unsigned char*, int, int, int, int, int, int, int, int);
void (*MIXplayfn)(int);
void (*MIXstopfn)(int);
void (*MIXsetpitchfn)(int, int);

extern char sndlibauthor[60];
char sndlibauthor[60] = "SNDAUTHOR:  Adamchan, Friday 05:09PM Sep 19, 2003, V8.03.07";
}

namespace Snd {
void* (*CODANew)(unsigned int);
extern void (*CODADelete)(void*);
void (*CODADelete)(void*);
}  // namespace Snd

// The music path player's (src/sound/ea/path.c).
PATHSTATEVIEW* pfstate;
PATHSTATEVIEW pfstates[4];
void (*songprogress)(unsigned int, int);
signed char inited;
unsigned char paused;
signed char volscale = 100;
unsigned int pfactive;
unsigned char bankservice = 32;
int milliseconds;

namespace {
// The fraction of an octave in 256 steps, as a factor of 1 to 2 without its 1; the last is cut to fit.
constexpr auto makeCents() {
  std::array<unsigned char, 256> t{};
  long long pitch = 1 << 30;
  for (int i = 0; i < 255; ++i) {
    pitch += (pitch * 2911209 + (1 << 29)) >> 30;
    t[i] = static_cast<unsigned char>((pitch >> 22) - 256);
  }
  t[255] = 255;
  return t;
}
}  // namespace
extern "C" {
extern std::array<unsigned char, 256> sndcents;
constinit std::array<unsigned char, 256> sndcents = makeCents();
}

// Each channel's azimuth (65536 is a full turn) and gain, by the source's and the output's speakers.
extern SNDSPEAKERPAN snddownmixdefault[6], snddownmix51to50[6], snddownmix51to40[6], snddownmix51to20[6],
    snddownmix51to10[6], snddownmix40to20[4], snddownmix40to10[4];
SNDSPEAKERPAN snddownmixdefault[6] = {{0, 32767}, {0, 32767}, {0, 32767}, {0, 32767}, {0, 32767}, {0, 32767}};
SNDSPEAKERPAN snddownmix51to50[6] = {{0, 32767}, {0, 32767}, {0, 32767}, {0, 32767}, {0, 32767}, {0, 0}};
SNDSPEAKERPAN snddownmix51to40[6] = {{0, 32767}, {0, 32767}, {0, 32767}, {0, 32767}, {0, 32767}, {0, 0}};
SNDSPEAKERPAN snddownmix51to20[6] = {{-8192, 32767}, {0, 32767}, {8192, 32767}, {8192, 32767}, {-8192, 32767}, {0, 0}};
SNDSPEAKERPAN snddownmix51to10[6] = {{8192, 32767},  {0, 32767},      {-8192, 32767},
                                    {24576, 32767}, {-24576, 32767}, {0, 0}};
SNDSPEAKERPAN snddownmix40to20[4] = {{-8192, 32767}, {8192, 32767}, {8192, 32767}, {-8192, 32767}};
SNDSPEAKERPAN snddownmix40to10[4] = {{8192, 32767}, {-8192, 32767}, {24576, 32767}, {-24576, 32767}};

// Dolby Pro Logic II levels by azimuth: left, right, back left, back right (src/sound/ea/snddrv.c).
extern unsigned short SNDDRV_dolbypl2balances[256][4];
unsigned short SNDDRV_dolbypl2balances[256][4] = {
    {23170, 23170, 0, 0}, {22719, 23612, 0, 0}, {22259, 24047, 0, 0}, {21789, 24473, 0, 0},
    {21310, 24891, 0, 0}, {20820, 25302, 0, 0}, {20320, 25706, 0, 0}, {19807, 26103, 0, 0},
    {19283, 26493, 0, 0}, {18745, 26876, 0, 0}, {18194, 27252, 0, 0}, {17628, 27621, 0, 0},
    {17047, 27984, 0, 0}, {16450, 28339, 0, 0}, {15835, 28687, 0, 0}, {15202, 29028, 0, 0},
    {14549, 29360, 0, 0}, {13875, 29685, 0, 0}, {13179, 30000, 0, 0}, {12459, 30306, 0, 0},
    {11714, 30602, 0, 0}, {10942, 30886, 0, 0}, {10141, 31159, 0, 0}, {9308, 31417, 0, 0},
    {8443, 31661, 0, 0}, {7542, 31888, 0, 0}, {6603, 32095, 0, 0}, {5623, 32281, 0, 0},
    {4599, 32443, 0, 0}, {3529, 32577, 0, 0}, {2408, 32679, 0, 0}, {1232, 32744, 0, 0},
    {0, 32767, 0, 0}, {0, 32744, 604, 1074}, {0, 32679, 1180, 2098}, {0, 32577, 1729, 3076},
    {0, 32443, 2254, 4009}, {0, 32281, 2756, 4901}, {0, 32095, 3236, 5755}, {0, 31888, 3696, 6574},
    {0, 31661, 4138, 7359}, {0, 31417, 4562, 8113}, {0, 31159, 4970, 8839}, {0, 30886, 5363, 9537},
    {0, 30602, 5742, 10210}, {0, 30306, 6107, 10860}, {0, 30000, 6460, 11487}, {0, 29685, 6801, 12094},
    {0, 29360, 7131, 12681}, {0, 29028, 7451, 13250}, {0, 28687, 7761, 13802}, {0, 28339, 8063, 14338},
    {0, 27984, 8356, 14859}, {0, 27621, 8640, 15365}, {0, 27252, 8918, 15858}, {0, 26876, 9188, 16339},
    {0, 26493, 9451, 16807}, {0, 26103, 9708, 17265}, {0, 25706, 9960, 17711}, {0, 25302, 10205, 18148},
    {0, 24891, 10445, 18575}, {0, 24473, 10680, 18992}, {0, 24047, 10910, 19402}, {0, 23612, 11136, 19803},
    {0, 23170, 11357, 20196}, {0, 22719, 11573, 20581}, {0, 22259, 11786, 20960}, {0, 21789, 11995, 21331},
    {0, 21310, 12200, 21696}, {0, 20820, 12402, 22054}, {0, 20320, 12600, 22406}, {0, 19807, 12794, 22752},
    {0, 19283, 12985, 23092}, {0, 18745, 13173, 23426}, {0, 18194, 13357, 23754}, {0, 17628, 13539, 24076},
    {0, 17047, 13716, 24392}, {0, 16450, 13890, 24701}, {0, 15835, 14061, 25005}, {0, 15202, 14228, 25301},
    {0, 14549, 14391, 25591}, {0, 13875, 14550, 25874}, {0, 13179, 14704, 26149}, {0, 12459, 14854, 26416},
    {0, 11714, 14999, 26674}, {0, 10942, 15139, 26922}, {0, 10141, 15272, 27159}, {0, 9308, 15399, 27384},
    {0, 8443, 15519, 27597}, {0, 7542, 15630, 27794}, {0, 6603, 15731, 27975}, {0, 5623, 15823, 28137},
    {0, 4599, 15902, 28278}, {0, 3529, 15967, 28395}, {0, 2408, 16017, 28484}, {0, 1232, 16050, 28541},
    {0, 0, 16061, 28561}, {0, 0, 16433, 28349}, {0, 0, 16786, 28141}, {0, 0, 17121, 27939},
    {0, 0, 17440, 27741}, {0, 0, 17744, 27547}, {0, 0, 18035, 27358}, {0, 0, 18313, 27172},
    {0, 0, 18580, 26990}, {0, 0, 18837, 26812}, {0, 0, 19084, 26636}, {0, 0, 19322, 26464},
    {0, 0, 19553, 26294}, {0, 0, 19776, 26127}, {0, 0, 19992, 25962}, {0, 0, 20202, 25799},
    {0, 0, 20406, 25638}, {0, 0, 20605, 25478}, {0, 0, 20799, 25320}, {0, 0, 20988, 25164},
    {0, 0, 21173, 25008}, {0, 0, 21354, 24853}, {0, 0, 21532, 24700}, {0, 0, 21706, 24547},
    {0, 0, 21878, 24394}, {0, 0, 22046, 24242}, {0, 0, 22212, 24089}, {0, 0, 22376, 23937},
    {0, 0, 22538, 23785}, {0, 0, 22698, 23632}, {0, 0, 22857, 23479}, {0, 0, 23014, 23325},
    {0, 0, 23170, 23170}, {0, 0, 23325, 23014}, {0, 0, 23479, 22857}, {0, 0, 23632, 22698},
    {0, 0, 23785, 22538}, {0, 0, 23937, 22376}, {0, 0, 24089, 22212}, {0, 0, 24242, 22046},
    {0, 0, 24394, 21878}, {0, 0, 24547, 21706}, {0, 0, 24700, 21532}, {0, 0, 24853, 21354},
    {0, 0, 25008, 21173}, {0, 0, 25164, 20988}, {0, 0, 25320, 20799}, {0, 0, 25478, 20605},
    {0, 0, 25638, 20406}, {0, 0, 25799, 20202}, {0, 0, 25962, 19992}, {0, 0, 26127, 19776},
    {0, 0, 26294, 19553}, {0, 0, 26464, 19322}, {0, 0, 26636, 19084}, {0, 0, 26812, 18837},
    {0, 0, 26990, 18580}, {0, 0, 27172, 18313}, {0, 0, 27358, 18035}, {0, 0, 27547, 17744},
    {0, 0, 27741, 17440}, {0, 0, 27939, 17121}, {0, 0, 28141, 16786}, {0, 0, 28349, 16433},
    {0, 0, 28561, 16061}, {1232, 0, 28541, 16050}, {2408, 0, 28484, 16017}, {3529, 0, 28395, 15967},
    {4599, 0, 28278, 15902}, {5623, 0, 28138, 15823}, {6603, 0, 27975, 15731}, {7542, 0, 27794, 15630},
    {8443, 0, 27597, 15519}, {9308, 0, 27384, 15399}, {10141, 0, 27159, 15272}, {10942, 0, 26922, 15139},
    {11714, 0, 26674, 14999}, {12459, 0, 26416, 14854}, {13179, 0, 26149, 14704}, {13875, 0, 25874, 14550},
    {14549, 0, 25591, 14391}, {15202, 0, 25301, 14228}, {15835, 0, 25005, 14061}, {16450, 0, 24701, 13890},
    {17047, 0, 24392, 13716}, {17628, 0, 24076, 13539}, {18194, 0, 23754, 13357}, {18745, 0, 23426, 13173},
    {19283, 0, 23092, 12985}, {19807, 0, 22752, 12794}, {20320, 0, 22406, 12600}, {20820, 0, 22054, 12402},
    {21310, 0, 21696, 12200}, {21789, 0, 21331, 11995}, {22259, 0, 20960, 11786}, {22719, 0, 20581, 11573},
    {23170, 0, 20196, 11357}, {23612, 0, 19803, 11136}, {24047, 0, 19402, 10910}, {24473, 0, 18992, 10680},
    {24891, 0, 18575, 10445}, {25302, 0, 18148, 10205}, {25706, 0, 17711, 9959}, {26103, 0, 17265, 9708},
    {26493, 0, 16807, 9451}, {26876, 0, 16339, 9188}, {27252, 0, 15858, 8918}, {27621, 0, 15365, 8640},
    {27984, 0, 14859, 8356}, {28339, 0, 14338, 8063}, {28687, 0, 13802, 7761}, {29028, 0, 13250, 7451},
    {29360, 0, 12681, 7131}, {29685, 0, 12094, 6801}, {30000, 0, 11487, 6460}, {30306, 0, 10860, 6107},
    {30602, 0, 10210, 5742}, {30886, 0, 9537, 5363}, {31159, 0, 8839, 4970}, {31417, 0, 8113, 4562},
    {31661, 0, 7359, 4138}, {31888, 0, 6574, 3696}, {32095, 0, 5755, 3236}, {32281, 0, 4901, 2756},
    {32443, 0, 4009, 2254}, {32577, 0, 3076, 1729}, {32679, 0, 2098, 1180}, {32744, 0, 1074, 604},
    {32768, 0, 0, 0}, {32744, 1232, 0, 0}, {32679, 2408, 0, 0}, {32577, 3529, 0, 0},
    {32443, 4599, 0, 0}, {32281, 5623, 0, 0}, {32095, 6603, 0, 0}, {31888, 7542, 0, 0},
    {31661, 8443, 0, 0}, {31417, 9308, 0, 0}, {31159, 10141, 0, 0}, {30886, 10942, 0, 0},
    {30602, 11714, 0, 0}, {30306, 12459, 0, 0}, {30000, 13179, 0, 0}, {29685, 13875, 0, 0},
    {29360, 14549, 0, 0}, {29028, 15202, 0, 0}, {28687, 15835, 0, 0}, {28339, 16450, 0, 0},
    {27984, 17047, 0, 0}, {27621, 17628, 0, 0}, {27252, 18194, 0, 0}, {26876, 18745, 0, 0},
    {26493, 19283, 0, 0}, {26103, 19807, 0, 0}, {25706, 20320, 0, 0}, {25302, 20820, 0, 0},
    {24891, 21310, 0, 0}, {24473, 21789, 0, 0}, {24047, 22259, 0, 0}, {23612, 22719, 0, 0},
};
