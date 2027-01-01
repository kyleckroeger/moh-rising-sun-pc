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

/* The pause screen's list of the controller's layout names your keys instead. For the picture `name` with its middle at
 * `y`: how many keys go there in its place, side by side (pcPromptLayoutPicture, for each), or -1: draw the picture.
 * And for a text by name: the text to draw instead of `text`, or `text`. */
int pcPromptLayoutRow(const char* name, f32 y);
void pcPromptLayoutPicture(int key);
const char* pcPromptLayoutText(const char* name, const char* text);

/* TARExtension::Use, after a texture was loaded on `unit`. */
void pcPromptTexture(u32 unit);

/* The messages during play: whether this one isn't to be drawn, as it names a button and the player turned such hints
 * off. The game still has the message, and takes it down in its own time. */
BOOL pcPromptHidden(const char* text);

/* CFont's drawing: the text to draw instead of `text`, or `text`. */
const char* pcPromptText(const char* text);

#ifdef __cplusplus
}
#endif

#endif
