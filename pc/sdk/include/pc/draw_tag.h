#ifndef PC_DRAW_TAG_H
#define PC_DRAW_TAG_H

/* PC-only: which object each draw is, so that frames between game updates can
 * move objects as well as the camera.
 *
 * Aurora sees only GX: matrices, arrays and vertices. The scene's nodes queue
 * their draws (CDrawContext::AddCommand), which run later, bin by bin
 * (ExecCommands). So the scene loop says which node is queueing (pcDrawNode),
 * AddCommand asks for a tag and keeps it with the command (pcDrawTag), and
 * ExecCommands sets it for the draws the command makes (pcDrawSetTag).
 *
 * Off (pcDrawTagsOn false), tags are 0 and nothing is recorded. */

#include <dolphin/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/* What a tag's draws are, kept in its top byte. */
enum {
  PC_DRAW_UNTAGGED = 0,
  PC_DRAW_STATIC = 1,    /* static meshes: props, doors, vehicles, weapons soldiers hold */
  PC_DRAW_SKINNED = 2,   /* skinned meshes: soldiers, the weapon in hand */
  PC_DRAW_SKY = 3,
  PC_DRAW_PARTICLES = 4, /* CParticleSystem */
  PC_DRAW_TRACER = 5,    /* CProjectileBullet: kind only, counted but not moved */
  PC_DRAW_WORLD = 6,     /* compartments: kind only */
  PC_DRAW_DECAL = 7,     /* decals, glares, mesh particles: kind only */
  PC_DRAW_KINDS = 8
};

extern BOOL pcDrawTagsOn;

void pcDrawBeginImpl(void);
void pcDrawNodeImpl(const void* node);
u64 pcDrawTagImpl(u32 kind, u32 object, u32 mesh, u32 part);
void pcDrawSetTag(u64 tag);
/* Within a command: draws that aren't its object's (a muzzle flash), then its own again. */
void pcDrawPause(void);
void pcDrawResume(void);

/* The scene starts queueing a frame. */
static inline void pcDrawBegin(void) { if (pcDrawTagsOn) pcDrawBeginImpl(); }
/* The scene node whose Draw runs next, or null once the scene loop is done. */
static inline void pcDrawNode(const void* node) { if (pcDrawTagsOn) pcDrawNodeImpl(node); }
/* The mounted gun the player holds, or null: it turns with the view, so frames between updates keep it where it is in
 * the view, as they do the weapon in hand, whatever becomes of the vehicle it is on. Set before the scene is queued. */
extern const void* pcHeldGun;
/* Around the draws that gun queues: their tags have PC_DRAW_HELD. */
#define PC_DRAW_HELD (1ull << 63)
extern BOOL pcDrawingHeldGun;

/* A tag for a draw the current node queues: object, mesh and part tell its draws apart. */
static inline u64 pcDrawTag(u32 kind, u32 object, u32 mesh, u32 part) {
  return pcDrawTagsOn ? pcDrawTagImpl(kind, object, mesh, part) : 0;
}

/* The skeleton whose mesh the next draws skin (pc/main/skin_pose.cpp): each bone's parent (-1: none) and where its joint
 * is in the model, x, y, z. */
void pcSkinBones(const int* parents, const f32* joints, int count);

/* Particles are rebuilt by the CPU every update (pc/main/vertex_blend.cpp): each is handed over where it was at the
 * update before, worked out alike, after each generation's draw. */
extern BOOL pcVertexFromOn;
/* Set around a tracer's draw: EAGL's textured draw then puts the positions in the draw instead of indexing an array,
 * which is the only way AuroraSetVertexFrom takes them. */
extern BOOL pcDirectPositions;
/* The particle manager's step this update (CPSManager::Update), in its ticks. */
void pcParticleUpdate(float dt);
/* The step back to the update before: 0 when there is none (paused). */
float pcParticleStep(void);
/* A particle's four corners at the update before, 12 floats, in the order the draw gives them. */
void pcVertexFromQuad(const float* corners);
/* The draw just made had `count` vertices: hand the corners given since the last flush to it, keyed by `key`. */
void pcVertexFromFlush(u32 count, u32 key);
/* A float's bits, for tags. */
static inline u32 pcFloatBits(float f) {
  union {
    float f;
    u32 u;
  } v;
  v.f = f;
  return v.u;
}

#ifdef __cplusplus
}
#endif

#endif
