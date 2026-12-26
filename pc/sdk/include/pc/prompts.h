#ifndef PC_PROMPTS_H
#define PC_PROMPTS_H

/* PC-only: button prompts that follow the input device (pc/main/prompts.cpp).
 *
 * The menus' hints show GameCube buttons as pictures ("(A) CONFIRM") and the hints in a level name the controls in
 * words ("Press ACTION to Use Machine Gun"). While the player uses the keyboard and mouse, they show the keys bound
 * to the same actions instead. Only what is drawn changes. */

#include <dolphin/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/* FEngine::Render: the package drawn next, or null after the last. The screens about the controller keep its buttons. */
void pcPromptPackage(const char* name);

/* RenderImage: before and after the picture `name` is drawn. Between them, the texture the sprite loads is replaced
 * (pcPromptTexture), if the picture is a button's, or "F1", that key. */
BOOL pcPromptPicture(const char* name);
void pcPromptPictureDone(void);

/* TARExtension::Use, after a texture was loaded on `unit`. */
void pcPromptTexture(u32 unit);

/* CFont's drawing: the text to draw instead of `text`, or `text`. */
const char* pcPromptText(const char* text);

#ifdef __cplusplus
}
#endif

#endif
