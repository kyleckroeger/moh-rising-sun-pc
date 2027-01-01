#ifndef PC_MENU_MOUSE_H
#define PC_MENU_MOUSE_H

/* PC-only: the mouse in the game's menus (pc/main/menu_mouse.cpp).
 *
 * The menus are FEng packages (FEngine.cpp): trees of groups, pictures and texts, some of them buttons, one of which
 * has the pad. The engine could take a mouse, but the game never says where the pointer is or what it touches. The
 * port learns where each object is from what it draws, and the pointer makes the button under it the current one with
 * the engine's own SetCurrentButton. These calls only report what is drawn. The game thread only. */

#include <dolphin/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/* FEngine::Render, first and last. The memory card's messages have an engine of their own, over the menus' or the
 * pause screen's: the one that updated last has the mouse. */
void pcMenuDrawBegin(const void* engine);
void pcMenuDrawEnd(void);

/* GenerateRenderContext: what is drawn with context `index` belongs to `group`, itself in context `parent` (0: none). */
void pcMenuGroup(u32 index, const void* group, u32 parent);

/* A picture or text drawn in context `context`: its box in the game's 640x448 and its opacity, 0 to 1. `text` is null
 * for a picture. */
void pcMenuDrawn(const void* object, const char* name, u32 context, f32 x0, f32 y0, f32 x1, f32 y1, f32 alpha, const char* text);

/* The line of hints, "CHANGE", "CONFIRM" and "BACK", which the menus' and the pause screen's outer packages draw.
 * BeginPackageRendering: the package drawn next. EndPackageRendering: whether it drew the line, for "F1 SETTINGS" to end
 * it; a click on what is reported as "F1" opens the settings. And how far to the right the picture or text `name` goes,
 * to make room for that: 0 for all but two of the hints. */
void pcMenuPackage(const char* name);
BOOL pcMenuSettingsHint(void);
f32 pcMenuHintShift(const char* name);

/* FEngine::Update: a new update, then for each package that has the pad: its buttons that can be chosen, then what the
 * pointer asks. `accepts` is whether the button answers A. pcMenuButtonBox
 * is for the pictures of a button drawn only while it is the current one (the name keyboard's keys, the arrows either
 * side of an option's value): the box of each.
 * pcMenuPointed gives the button the pointer has just come onto, or null. */
void pcMenuUpdate(const void* engine);
void pcMenuButtonsBegin(const void* package, const char* name);
void pcMenuButton(const void* object, const char* name, BOOL current, BOOL accepts);
void pcMenuButtonBox(const void* object, f32 x0, f32 y0, f32 x1, f32 y1);
const void* pcMenuPointed(void);

/* A slider's press of left or right: whether the mouse made it, and the value, 0 to 1, that is under the pointer. */
BOOL pcMenuSliderValue(f32* value);

/* PlayShellSound: whether to play it. */
BOOL pcMenuSound(s32 type);

/* An option with many values: a click opens a list of them. pcMenuValueStep asks, with the current button, for one more
 * press on it now, of right (1) or left (-1), before anything is drawn; after each, pcMenuValueObject tells how each text (`text` is null
 * for a picture) and picture of the package was left, and where. */
int pcMenuValueStep(const void* button);
void pcMenuValueObject(const void* object, const char* name, const char* text, BOOL hidden, f32 y);
/* The controller's layouts are buttons that aren't drawn: a click on the name of the one shown opens the same list. Whether
 * to tell them now, and each. */
BOOL pcMenuLayoutsWanted(const char* package);
void pcMenuLayout(const void* button, const char* name, BOOL current);
/* The open list, drawn over its package: how many values, or 0; each one's text; the box round them all, given the widest
 * text and the line's height; each one's place, and whether it is the option's now (1) or the chosen one (2); and a sound
 * to play, or -1. */
int pcMenuListCount(const void* package);
const char* pcMenuListText(int value);
void pcMenuListLayout(f32 width, f32 height, f32 panel[4]);
int pcMenuListPlace(int value, f32* x, f32* y);
int pcMenuListSound(void);

/* A page opens another in its place: the page to open, which is `name` unless the mouse clicked another tab of the pause
 * screen. */
const char* pcMenuSwitchPage(const char* name);

#ifdef __cplusplus
}
#endif

#endif
