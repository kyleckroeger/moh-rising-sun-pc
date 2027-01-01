// The parity trace: one source that the original's compiler builds into the original game (tools/original.py, for
// Dolphin) and that the port builds too (--parity), so that both play the same script from the moment the player has
// control and print the same state of the game, through the same names at each compiler's own offsets.
//
// Every update after that moment ("PT 0") the pad follows script(). Before it, A is pressed now and then, for the
// movies and messages of the way in, which take other times on both sides. At PT 0 the random generator is seeded.
//   PT u S  the random generator, the update's length, the scene's and the AI's counts, the sound banks there are
//   PT u P  the player: position, velocity, yaw, pitch, health, flags, weapon, rounds in it and in reserve
//   PT u M  each animated object's pose (999: the weapon in hand): its animation, facing, its rate and ten of his bones in the model, in millimetres
//   PT u A  each AI object in the list's order: its state and position
// With places to go to (--goto of tools/original.py and of the port) nothing is pressed: the player is put there, kept
// alive, and each soldier has a record of its own:
//   PT u G  its team, health, behaviour and target, and where it and its head are
// From a bot's command to watch the fighting on, every update has, of what changed:
//   PT u Y  the tables of weapons and bullets, once
//   PT u H  a soldier's health and animation (0: the player's health)
//   PT u T  a grenade or rocket in flight: its place, velocity, fuse and state
//   PT u J  a bullet in flight: its place, heading and speed
//   PT u I  a weapon carried: whether he has it, its rounds and reserve
//   PT u N  the weapon in hand: rounds in it, in reserve, whether it is reloading, the time to its next shot; the grenades
// On a tour (--tour of tools/original.py, --parity-tour of the port) the player goes through the level by itself: to each
// of its triggers, the nearest first, and in front of each enemy on the way, where it stands for 8 s, kept alive, and does
// nothing. So every enemy gets its chance to notice the player (tools/enemy_watch.py reads it):
//   PT u T  where the tour goes: E, an enemy's number, or T, a trigger's
//   PT u V  each enemy within 40 m: its number, health, state, behaviour, script state, target (1 the player, 2 another,
//           0 none), flags, how far and how wide it looks, distance in cm, whether it has a clear line to the player, how far its body and head are turned
//           from the player in degrees, and its shots and the player's wounds so far
// With --rays (--parity-rays) it also fires rays from the player's eyes at each place, which wound nobody:
//   PT u R  a soldier within 25 m, 16 rows of 12 from his head to his feet: the part hit (A is part 0, . none), and how
//           far all hits are, together, in millimetres
//   PT u W  the world ahead, 12 rows of 16: the surface hit, and the same
//   PT u O  the same with the objects that stand in it: how far, in metres, as a letter
//   PT u Y  the player's own volume, rays from 6 m ahead of him and from his right, and his eyes' height
//   PT u M  a soldier stood around the player, 4 distances by 12 angles: whether the player's blow would reach him, and his
//           the player
// and records every bullet:
//   PT u F  one that has just been fired: by whom (0 the player), its kind, from where and which way, and where the
//           player's middle is from there
//   PT u H  one that hit: by whom, its kind, what it hit (P the player, S a soldier, N, O, H, W objects and the world), the
//           part or the surface, where, how far it flew in this update, the health left, and the random generator after
// With --shots (--parity-shots) bullets of every weapon in turn are fired over the view as well.
// A float is printed as its IEEE bits. tools/original.py compares two traces.
#include "profile.h"
#include <map>
#include "GameSettings.h"
#include "PlayerObject.h"
#include "CAIObject.h"
#include "Scene.h"
#include "EAPad.h"
#include "SoundManager.h"
#include "CAISoldierObject.h"
#include "ScriptRuntime.h"
#include "PlayerWeaponObject.h"
#include "Objectives.h"
#include "Explosion.h"
#include <math.h>
#include <string.h>
#include "AIBot.h"
#include "Bullet.h"
#include "BulletFactory.h"
#include "WeaponFactory.h"
#include "Weapon.h"
#include "AIFilterGlobal.h"
#include "TriggerObject.h"
#include "AnimatedVolume.h"
#include "CDB.h"
#include "Fiber.h"
#include "Volume.h"
#include "SceneCollisions.h"
#include "CDBObject.h"
#include "Impact.h"

extern "C" {
int sprintf(char *, const char *, ...);
void srand(unsigned int);
unsigned int ParityRandom(void);     // the generator's state
void ParityPrint(const char *line);
int ParityEvery(void);               // updates from one record to the next
int ParityLength(void);              // the updates to play
int ParityGoto(int update, float *place); // whether places were given; place: x, y, z, yaw, pitch, if one is for now
int ParityBot(int step, float *command); // the command (an operation and five numbers); false after the last
int ParityTour(void);                 // whether to play the tour (Tour)
void ParityPad(PADStatus *pads);
void ParityScript(unsigned int crc, const int *args, int count);
const void *ParityPointer(int slot); // what an argument of a script points to
}
extern float g_frameDel;
extern int g_NumBotsCreated;
extern char *g_pBots[7];

int BSSendMessage(unsigned short message, struct BSObject *sender, class TriggerObject *nativeObject, struct BSObject *target, void *context);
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

static int Millimetres(float metres) { return (int)(metres * 1000.0f); }

static void RecordPose(unsigned int u, int i, CAnimObject *anim) {
    char line[400];
    int count = anim->skeleton.boneCount, k, at;
    float sum = 0.0f;
    for (k = 0; k < count; ++k)
        for (at = 0; at < 3; ++at) {
            float place = anim->skeleton.matrices[k].m[3][at];
            sum += place < 0.0f ? -place : place;
        }
    at = sprintf(line, "PT %u M %d anim=%.40s yaw=%d step=%d at=%d,%d,%d sum=%d bones=", u, i, anim->stateName ? anim->stateName : "-",
                 Millimetres(anim->yaw), Millimetres(anim->animRate), Millimetres(anim->transform.GetPos().x),
                 Millimetres(anim->transform.GetPos().y), Millimetres(anim->transform.GetPos().z), Millimetres(sum));
    for (k = 0; k < 10; ++k) {
        const float *place = anim->skeleton.matrices[(k * 2 + 1) * count / 20].m[3];
        at += sprintf(line + at, "%s%d,%d,%d", k ? "," : "", Millimetres(place[0]), Millimetres(place[1]), Millimetres(place[2]));
    }
    CSoldierObject *soldier = anim->AsSoldierObject();
    if (soldier)
        at += sprintf(line + at, " face=%d,%d,%d,%d hits=%d", soldier->expression.current, soldier->expression.pending,
                      Millimetres(soldier->expression.pendingBlend), (int)soldier->faceAnimationState, soldier->hitCount);
    sprintf(line + at, "\n");
    ParityPrint(line);
}

// In a fight only those around the player: the original prints slowly.
static bool Near(CAnimObject *anim) {
    if (!(ParityTour() & 32) || !g_pPlayers[0]) return true;
    CVector3 here, at = anim->transform.GetPos();
    ((ISceneNode *)g_pPlayers[0])->GetPosition(here);
    float x = at.x - here.x, y = at.y - here.y, z = at.z - here.z;
    return x * x + y * y + z * z < 225.0f;
}

static void RecordPoses(unsigned int u) {
    int i = 0;
    for (CAnimObject *anim = g_scene.firstAnimObject; anim; anim = anim->nextAnim, ++i)
        if (anim->skeleton.HasData() && Near(anim)) RecordPose(u, i, anim);
    CPlayerObject *p = g_pPlayers[0];
    if (p && p->currentWeapon && p->currentWeapon->skeleton.HasData()) RecordPose(u, 999, p->currentWeapon);
}

// Puts the player where ParityGoto says: at 0,0 it stays, and at yaw 0 and pitch 0 it looks as before.
static void Goto(const float *place) {
    CPlayerObject *p = g_pPlayers[0];
    if (!p) return;
    BSObject *owner = (BSObject *)((ISceneNode *)p)->GetScriptObject();
    if (owner && owner->nativeObject) *(float *)owner->gameObject->GetScriptData() = 100.0f;
    if (place[3] != 0.0f || place[4] != 0.0f) {
        p->yaw = place[3];
        p->pitch = place[4];
    }
    if (place[0] == 0.0f && place[1] == 0.0f) return;
    CMatrix matrix;
    ((ISceneNode *)p)->GetTMLocalToWorld(matrix);
    matrix.SetPos(CVector3(place[0], place[1], place[2]));
    ((IMovingSceneNode *)p)->SetTMLocalToWorld(matrix);
}

static void RecordSoldiers(unsigned int u) {
    char line[320];
    int i = 0;
    for (CAIObject *ai = CAIObject::GetGlobalListStart(); ai; ai = ai->nextGlobal, ++i) {
        CAISoldierObject *soldier = ai->AsAISoldierObject();
        if (!soldier || !soldier->GetSceneNode()) continue;
        CVector3 at(0.0f, 0.0f, 0.0f), front, head;
        soldier->GetSceneNode()->GetPosition(at);
        soldier->GetLookDirection(front, head);
        CAIObject *target = ai->targeting.GetTarget().aiObject;
        sprintf(line, "PT %u G %d team=%d state=%d hp=%d does=%d at=%d,%d,%d head=%d,%d,%d target=%d gag=%08x:%d\n", u, i, (int)ai->team,
                (int)ai->highLevelState, (int)soldier->health, ai->currentBehavior ? ai->currentBehavior->GetType() : -1,
                (int)(at.x * 100.0f), (int)(at.y * 100.0f), (int)(at.z * 100.0f), (int)(head.x * 100.0f),
                (int)(head.y * 100.0f), (int)(head.z * 100.0f), target ? (int)target->team : -1,
                soldier->soldierObject ? soldier->soldierObject->currentGag : 0, soldier->soldierObject ? soldier->soldierObject->currentGagType : 0);
        ParityPrint(line);
    }
}

// What a scene is made of, as the scripts ask for it: the functions in this list are printed with their arguments.
static const unsigned int s_scene[] = {
    0x5d5bc3b4, // SendMessage
    0xec31c395, // SendMessages
    0xa87b9e5d, // SendMessageViaProxy
    0xa72035c2, // PlayAliasSound
    0xea6c53a1, // PlaySound
    0xb36497ee, // PlayVocal
    0xdfa60a4d, // StartGag
    0x57dd356c, // StartGagCRC
    0xf3dccbc9, // StartMotionPlayback
    0xd413fa51, // StopMotionPlayback
    0xcfcb99aa, // DisplayPrompt
    0x3a8e0b07, // AddObjective
    0x887e576b, // ShowObjective
    0x3c8d264c, // SetObjective
    0x4c1cba24, // ChangeObjectivePrompt
    0xa2fccdeb, // CreateExplosion
    0x2f3eac00, // EndLevel
    0x94caa3f6, // PlayerScreenFlash
    0xe3698cc8, // PlayerScreenFadeOut
    0xd9d2c490, // PlayerScreenFadeIn
    0x1635adbc, // DisplayLetterbox
    0xd1716aab, // AttachPlayerToProp
    0x71b4af7b, // DetachPlayerFromProp
    0xe76f6e9d, // AttachPlayerToMountedMachineGun
    0xa1bf996f, // ChangeNPCTeam
    0x78e03854, // DestroyObject
    0x957b67ee, // PlayerDeath
    0x25247596, // PerformSavePointResponse
    0x3514e41a, // LoadCompartment
    0xebbcb029, // AmbientTrack_Select
    0xfa951af7, // PlayerSetCameraShake
    0x959d5d22, // StartSlowMOH
    0xff5356ae, // StopSlowMOH
    0xa2fadd61, // SetMotionBlur
    0xd68b82e0, // SetAnimationState
    0xb1b12cf5, // SetAnimationOnHierObject
    0x44972e0b, // AttachToProp
    0xac1a7982, // DetachFromProp
    0xaaa49f29, // SetDrawEnabled
    0x07d4e19c, // AttachToHierObject
    0x246c5e83, // AttachAndAlignToProp
    0x831a0599, // AttachChild
    0x4b710232, // DetachAllFromProp
    0x3e80717f, // DisablePlayerShoot
    0x542d38cb, // AISetHighLevelState
    0x1861c7fa, // AIStartSplinePathWalk
    0x2139c8c6, // TeleportToPlayerByNavPoint
    0x9de3047e, // EmergencyTeleportToPlayer
    0x7de278e3, // StartScriptedBehavior
    0x3c3f1ef9, // SetGameFOV
    0xded6f4f3, // SetCollision
    0x0cf4ea8a, // SetGravity
    0xb7b6eecd, // CreateParticleSystemByName
};
void ParityScript(unsigned int crc, const int *args, int count) {
    unsigned int i;
    int k;
    for (i = 0; i < sizeof(s_scene) / sizeof(s_scene[0]); ++i) {
        if (s_scene[i] != crc) continue;
        BSObject *object = g_pBSObject;
        CVector3 at(0.0f, 0.0f, 0.0f);
        GetScriptPosition(object, 0, at);
        char line[512], *to = line;
        to += sprintf(to, "PT %d E %08x %d %.40s %d,%d,%d", s_update, crc, object ? (int)object->queueIdentity : -1,
                      object && object->scriptClass ? object->scriptClass->name : "-", (int)(at.x * 100.0f), (int)(at.y * 100.0f),
                      (int)(at.z * 100.0f));
        // The first argument may be a name or, for SendMessages, a list.
        if (crc == 0xec31c395) {
            const int *list = (const int *)ParityPointer(args[0]);
            for (k = 0; list && k < list[0] && k < 8; ++k) to += sprintf(to, " %x", list[k + 1]);
        } else if (crc == 0xdfa60a4d || crc == 0xd68b82e0 || crc == 0xb7b6eecd) {
            const char *name = (const char *)ParityPointer(args[0]);
            to += sprintf(to, " '%.80s' %x", name ? name : "", count > 1 ? args[1] : 0);
        } else {
            for (k = 0; k < count && k < 6; ++k) to += sprintf(to, " %x", args[k]);
        }
        sprintf(to, "\n");
        ParityPrint(line);
        return;
    }
}

// Plays a list of commands (--bot): walks with the stick from place to place, as a player would, so that the game's own
// collision, triggers and doors are met on the way.
enum { BotWalk = 1, BotWait, BotPress, BotKill, BotBoom, BotPut, BotFace, BotUntil, BotHold, BotDie, BotBreak, BotPlay,
       // the fighting: watch FLAGS (1 every weapon the level has, full; 2 the player can be hurt) | weapon N | aim UP SIDE |
       // no aim | pin DISTANCE UP TURN (the target stands so far ahead of the player) | blast DISTANCE RADIUS DAMAGE TYPE |
       // target N (0 the nearest) | health N | difficulty 1 to 3 (0: as it is; as the first command: the level's), SEED, and the tables again
       // (message N follows: a message for the scripts' triggers) | shield STEP (what shields him and the soldiers near him from blasts
       // on a grid, PT u D) | lay FAR SIDE UP FUSE (a grenade that is in the air goes to rest before the target)
       BotWatch, BotWeapon, BotAim, BotNoAim, BotPin, BotBlast, BotTarget, BotHealth, BotDifficulty, BotMessage, BotShield, BotLay };
static int s_step = 0, s_since = 0, s_still = 0;
static bool s_dying = false;
static float s_lastX, s_lastY;

static void Kill(float x, float y, float radius) {
    for (CAIObject *ai = CAIObject::GetGlobalListStart(); ai; ai = ai->nextGlobal) {
        CAISoldierObject *soldier = ai->AsAISoldierObject();
        if (!soldier || !soldier->GetSceneNode() || ai->team != 2 || soldier->health <= 0.0f) continue;
        CVector3 at(0.0f, 0.0f, 0.0f);
        soldier->GetSceneNode()->GetPosition(at);
        if ((at.x - x) * (at.x - x) + (at.y - y) * (at.y - y) > radius * radius) continue;
        at.z += 1.0f;
        CExplosion blast(g_scene, at, 1.5f, 1000.0f, 1.0f, (EScriptBulletType)21, 0, false, true);
    }
}

// Blasts at every barrel near him, wherever what it stands on has carried it.
static void Break(float x, float y, float radius) {
    for (ISceneNode *node = g_scene.firstNode, *next; node; node = next) {
        next = node->nextNode;
        BSObject *script = (BSObject *)node->GetScriptObject();
        if (!script || !script->scriptClass || strcmp(script->scriptClass->name, "ExplodingBarrel")) continue;
        CVector3 at(0.0f, 0.0f, 0.0f);
        node->GetPosition(at);
        if ((at.x - x) * (at.x - x) + (at.y - y) * (at.y - y) > radius * radius) continue;
        at.z += 0.5f;
        CExplosion blast(g_scene, at, 1.5f, 1000.0f, 1.0f, (EScriptBulletType)21, 0, false, true);
        return; // the list may have changed
    }
}

// The fighting.
static bool s_watch = false, s_mortal = false, s_aim = false, s_pin = false;
static float s_aimUp, s_aimSide, s_pinFar, s_pinUp, s_pinTurn;
static ISceneNode *s_target = 0;

static CAISoldierObject *TargetSoldier() {
    for (CAIObject *ai = CAIObject::GetGlobalListStart(); ai; ai = ai->nextGlobal) {
        CAISoldierObject *soldier = ai->AsAISoldierObject();
        if (soldier && soldier->GetSceneNode() && soldier->GetSceneNode() == s_target) return soldier;
    }
    s_target = 0;
    return 0;
}

// The nearest living enemy, or the next nearest and so on.
static void Target(CPlayerObject *p, int rank) {
    float least = -1.0f;
    for (; rank >= 0; --rank) {
        float best = 1e30f;
        ISceneNode *found = 0;
        for (CAIObject *ai = CAIObject::GetGlobalListStart(); ai; ai = ai->nextGlobal) {
            CAISoldierObject *soldier = ai->AsAISoldierObject();
            if (!soldier || !soldier->GetSceneNode() || ai->team != 2 || soldier->health <= 0.0f) continue;
            CVector3 at(0.0f, 0.0f, 0.0f);
            soldier->GetSceneNode()->GetPosition(at);
            float far = (at.x - p->position.x) * (at.x - p->position.x) + (at.y - p->position.y) * (at.y - p->position.y);
            if (far > least && far < best) { best = far; found = soldier->GetSceneNode(); }
        }
        s_target = found;
        least = best;
    }
}

static void Arm(CPlayerObject *p) {
    CPlayerWeaponObject *w = p->weaponList;
    if (w) do {
        w->enabled = 1;
        w->weapon->AddAmo(w->weapon->properties->infoValue1);
        w->weapon->DoneReloading();
        w = w->next;
    } while (w != p->weaponList);
    if (p->thrownWeapon) {
        p->thrownWeapon->AddAmo(p->thrownWeapon->properties->infoValue1);
        p->thrownWeapon->DoneReloading();
    }
}

static void PrintTables(CPlayerObject *p) {
    char line[300];
    int i;
    CPlayerWeaponObject *w = p->weaponList;
    for (i = 0; w && (i == 0 || w != p->weaponList); ++i, w = w->next) {
        const WeaponProperties *d = w->weapon->properties;
        sprintf(line, "PT %d Y weapon %d %08x clip=%d rate=%d speed=%08x bullet=%d:%d shots=%d reserve=%d spread=%08x noise=%08x type=%d recoil=%08x,%08x,%08x "
                      "zoom=%08x,%08x,%d\n", s_update, i, (int)d->crc, (int)d->clipSize, (int)d->refireRate, Bits(d->bulletSpeedScale), (int)d->projectile,
                (int)d->bulletIndex, (int)d->bulletsPerShot, (int)d->infoValue1, Bits(d->turretSpread), Bits(d->noise), (int)d->weaponType,
                Bits(w->recoilPitch), Bits(w->recoilYaw), Bits(w->recoilRecovery), Bits(w->zoomFov), Bits(w->zoomTurnScale), w->zoomType);
        ParityPrint(line);
    }
    for (i = 0; i < 36; ++i) {
        const ProjectileBulletProperties_struct &b = g_pBulletFactory->projectileProperties[i];
        sprintf(line, "PT %d Y bullet %d damage=%08x weight=%08x life=%08x,%08x\n", s_update, i, Bits(b.damage), Bits(b.weight), Bits(b.lifeFrames), Bits(b.lifeSeconds));
        ParityPrint(line);
    }
    for (i = 0; i < 12; ++i) {
        const ThrownBulletProperties_struct &b = g_pBulletFactory->thrownProperties[i];
        sprintf(line, "PT %d Y thrown %d damage=%08x weight=%08x fuse=%08x radius=%08x bounce=%08x friction=%08x timed=%d\n", s_update, i, Bits(b.damage), Bits(b.weight),
                Bits(b.fuseFrames), Bits(b.blastRadius), Bits(b.bounce), Bits(b.friction), (int)b.timed);
        ParityPrint(line);
    }
}

// What shields him and the six soldiers nearest to him from a blast: for blasts on a grid of 13 by 13 places STEP apart,
// one floor down, beside him and one floor up, a bit each.
static void Shields(CPlayerObject *p, float step) {
    CExplosion blast(g_scene, CVector3(0.0f, 0.0f, -5000.0f), 0.01f, 0.0f, 0.0f, (EScriptBulletType)3, 0, false, true); // out of the world
    const float heights[3] = {-3.0f, 0.3f, 3.0f};
    for (int rank = -1; rank < 6; ++rank) {
        if (rank >= 0) Target(p, rank);
        if (rank >= 0 && !s_target) break;
        ISceneNode &node = rank < 0 ? *(ISceneNode *)p : *s_target;
        CVector3 at;
        node.GetPosition(at);
        for (int layer = 0; layer < 3; ++layer) {
            char line[120];
            int n = sprintf(line, "PT %d D %d %d at=%d,%d,%d ", s_update, rank, layer, (int)(at.x * 100.0f), (int)(at.y * 100.0f), (int)(at.z * 100.0f));
            for (int y = -6; y <= 6; ++y) {
                int bits = 0;
                for (int x = -6; x <= 6; ++x) {
                    blast.sphere.center.Set(at.x + x * step, at.y + y * step, at.z + heights[layer]);
                    bits = bits << 1 | (blast.CheckForObstructions(node) ? 1 : 0);
                }
                n += sprintf(line + n, "%04x", bits);
            }
            sprintf(line + n, "\n");
            ParityPrint(line);
        }
    }
    s_target = 0;
}

// The newest live grenade, put still at FAR before the target (to its side by SIDE), UP over its feet, with so long to go.
static void Lay(float far, float side, float up, float fuse) {
    CThrownBullet *t = g_pBulletFactory->thrown.first;
    while (t && (t->explodeNow || t->caught || t->beingHandled)) t = t->nextBullet;
    if (!t || !TargetSoldier()) return;
    CVector3 at, front, right;
    s_target->GetPosition(at);
    s_target->GetForward(front);
    s_target->GetRightward(right);
    at.Set(at.x + front.x * far + right.x * side, at.y + front.y * far + right.y * side, at.z + up);
    t->localToWorld.SetPos(at);
    t->position = at;
    t->prevPosition = at;
    t->velocity.Zero();
    t->field_b0 = fuse;
}

// What a soldier had when last printed, in the order they were met.
struct Seen { BSObject *script; int id, hp; const char *anim; };
static Seen s_soldiers[200];
static int s_soldierCount = 0;

static void Watch(CPlayerObject *p) {
    char line[300];
    int i;
    static int lastHp = -1, last[6];
    if ((int)(p->GetHitpoints() * 100.0f) != lastHp) {
        lastHp = (int)(p->GetHitpoints() * 100.0f);
        sprintf(line, "PT %d H 0 hp=%d\n", s_update, lastHp);
        ParityPrint(line);
    }
    for (CAIObject *ai = CAIObject::GetGlobalListStart(); ai; ai = ai->nextGlobal) {
        CAISoldierObject *soldier = ai->AsAISoldierObject();
        if (!soldier || !soldier->soldierObject || !soldier->GetSceneNode()) continue;
        BSObject *script = (BSObject *)soldier->GetSceneNode()->GetScriptObject();
        if (!script || !script->gameObject) continue;
        int id = (int)script->queueIdentity, hp = (int)(*(float *)script->gameObject->GetScriptData() * 100.0f);
        const char *anim = soldier->soldierObject->stateName;
        for (i = 0; i < s_soldierCount && (s_soldiers[i].script != script || s_soldiers[i].id != id); ++i) {}
        if (i == 200) continue;
        if (i == s_soldierCount) { ++s_soldierCount; s_soldiers[i].script = script; s_soldiers[i].id = id; s_soldiers[i].hp = -1; s_soldiers[i].anim = 0; }
        if (s_soldiers[i].hp == hp && s_soldiers[i].anim == anim) continue;
        s_soldiers[i].hp = hp;
        s_soldiers[i].anim = anim;
        CVector3 at(0.0f, 0.0f, 0.0f);
        soldier->GetSceneNode()->GetPosition(at);
        sprintf(line, "PT %d H %d team=%d hp=%d at=%d,%d,%d helmet=%d anim=%.90s\n", s_update, id, (int)ai->team, hp, (int)(at.x * 100.0f), (int)(at.y * 100.0f),
                (int)(at.z * 100.0f), soldier->soldierObject->attachSlots[0].active != 0, anim ? anim : "-");
        ParityPrint(line);
    }
    i = 0;
    for (CThrownBullet *t = g_pBulletFactory->thrown.first; t && i < 20; t = t->nextBullet, ++i) {
        CVector3 at = t->localToWorld.GetPos();
        sprintf(line, "PT %d T %d type=%d pos=%08x,%08x,%08x vel=%08x,%08x,%08x fuse=%08x bits=%d%d%d%d%d%d\n", s_update, i, t->type, Bits(at.x), Bits(at.y), Bits(at.z),
                Bits(t->velocity.x), Bits(t->velocity.y), Bits(t->velocity.z), Bits(t->field_b0), t->bit31, t->bit29, t->explodeNow, t->noCatch, t->caught, t->beingHandled);
        ParityPrint(line);
    }
    for (int list = 0; list < 2; ++list) {
        i = 0;
        for (CProjectileBullet *b = list ? g_pBulletFactory->mountedProjectiles.first : g_pBulletFactory->projectiles.first; b && i < 12; b = b->nextBullet, ++i) {
            CVector3 at = b->localToWorld.GetPos(), to = b->localToWorld.GetFront();
            sprintf(line, "PT %d J %d:%d type=%d pos=%08x,%08x,%08x to=%08x,%08x,%08x speed=%08x\n", s_update, list, i, b->type, Bits(at.x), Bits(at.y), Bits(at.z),
                    Bits(to.x), Bits(to.y), Bits(to.z), Bits(b->speed));
            ParityPrint(line);
        }
    }
    static int carried[12];
    CPlayerWeaponObject *own = p->weaponList;
    for (i = 0; own && i < 12 && (i == 0 || own != p->weaponList); ++i, own = own->next) {
        int has = (own->enabled ? 1 << 30 : 0) | own->weapon->loadedAmmo << 16 | own->weapon->reserveAmmo;
        if (carried[i] == has) continue;
        carried[i] = has;
        sprintf(line, "PT %d I %d %08x has=%d clip=%d left=%d\n", s_update, i, own->weapon->crc, own->enabled != 0, own->weapon->loadedAmmo, own->weapon->reserveAmmo);
        ParityPrint(line);
    }
    CWeapon *w = p->pathBits.meleeImmune ? p->mountedWeapon : p->currentWeapon ? p->currentWeapon->weapon : 0;
    int now[6] = {w ? w->crc : 0, w ? w->loadedAmmo : -1, w ? w->reserveAmmo : -1, w ? w->reloading : -1,
                  p->thrownWeapon ? p->thrownWeapon->loadedAmmo : -1, p->thrownWeapon ? p->thrownWeapon->reserveAmmo : -1};
    if (memcmp(now, last, sizeof(now))) {
        memcpy(last, now, sizeof(now));
        sprintf(line, "PT %d N %08x clip=%d left=%d reloading=%d grenades=%d+%d next=%08x kick=%08x,%08x view=%08x,%08x\n", s_update, now[0], now[1], now[2], now[3], now[4],
                now[5], Bits(w ? w->field_310 : 0.0f), Bits(p->recoilPitch), Bits(p->recoilYaw), Bits(p->pitch), Bits(p->yaw));
        ParityPrint(line);
    }
}

static void Aim(CPlayerObject *p) {
    CAISoldierObject *soldier = s_target ? TargetSoldier() : 0;
    if (!soldier) return;
    CVector3 at(0.0f, 0.0f, 0.0f);
    s_target->GetPosition(at);
    if (s_pin && soldier->health > 0.0f) {
        CMatrix matrix;
        s_target->GetTMLocalToWorld(matrix);
        static float yaw, z;
        static const ISceneNode *pinned = 0;
        if (pinned != s_target) { pinned = s_target; yaw = p->yaw; z = at.z; }
        at.Set(p->position.x - sinf(yaw) * s_pinFar, p->position.y + cosf(yaw) * s_pinFar, p->position.z + s_pinUp);
        matrix.BuildRotZ(yaw + s_pinTurn);
        matrix.SetPos(at);
        ((IMovingSceneNode *)s_target)->SetTMLocalToWorld(matrix);
    }
    if (s_aim) {
        CVector3 eye = p->camera.localToWorld.GetPos();
        float x = at.x - eye.x, y = at.y - eye.y, far = sqrtf(x * x + y * y);
        if (far > 0.1f) {
            x += y / far * s_aimSide;
            y -= (at.x - eye.x) / far * s_aimSide;
            p->yaw = atan2f(-x, y);
            p->pitch = atan2f(at.z + s_aimUp - eye.z, far);
        }
    }
}

static bool Bot(PADStatus &pad) {
    float c[6];
    CPlayerObject *p = g_pPlayers[0];
    if (!p) return true;
    if (s_watch) Watch(p);
    if (ParityBot(s_step, c) && (int)c[0] == BotPlay) { // the other script, for so long; he can die
        p->flags.invincible = 0;
        Script(s_update, pad);
        if (++s_since > c[1]) { ++s_step; s_since = 0; }
        return true;
    }
    BSObject *owner = (BSObject *)((ISceneNode *)p)->GetScriptObject();
    if (s_watch) Aim(p);
    if (owner && owner->nativeObject && !s_dying && !s_mortal) *(float *)owner->gameObject->GetScriptData() = 100.0f;
    p->flags.invincible = !s_dying && !s_mortal; // Kill's blasts are often beside him
    for (;;) {
        if (!ParityBot(s_step, c)) return false;
        int op = (int)c[0];
        if (s_since == 0) {
            char line[160];
            sprintf(line, "PT %d B %d op=%d %d,%d,%d\n", s_update, s_step, op, (int)(p->position.x * 100.0f),
                    (int)(p->position.y * 100.0f), (int)(p->position.z * 100.0f));
            ParityPrint(line);
            s_still = 0;
        }
        ++s_since;
        bool done = true;
        if (op == BotWalk || op == BotPut) {
            float x = c[1] - p->position.x, y = c[2] - p->position.y;
            float far = x * x + y * y;
            float moved = (p->position.x - s_lastX) * (p->position.x - s_lastX) + (p->position.y - s_lastY) * (p->position.y - s_lastY);
            s_lastX = p->position.x;
            s_lastY = p->position.y;
            s_still = moved < 0.0004f ? s_still + 1 : 0;
            if (op == BotWalk && far > 0.36f && s_still < 45 && s_since < 600) {
                done = false;
                p->yaw = atan2f(-x, y);
                if (c[4] == 0.0f) p->pitch = 0.0f;
                pad.stickY = 127;
                if (s_still > 15 && s_still % 15 < 4) pad.button |= PAD_BUTTON_Y; // a step to jump
            } else if (op == BotPut || far > 0.36f) {
                if (op == BotWalk) ParityPrint("PT 0 stuck\n");
                CMatrix matrix;
                ((ISceneNode *)p)->GetTMLocalToWorld(matrix);
                matrix.SetPos(CVector3(c[1], c[2], c[3]));
                ((IMovingSceneNode *)p)->SetTMLocalToWorld(matrix);
            }
        } else if (op == BotWait) {
            done = s_since > c[1];
        } else if (op == BotPress || op == BotHold) {
            int mask = (int)c[1];
            pad.button |= mask;
            if (mask & PAD_TRIGGER_R) pad.triggerRight = 255;
            if (mask & PAD_TRIGGER_L) pad.triggerLeft = 255;
            pad.stickX = (signed char)c[3];
            pad.stickY = (signed char)c[4];
            done = s_since > c[2];
        } else if (op == BotKill) {
            Kill(p->position.x, p->position.y, c[1]);
        } else if (op == BotBreak) { // one barrel an update
            Break(p->position.x, p->position.y, c[1]);
            done = s_since > c[2];
        } else if (op == BotBoom) {
            CVector3 at(c[1], c[2], c[3]);
            CExplosion blast(g_scene, at, c[4], c[5], 1.0f, (EScriptBulletType)21, 0, false, true);
        } else if (op == BotFace) {
            p->yaw = atan2f(-(c[1] - p->position.x), c[2] - p->position.y);
            p->pitch = c[3];
        } else if (op == BotDie) { // and the level starts again from the last save
            s_dying = s_since < 400;
            if (s_since == 2) {
                if (owner && owner->nativeObject) *(float *)owner->gameObject->GetScriptData() = 1.0f; // the blast takes 1
                CVector3 at(p->position.x, p->position.y, p->position.z);
                CExplosion blast(g_scene, at, 3.0f, 100000.0f, 1.0f, (EScriptBulletType)21, 0, false, true);
            }
            done = s_since >= 400;
        } else if (op == BotWatch) {
            if (!s_watch) PrintTables(p);
            s_watch = true;
            s_mortal = ((int)c[1] & 2) != 0;
            if ((int)c[1] & 1) Arm(p);
        } else if (op == BotWeapon) { // the switch is asked for now and then: a throw or a reload holds it up
            CPlayerWeaponObject *w = p->weaponList;
            for (int i = (int)c[1]; w && i > 0; --i) w = w->next;
            done = s_since > 900 || (p->currentWeapon == w && s_since > 1);
            if (!done && s_since % 60 < 4) pad.button |= PAD_BUTTON_X;
        } else if (op == BotAim || op == BotNoAim) {
            s_aim = op == BotAim;
            s_aimUp = c[1];
            s_aimSide = c[2];
        } else if (op == BotPin) {
            s_pin = c[1] > 0.0f;
            s_pinFar = c[1];
            s_pinUp = c[2];
            s_pinTurn = c[3];
        } else if (op == BotBlast) {
            CVector3 at(0.0f, 0.0f, 0.0f);
            if (TargetSoldier()) s_target->GetPosition(at);
            float x = p->position.x - at.x, y = p->position.y - at.y, far = sqrtf(x * x + y * y);
            if (far < 0.01f) far = 0.01f;
            at.Set(at.x + x / far * c[1], at.y + y / far * c[1], at.z + 0.5f);
            CExplosion blast(g_scene, at, c[2], 1.0f, c[3], (EScriptBulletType)(int)c[4], 0, false, true);
        } else if (op == BotTarget) {
            Target(p, (int)c[1]);
            char line[100];
            CAISoldierObject *soldier = TargetSoldier();
            if (!soldier && s_since < 600) return true; // until there is one
            BSObject *script = soldier ? (BSObject *)s_target->GetScriptObject() : 0;
            if (script && script->gameObject && c[2] > 0.0f) *(float *)script->gameObject->GetScriptData() = c[2];
            sprintf(line, "PT %d B target %d\n", s_update, script ? (int)script->queueIdentity : -1);
            ParityPrint(line);
        } else if (op == BotHealth) {
            if (owner && owner->nativeObject) *(float *)owner->gameObject->GetScriptData() = c[1];
        } else if (op == BotMessage) {
            BSSendMessage((unsigned short)c[1], 0, 0, 0, 0);
        } else if (op == BotShield) {
            Shields(p, c[1]);
        } else if (op == BotLay) {
            Lay(c[1], c[2], c[3], c[4]);
        } else if (op == BotDifficulty) {
            if (c[1] > 0.0f) g_GameSettings.Set_currentDifficulty((unsigned char)(int)c[1]);
            if (c[2] > 0.0f) srand((unsigned int)(int)c[2]);
            PrintTables(p);
        } else if (op == BotUntil) { // an objective is done, or so many updates have passed
            done = s_since > c[2] || g_Objectives.objectives[(int)c[1] - 1].completed;
        }
        if (!done) return true;
        ++s_step;
        s_since = 0;
        if (op != BotKill && op != BotFace && op < BotWatch) return true;
    }
}

// A multiplayer match: each bot's state, and the scores.
static void RecordMatch(unsigned int u) {
    char line[400];
    int i;
    for (i = 0; i < 7; ++i) {
        CBotObject *b = (CBotObject *)g_pBots[i];
        if (!b || i >= g_NumBotsCreated) break;
        CVector3 at(0.0f, 0.0f, 0.0f);
        ((ISceneNode *)b)->GetPosition(at);
        CWeapon *weapon = b->GetCurrentWeapon();
        sprintf(line, "PT %u K %d team=%d hp=%d does=%d combat=%d move=%d:%d at=%d,%d,%d look=%d,%d,%d goal=%d,%d,%d sees=%d gun=%08x:%d:%d stuck=%u "
                      "wants=%d%d%d anim=%.40s\n", u, i, b->GetTeam(), (int)b->GetHealth(), b->fireBlockState, b->combatMode, b->moveState,
                b->moveType, (int)(at.x * 100.0f), (int)(at.y * 100.0f), (int)(at.z * 100.0f), (int)(b->lookTarget.x * 100.0f),
                (int)(b->lookTarget.y * 100.0f), (int)(b->lookTarget.z * 100.0f), (int)(b->moveTarget.x * 100.0f),
                (int)(b->moveTarget.y * 100.0f), (int)(b->moveTarget.z * 100.0f),
                b->enemyInView ? (int)(b->enemyInView - b->enemyInfo) * 2 + (b->enemyInView->inView != 0) : -1, weapon ? weapon->crc : 0,
                weapon ? (int)weapon->loadedAmmo : 0, weapon ? (int)weapon->reserveAmmo : 0, b->stuckFrames, b->wantAmmo != 0, b->wantWeapon != 0,
                b->wantHealth != 0, b->stateName ? b->stateName : "-");
        ParityPrint(line);
    }
    const SCoreGameSettings *s = g_GameSettings.profile;
    int at = sprintf(line, "PT %u W teams=%d,%d", u, s->teamScore[0], s->teamScore[1]);
    for (i = 0; i < 8; ++i)
        at += sprintf(line + at, " %d=%d/%d/%d/%d", i, s->dmStats[i].kills, s->dmStats[i].deaths, s->dmStats[i].score, s->dmStats[i].teamKills);
    sprintf(line + at, "\n");
    ParityPrint(line);
}

static void RecordScene(unsigned int u) {
    char line[256];
    int i, shown = 0, completed = 0;
    for (i = 0; i < 10; ++i) {
        shown |= (g_Objectives.objectives[i].shown != 0) << i;
        completed |= (g_Objectives.objectives[i].completed != 0) << i;
    }
    CVector3 eye(0.0f, 0.0f, 0.0f), ahead(0.0f, 0.0f, 0.0f);
    if (g_scene.camera) {
        eye = g_scene.camera->localToWorld.GetPos();
        ahead = ((const CVector3 *)&g_scene.camera->localToWorld)[1];
    }
    sprintf(line, "PT %u O shown=%03x done=%03x eye=%d,%d,%d ahead=%d,%d,%d\n", u, shown, completed, (int)(eye.x * 100.0f),
            (int)(eye.y * 100.0f), (int)(eye.z * 100.0f), (int)(ahead.x * 100.0f), (int)(ahead.y * 100.0f), (int)(ahead.z * 100.0f));
    ParityPrint(line);
}

#ifndef PC_HOST_STATIC // the original's compiler; the port keeps them out of the game's globals
#define PC_HOST_STATIC static
#endif
static const int kSeen = 512;
PC_HOST_STATIC unsigned int s_seen[kSeen];           // the enemies visited
PC_HOST_STATIC int s_seenCount = 0;
PC_HOST_STATIC unsigned char s_visited[2000];        // the triggers
PC_HOST_STATIC int s_death = 0, s_next = 0, s_inRow = 0, s_wounds = 0;
PC_HOST_STATIC unsigned int s_watched = ~0u;
PC_HOST_STATIC int s_arrived = 0, s_visits = 0;    // the fight: when this enemy's visit began, and how many before
extern int g_numActiveSoldiers, g_maxActiveSoldiers, g_iGermanCreationQueueHeadIndex, g_iGermanCreationQueueTailIndex;
struct Shooter { unsigned int id; int rounds, shots; };
PC_HOST_STATIC Shooter s_shooters[256];

static float Root(float x) {
    float r = x > 1.0f ? x : 1.0f;
    for (int i = 0; i < 24; ++i) r = 0.5f * (r + x / r);
    return r;
}

// The angle from direction (ax, ay) to (bx, by), 0 to 180, without the maths library: both sides must agree.
static int Degrees(float ax, float ay, float bx, float by) {
    float length = Root((ax * ax + ay * ay) * (bx * bx + by * by));
    float c = length > 0.0001f ? (ax * bx + ay * by) / length : 1.0f;
    float low = 0.0f, high = 180.0f;
    for (int i = 0; i < 10; ++i) {
        float middle = (low + high) * 0.5f, x = (90.0f - middle) * 0.0174532925f, x2 = x * x;
        float value = x * (1.0f - x2 / 6.0f * (1.0f - x2 / 20.0f * (1.0f - x2 / 42.0f * (1.0f - x2 / 72.0f))));
        if (value > c) low = middle; else high = middle;
    }
    return (int)low;
}

static CAISoldierObject *Enemy(CAIObject *ai, CPlayerObject *p) {
    CAISoldierObject *soldier = ai->AsAISoldierObject();
    if (!soldier || !soldier->GetSceneNode() || !ai->scriptObject) return 0;
    if (!ai->IsValidTargetTeam(p->GetAIObject()->team) || !(soldier->health > 0.0f)) return 0;
    return ai->GetAIStatusVar((aistatus_var)11) == 15 ? 0 : soldier;
}

static bool ClearLine(CAIObject *ai, CPlayerObject *p, const CVector3 &feet) {
    CVector3 front, eye, chest(feet.x, feet.y, feet.z + 1.2f);
    ai->GetLookDirection(front, eye);
    return !CAIFilterGlobal::CheckVisionLineToEnvironment(eye, chest, ai->GetSceneNode(), (ISceneNode *)p);
}

// A place on the ground before the enemy, with a clear line to its eyes: 8 m ahead if there is one.
static bool PlaceBefore(CAIObject *ai, CPlayerObject *p, CVector3 &place) {
    static const float turns[7][2] = {{1, 0}, {0.866f, 0.5f}, {0.866f, -0.5f}, {0.5f, 0.866f}, {0.5f, -0.866f}, {0, 1}, {0, -1}};
    static const float distances[3] = {8.0f, 5.0f, 3.0f};
    CVector3 at, front;
    ai->GetSceneNode()->GetPosition(at);
    ai->GetSceneNode()->GetForward(front);
    for (int d = 0; d < 3; ++d)
        for (int t = 0; t < 7; ++t) {
            float x = front.x * turns[t][0] - front.y * turns[t][1], y = front.y * turns[t][0] + front.x * turns[t][1];
            CVector3 top(at.x + x * distances[d], at.y + y * distances[d], at.z + 1.5f), bottom(top.x, top.y, at.z - 2.5f);
            float down = CAIFilterGlobal::GetCollisionDistLineToEnvironment(top, bottom, 0, 4.0f);
            if (down < 0.2f) continue;
            place = CVector3(top.x, top.y, top.z - down + 0.05f);
            if (ClearLine(ai, p, place)) return true;
        }
    return false;
}

static void PutPlayer(CPlayerObject *p, const CVector3 &place) {
    CMatrix matrix;
    ((ISceneNode *)p)->GetTMLocalToWorld(matrix);
    matrix.SetPos(place);
    ((IMovingSceneNode *)p)->SetTMLocalToWorld(matrix);
}

// Levels must not end, nor the player be killed by falling; and what has no place of its own isn't worth a visit.
static bool Avoided(const TriggerObject &trigger) {
    const char *name = trigger.scriptObject && trigger.scriptObject->scriptClass ? trigger.scriptObject->scriptClass->name : 0;
    if (!name) return true;
    static const char *const words[] = {"endlevel", "kill", "death", "savepoint", "playerstart", "action_", "startb",
                                        "starto", "starth", "waypoint", "navpoint", "camerashaker", "particle", "weapon"};
    for (int w = 0; w < 14; ++w)
        for (const char *from = name; *from; ++from) {
            int i = 0;
            while (words[w][i] && (from[i] | 32) == words[w][i]) ++i;
            if (!words[w][i]) return true;
        }
    return false;
}

// How much of their sight range the enemies have left for the player, in percent: less in the dark, and for a crouch.
static int Shade() {
    for (CAIObject *ai = CAIObject::GetGlobalListStart(); ai; ai = ai->nextGlobal)
        if (ai->scriptObject && ai->scriptObject == g_pPlayers[0]->GetScriptObject())
            return (int)((ai->inShadow ? ai->shadowAmount : 1.0f) * (ai->IsCrouching() ? 75.0f : 100.0f));
    return -1;
}

// Whether the tour leaves this place out (16): the first 60 m, where the original can't always do without what comes before.
PC_HOST_STATIC float s_startX = 0.0f, s_startY = 0.0f;
static bool LeftOut(const CVector3 &at) {
    float dx = at.x - s_startX, dy = at.y - s_startY;
    return (ParityTour() & 16) && dx * dx + dy * dy < 3600.0f;
}

// The fight (--fight, --parity-fight): a tour on which the player stands for 3 s before each enemy, then attacks it until
// it is dead, and watches it fall: by turns shots at the chest, legs and head, a grenade, and blows.
static void Fight(CPlayerObject *p, CAIObject *enemy, const CVector3 &here) {
    CVector3 at, look, eye;
    int turn = s_visits % 5, time = s_update - s_arrived;
    enemy->GetSceneNode()->GetPosition(at);
    enemy->GetLookDirection(look, eye);
    float dx = at.x - here.x, dy = at.y - here.y, level = Root(dx * dx + dy * dy);
    if (turn == 4 && time >= 90 && time < 180 && time % 30 == 0 && level > 1.5f) {
        float near = 1.2f / level;
        PutPlayer(p, CVector3(at.x - dx * near, at.y - dy * near, at.z + 0.05f));
    }
    float high = (turn == 1 ? at.z + 0.5f : turn == 2 ? eye.z : eye.z - 0.4f) - here.z - 1.6f;
    int degrees = Degrees(level, 0.0f, level, high);
    p->pitch = (high > 0.0f ? -degrees : degrees) * 0.0174532925f;
    CWeapon *weapon = p->currentWeapon ? p->currentWeapon->weapon : 0;
    if (weapon && weapon->reserveAmmo < 50) weapon->reserveAmmo = 50;
}

static char Letter(unsigned int v) { return v < 26 ? 'A' + v : v < 52 ? 'a' + v - 26 : v < 62 ? '0' + v - 52 : '#'; }

static void SoldierRays(unsigned int u, int i, CAnimObject *anim, const CVector3 &eye) {
    char line[400], hits[200];
    CVector3 at = anim->transform.GetPos();
    float x = at.x - eye.x, y = at.y - eye.y, level = Root(x * x + y * y);
    if (!anim->animatedVolume || level > 25.0f) return;
    x /= level;
    y /= level;
    IVolume *volume = (IVolume *)((ISceneNode *)anim)->GetWorldBoundingVolume((ISceneNode::EVolumeType)0);
    int n = 0;
    float far = 0.0f;
    for (int row = 0; row < 16; ++row)
        for (int column = 0; column < 12; ++column) {
            float aside = (column - 5.5f) * 0.12f;
            CVector3 end(at.x + y * aside, at.y - x * aside, at.z + 1.95f - row * 0.13f);
            end.x += end.x - eye.x;
            end.y += end.y - eye.y;
            end.z += end.z - eye.z;
            CVolFiber fiber(eye, end);
            CCollision collision;
            collision.first = (ISceneNode *)g_pPlayers[0];
            collision.second = (ISceneNode *)anim;
            bool hit = volume->TestCollision(fiber, collision, true) == 2 && collision.contacts;
            hits[n++] = hit ? Letter((unsigned int)collision.contacts->feature) : '.';
            if (hit) far += collision.depth * level * 2.0f;
        }
    hits[n] = 0;
    sprintf(line, "PT %u R %d at=%d,%d,%d far=%d %s %.40s\n", u, i, Millimetres(at.x), Millimetres(at.y), Millimetres(at.z), Millimetres(far), hits,
            anim->stateName ? anim->stateName : "-");
    ParityPrint(line);
}

static void Rays(unsigned int u) {
    char line[400], hits[200], objects[200];
    CVector3 eye, front;
    ((ISceneNode *)g_pPlayers[0])->GetPosition(eye);
    ((ISceneNode *)g_pPlayers[0])->GetForward(front);
    eye.z += 1.6f;
    int i = 0, n = 0;
    for (CAnimObject *anim = g_scene.firstAnimObject; anim; anim = anim->nextAnim, ++i)
        if (anim->AsSoldierObject() && anim->skeleton.HasData()) SoldierRays(u, i, anim, eye);
    IVolume *world = (IVolume *)((ISceneNode *)g_scene.world)->GetWorldBoundingVolume((ISceneNode::EVolumeType)0);
    float far = 0.0f, near = 0.0f;
    for (int row = 0; row < 12; ++row)
        for (int column = 0; column < 16; ++column) {
            float aside = (column - 7.5f) * 0.1333f, up = (5.5f - row) * 0.125f;
            CVector3 end(eye.x + (front.x + front.y * aside) * 60.0f, eye.y + (front.y - front.x * aside) * 60.0f, eye.z + up * 60.0f);
            CVolFiber fiber(eye, end);
            CCollision collision;
            bool hit = world && world->TestCollision(fiber, collision, true) == 2 && collision.contacts;
            hits[n] = hit ? Letter(((CDBTri *)collision.contacts->feature)->surface) : '.';
            if (hit) far += collision.depth * 60.0f;
            float there = CAIFilterGlobal::GetCollisionDistLineToEnvironment(eye, end, 0, 60.0f);
            objects[n++] = there < 0.0f ? '.' : Letter((unsigned int)there);
            if (there >= 0.0f) near += there;
        }
    hits[n] = objects[n] = 0;
    sprintf(line, "PT %u W at=%d,%d,%d far=%d %s\n", u, Millimetres(eye.x), Millimetres(eye.y), Millimetres(eye.z), Millimetres(far), hits);
    ParityPrint(line);
    sprintf(line, "PT %u O far=%d %s\n", u, Millimetres(near), objects);
    ParityPrint(line);
}

// The player's own volume, which the enemies' bullets are tested against.
static void OwnRays(unsigned int u) {
    char line[300], hits[200];
    CPlayerObject *p = g_pPlayers[0];
    CVector3 at, front, eye;
    ((ISceneNode *)p)->GetPosition(at);
    ((ISceneNode *)p)->GetForward(front);
    p->GetCamera()->GetPosition(eye);
    IVolume *volume = (IVolume *)((ISceneNode *)p)->GetWorldBoundingVolume((ISceneNode::EVolumeType)0);
    for (int side = 0; side < 2; ++side) {
        float x = side ? front.y : front.x, y = side ? -front.x : front.y, far = 0.0f;
        int n = 0;
        for (int row = 0; row < 14; ++row)
            for (int column = 0; column < 12; ++column) {
                float aside = (column - 5.5f) * 0.1f, high = at.z + 1.95f - row * 0.15f;
                CVector3 start(at.x + x * 6.0f + y * aside, at.y + y * 6.0f - x * aside, high);
                CVector3 end(at.x - x * 6.0f + y * aside, at.y - y * 6.0f - x * aside, high);
                CVolFiber fiber(start, end);
                CCollision collision;
                bool hit = volume->TestCollision(fiber, collision, true) == 2;
                hits[n++] = hit ? 'x' : '.';
                if (hit) far += collision.depth * 12.0f;
            }
        hits[n] = 0;
        sprintf(line, "PT %u Y %d eye=%d,%d,%d far=%d %s\n", u, side, Millimetres(eye.x - at.x), Millimetres(eye.y - at.y),
                Millimetres(eye.z - at.z), Millimetres(far), hits);
        ParityPrint(line);
    }
}

// Who a blow would reach, wounding nobody: a soldier is stood at 4 distances and 12 angles around the player, and each is
// asked whether he would be hit by the other, with the game's own test (CImpact::Visit).
static void Blows(unsigned int u) {
    char line[200], hits[100];
    CPlayerObject *p = g_pPlayers[0];
    int i = 0;
    for (CAnimObject *anim = g_scene.firstAnimObject; anim; anim = anim->nextAnim, ++i) {
        CSoldierObject *soldier = anim->AsSoldierObject();
        if (!soldier || !soldier->GetScriptObject() || !soldier->GetAIObject() || !soldier->GetAIObject()->team) continue;
        CVector3 was = soldier->transform.GetPos(), at, front;
        ((ISceneNode *)p)->GetPosition(at);
        ((ISceneNode *)p)->GetForward(front);
        int n = 0;
        for (int from = 0; from < 2; ++from) {
            ISceneNode *by = from ? (ISceneNode *)soldier : (ISceneNode *)p, *to = from ? (ISceneNode *)p : (ISceneNode *)soldier;
            CImpact impact(g_scene, CVector3(0.0f, 0.0f, -9000.0f), 0.01f, 0.0f, 0.0f, 0.0f, (EScriptBulletType)21, by);
            for (int far = 1; far < 5; ++far) {
                float c = 0.678f * 0.5f * far, s = -0.735f * 0.5f * far; // 47 degrees to one side, and on by 8.6
                for (int turn = 0; turn < 12; ++turn) {
                    soldier->transform.SetPos(CVector3(at.x + front.x * c + front.y * s, at.y + front.y * c - front.x * s, at.z));
                    impact.closest = 0;
                    impact.distance = 9999.0f;
                    impact.Visit(*to);
                    hits[n++] = impact.closest ? 'x' : '.';
                    float next = c * 0.98877f - s * 0.14944f;
                    s = s * 0.98877f + c * 0.14944f;
                    c = next;
                }
            }
        }
        hits[n] = 0;
        soldier->transform.SetPos(was);
        sprintf(line, "PT %u M %d %s\n", u, i, hits);
        ParityPrint(line);
        return;
    }
}

// What a node is, and the health of one that has any.
static char Kind(ISceneNode *node, int &health) {
    health = 0;
    if (node->AsPlayerObject()) {
        health = (int)node->AsPlayerObject()->GetHitpoints();
        return 'P';
    }
    if (node->AsSoldierObject()) {
        CAISoldierObject *soldier = node->GetAIObject() ? node->GetAIObject()->AsAISoldierObject() : 0;
        health = soldier ? (int)soldier->health : -1;
        return 'S';
    }
    return node->AsAnimObject() ? 'N' : node->AsStaticObject() ? 'O' : node->AsHierObject() ? 'H' : node->AsWorldObject() ? 'W' : '?';
}

static int Owner(ISceneNode *node) {
    BSObject *object = node ? (BSObject *)node->GetScriptObject() : 0;
    return !object ? -1 : node->AsPlayerObject() ? 0 : (int)object->queueIdentity;
}

// As each update finds them: the bullets fired in the one before, and the hits, which the scene keeps until its next test.
static void Bullets(unsigned int u) {
    char line[300];
    CVector3 middle;
    ((ISceneNode *)g_pPlayers[0])->GetPosition(middle);
    middle.z += 1.0f;
    for (int pool = 0; pool < 2; ++pool) // the player's are in the second
    for (CProjectileBullet *b = pool ? g_pBulletFactory->mountedProjectiles.first : g_pBulletFactory->projectiles.first; b; b = b->nextBullet) {
        if (b->field_b0 < b->properties->lifeFrames - 0.05f || b->life < b->properties->lifeSeconds - 0.05f) continue; // older
        CVector3 way;
        b->GetForward(way);
        const CVector3 &from = b->prevPosition;
        sprintf(line, "PT %u F by=%d kind=%d id=%d at=%d,%d,%d way=%d,%d,%d speed=%d you=%d,%d,%d\n", u, Owner(b->GetFiredBy()), b->type,
                (int)b->GetCollisionId(), Millimetres(from.x), Millimetres(from.y), Millimetres(from.z), Millimetres(way.x * 10.0f),
                Millimetres(way.y * 10.0f), Millimetres(way.z * 10.0f), (int)b->speed, Millimetres(middle.x - from.x),
                Millimetres(middle.y - from.y), Millimetres(middle.z - from.z));
        ParityPrint(line);
    }
    for (CScene::SCollisionConstIter c = g_scene.collisions.Begin(); c != g_scene.collisions.End(); ++c) {
        ISceneNode *a = (ISceneNode *)c.p->first, *other = (ISceneNode *)c.p->second;
        CBullet *bullet = a->AsBullet();
        if (!bullet) { bullet = other->AsBullet(); other = a; }
        if (!bullet || !bullet->AsProjectile() || !c.p->contacts) continue;
        const SClsnContact *contact = c.p->contacts;
        int health, part = -1;
        char kind = Kind(other, health);
        if (kind == 'S') part = (int)contact->feature;
        if (kind == 'W') part = (int)((CDBTri *)contact->feature)->surface;
        sprintf(line, "PT %u H by=%d kind=%d %c%d part=%d at=%d,%d,%d flew=%d hp=%d rand=%08x\n", u, Owner(bullet->GetFiredBy()),
                bullet->AsProjectile()->type, kind, (int)other->GetCollisionId(), part, Millimetres(contact->position.x), Millimetres(contact->position.y),
                Millimetres(contact->position.z), Millimetres(c.p->unknown_08 * bullet->AsProjectile()->speed), health, ParityRandom());
        ParityPrint(line);
    }
}

// Five volleys of 16 at each place, from the eyes; each of another weapon.
static void Volley(int volley) {
    int count = 0, index = 0, wanted;
    CWeaponFactory::PropertyMap::iterator it;
    for (it = g_pWeaponFactory->properties.begin(); it != g_pWeaponFactory->properties.end(); ++it)
        if ((*it).second && (*it).second->projectile) ++count;
    if (!count) return;
    wanted = (s_arrived / 15 + volley) % count;
    for (it = g_pWeaponFactory->properties.begin(); it != g_pWeaponFactory->properties.end(); ++it)
        if ((*it).second && (*it).second->projectile && index++ == wanted) break;
    WeaponProperties *weapon = (*it).second;
    CPlayerObject *p = g_pPlayers[0];
    int id = (int)((ISceneNode *)p)->GetCollisionId(); // as CWeapon::Init
    id = id == 1 ? 3 : id + 1;
    CVector3 eye, front;
    p->GetCamera()->GetPosition(eye);
    ((ISceneNode *)p)->GetForward(front);
    for (int column = 0; column < 16; ++column) {
        float aside = (column - 7.5f) * (volley & 1 ? 0.12f : 0.03f);
        CVector3 way(front.x + front.y * aside, front.y - front.x * aside, 0.06f - volley * 0.05f);
        CBullet *bullet = g_pBulletFactory->CreateBullet(weapon->bulletIndex, true, eye, way, weapon->bulletSpeedScale, (EClsnId)id, 0.0f, (ISceneNode *)p);
        if (bullet && p->body) g_scene.ExcludeCollision(*p->body, *bullet, -1); // as CWeapon::FireBullet
    }
}

static void FightPad(PADStatus &pad) {
    int turn = s_visits % 5, time = s_update - s_arrived;
    if (s_watched == ~0u || time < 90) return;
    if (turn == 3 && time < 170) {
        if (time < 100) pad.button |= PAD_TRIGGER_Z;
    } else if (turn == 4 && time < 190) {
        if (time % 30 >= 2 && time % 30 < 6) pad.button |= PAD_BUTTON_LEFT;
    } else if (time % 8 < 4) {
        pad.triggerRight = 255;
        pad.button |= PAD_TRIGGER_R;
    }
}

static void Tour(unsigned int u) {
    char line[360];
    CPlayerObject *p = g_pPlayers[0];
    BSObject *owner = p ? (BSObject *)((ISceneNode *)p)->GetScriptObject() : 0;
    if (!p || !p->GetAIObject() || !owner || !owner->nativeObject) return;
    if (u % 5 == 0) { // the soldiers there are, the most there may be, and those that wait for room (15 is the queue's length)
        sprintf(line, "PT %u Q %d %d %d\n", u, g_numActiveSoldiers, g_maxActiveSoldiers,
                (g_iGermanCreationQueueTailIndex - g_iGermanCreationQueueHeadIndex + 15) % 15);
        ParityPrint(line);
    }
    float &health = *(float *)owner->gameObject->GetScriptData();
    // To die once after update 3000, and start again: s_death is 1 from the death until the player is up again, then 2.
    if ((ParityTour() & 8) && s_death == 0 && u >= 3000 && !(health > 0.0f)) s_death = 1;
    if (s_death == 1) {
        if (!(health > 0.0f)) return; // the enemies rightly leave the dead alone
        s_death = 2;
        sprintf(line, "PT %u T UP\n", u);
        ParityPrint(line);
    }
    bool mortal = (ParityTour() & 8) && u >= 3000 && s_death == 0;
    if (mortal && health > 5.0f) health = 5.0f;
    if (health < 100.0f && !mortal) {
        if (u) s_wounds += (int)(100.0f - health + 0.5f);
        health = 100.0f;
    }
    CVector3 here;
    ((ISceneNode *)p)->GetPosition(here);
    if (!u) { s_startX = here.x; s_startY = here.y; }
    CAIObject *ai;
    CAIObject *watched = 0;
    for (ai = CAIObject::GetGlobalListStart(); ai; ai = ai->nextGlobal) {
        CAISoldierObject *soldier = Enemy(ai, p);
        if (!soldier) continue;
        unsigned int id = ai->scriptObject->queueIdentity;
        if (id == s_watched) watched = ai;
        Shooter &shooter = s_shooters[id & 255];
        CWeapon *weapon = soldier->soldierObject->weapons[soldier->soldierObject->currentWeaponSlot];
        int rounds = weapon ? weapon->loadedAmmo : 0;
        if (shooter.id != id) { shooter.id = id; shooter.shots = 0; }
        else if (rounds < shooter.rounds) shooter.shots += shooter.rounds - rounds;
        shooter.rounds = rounds;
        if (u % ParityEvery()) continue;
        CVector3 at, front, look, eye;
        soldier->GetSceneNode()->GetPosition(at);
        float dx = here.x - at.x, dy = here.y - at.y, dz = here.z - at.z;
        float far = Root(dx * dx + dy * dy + dz * dz);
        if (far > 40.0f) continue;
        soldier->GetSceneNode()->GetForward(front);
        soldier->GetLookDirection(look, eye);
        CAIObject *target = ai->targeting.GetTarget().aiObject;
        sprintf(line, "PT %u V id=%u hp=%d state=%d does=%d script=%d target=%d flags=%x range=%d cone=%d shade=%d team=%d sees=%d far=%d clear=%d body=%d head=%d shots=%d wounds=%d "
                "at=%d,%d,%d\n", u, id, (int)soldier->health, (int)ai->highLevelState,
                ai->currentBehavior ? ai->currentBehavior->GetType() : -1, (int)ai->scriptObject->threads[0].stateId,
                target ? target == p->GetAIObject() ? 1 : 2 : ai->targeting.IsNonAITarget() ? 3 : 0, ai->statusFlags,
                (int)ai->fieldOfViewListRange, (int)(ai->fieldOfViewListAngle * 57.29578f),
                Shade(), (int)ai->team, ai->IsObjectInFieldOfView(*p->GetAIObject(), ai->fieldOfViewListRange, ai->fieldOfViewListAngle),
                (int)(far * 100.0f), (int)ClearLine(ai, p, here), Degrees(front.x, front.y, dx, dy), Degrees(look.x, look.y, dx, dy),
                shooter.shots, s_wounds, (int)(at.x * 100.0f), (int)(at.y * 100.0f), (int)(at.z * 100.0f));
        ParityPrint(line);
    }
    if (watched) { // looks at it
        CVector3 at;
        watched->GetSceneNode()->GetPosition(at);
        float dx = at.x - here.x, dy = at.y - here.y;
        int degrees = Degrees(0.0f, 1.0f, dx, dy);
        p->yaw = (dx > 0.0f ? -degrees : degrees) * 0.0174532925f;
        p->pitch = 0.0f;
        if (ParityTour() & 32) Fight(p, watched, here);
    } else if ((ParityTour() & 32) && s_watched != ~0u) { // dead: watch it fall
        s_watched = ~0u;
        s_next = s_update + 120;
        return;
    }
    if ((int)u < s_next && (watched || s_watched == ~0u)) return;
    s_watched = ~0u;
    if (s_inRow < 4)
        for (ai = CAIObject::GetGlobalListStart(); ai; ai = ai->nextGlobal) {
            if (!Enemy(ai, p)) continue;
            unsigned int id = ai->scriptObject->queueIdentity;
            int i = 0;
            while (i < s_seenCount && s_seen[i] != id) ++i;
            if (i < s_seenCount || s_seenCount == kSeen) continue;
            CVector3 place;
            if (!PlaceBefore(ai, p, place) || LeftOut(place)) continue;
            s_seen[s_seenCount++] = id;
            s_watched = id;
            s_next = s_update + ((ParityTour() & 32) ? 450 : 240);
            s_arrived = s_update;
            ++s_visits;
            ++s_inRow;
            PutPlayer(p, place);
            sprintf(line, "PT %u T E %u class=%s at=%d,%d,%d\n", u, id, ai->scriptObject->scriptClass->name,
                    (int)(place.x * 100.0f), (int)(place.y * 100.0f), (int)(place.z * 100.0f));
            ParityPrint(line);
            return;
        }
    int best = -1;
    float nearest = 0.0f;
    for (unsigned int t = 0; t < g_pNumTriggers && t < 2000; ++t) {
        if (s_visited[t] || Avoided(g_pTriggerObjects[t])) continue;
        CVector3 at;
        g_pTriggerObjects[t].GetPosition(at);
        if (LeftOut(at)) continue;
        float dx = at.x - here.x, dy = at.y - here.y, dz = at.z - here.z, far = dx * dx + dy * dy + 4.0f * dz * dz;
        if (best < 0 || far < nearest) { best = t; nearest = far; }
    }
    if (best < 0) {
        for (unsigned int t = 0; t < 2000; ++t) s_visited[t] = 0; // again
        ParityPrint("PT 0 T AGAIN\n");
        return;
    }
    s_inRow = s_inRow >= 4 ? 4 - 1 : 0;
    s_next = s_update + ((ParityTour() & 64) ? 60 : 15);
    s_arrived = s_update;
    CVector3 at;
    g_pTriggerObjects[best].GetPosition(at);
    for (unsigned int t = 0; t < g_pNumTriggers && t < 2000; ++t) { // and those beside it
        CVector3 other;
        g_pTriggerObjects[t].GetPosition(other);
        float dx = at.x - other.x, dy = at.y - other.y, dz = at.z - other.z;
        if (dx * dx + dy * dy + dz * dz < 2.0f) s_visited[t] = 1;
    }
    at.z += 0.05f;
    PutPlayer(p, at);
    sprintf(line, "PT %u T T %d class=%s at=%d,%d,%d\n", u, best, g_pTriggerObjects[best].scriptObject->scriptClass->name,
            (int)(at.x * 100.0f), (int)(at.y * 100.0f), (int)(at.z * 100.0f));
    ParityPrint(line);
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
    float first[6];
    if (s_update < 0 && ParityBot(0, first) && (int)first[0] == BotDifficulty && first[1] > 0.0f && g_GameSettings.profile)
        g_GameSettings.Set_currentDifficulty((unsigned char)(int)first[1]); // so that the level is loaded with it
    if (s_update < 0) {
        if (!g_GameFlow.unknown_0 || g_GameFlow.levelIsShell || !g_pPlayers[0]) {
            if (++s_before % 40 < 4) pad.button = PAD_BUTTON_A;
            return;
        }
        ParityPrint("PT 0 B\n");
        srand(0x1234);
    }
    if ((ParityTour() & 4) && s_update > 0 && (!g_GameFlow.unknown_0 || g_GameFlow.levelIsShell || !g_pPlayers[0]))
        return; // another level follows, in a program started afresh
    if (ParityTour() && s_update > 0 && (!g_GameFlow.unknown_0 || g_GameFlow.levelIsShell || !g_pPlayers[0])) {
        ParityPrint("PT END\n"); // the level's
        s_update = ParityLength();
        return;
    }
    ++s_update;
    if (s_update > ParityLength()) return;
    if (s_update == ParityLength()) {
        ParityPrint("PT END\n");
        return;
    }
    if (ParityTour()) {
        if (s_update % 300 == 0) Record(s_update);
        Tour(s_update);
        int there = s_update - s_arrived;
        if ((ParityTour() & 64) && (there == 50 || there == 120 || there == 200) && g_pPlayers[0]) {
            Rays(s_update);
            OwnRays(s_update);
            Blows(s_update);
        }
        if ((ParityTour() & 64) && g_pPlayers[0]) {
            Bullets(s_update);
            if ((ParityTour() & 128) && there >= 20 && there < 45 && (there - 20) % 5 == 0) Volley((there - 20) / 5);
        }
        if (ParityTour() & 256) { // leaning: aiming and a step aside
            pad.triggerLeft = 255;
            pad.button |= PAD_TRIGGER_L;
            pad.stickX = s_visits & 1 ? 100 : -100;
        }
        if (ParityTour() & 32) {
            if (s_update % ParityEvery() == 0) RecordPoses(s_update);
            FightPad(pad);
        }
        if ((ParityTour() & 8) && g_pPlayers[0]->GetHitpoints() <= 0.0f && s_update % 40 < 4) { // the screens after
            pad.button |= PAD_BUTTON_A;
            pad.analogA = 255;
        }
        if ((ParityTour() & 2) && s_update % 40 < 4 && !g_scene.GetPlayer(0)->IsPlayerCrouching()) { pad.button |= PAD_BUTTON_B; pad.analogB = 255; }
        return;
    }
    float bot[6];
    if (s_update % ParityEvery() == 0) {
        Record(s_update);
        if (!ParityBot(0, bot)) RecordPoses(s_update);
    }
    if (ParityBot(0, bot)) {
        if (s_update % ParityEvery() == 0) { RecordSoldiers(s_update); RecordScene(s_update); if (g_NumBotsCreated) RecordMatch(s_update); }
        if (!Bot(pad)) ParityPrint("PT END\n");
        if (pad.button & PAD_BUTTON_A) pad.analogA = 255;
        if (pad.button & PAD_BUTTON_B) pad.analogB = 255;
        return;
    }
    float place[5] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    if (ParityGoto(s_update, place)) {
        Goto(place);
        if (s_update % ParityEvery() == 0) RecordSoldiers(s_update);
        return;
    }
    Script(s_update, pad);
    if (pad.button & PAD_BUTTON_A) pad.analogA = 255;
    if (pad.button & PAD_BUTTON_B) pad.analogB = 255;
}
