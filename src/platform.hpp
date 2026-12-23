// The few things that differ between the desktop and Android builds.
#pragma once

#if defined(__APPLE__)
#include <TargetConditionals.h>
#if TARGET_OS_IPHONE
#define OP_IOS 1
#endif
#endif
// OpenGL ES (phones and tablets) instead of desktop OpenGL.
#if defined(__ANDROID__) || defined(OP_IOS)
#define OP_GLES 1
#endif

namespace op::platform {

/** True on phones/tablets: touch controls, the add-games button, no text box focus by default. */
constexpr bool kMobile =
#if defined(__ANDROID__) || defined(OP_IOS)
    true;
#else
    false;
#endif

/** Android: opens the system file picker (MainActivity.pickGames, Kotlin); the chosen games are copied
    into the app's games folder. No-op elsewhere. */
void pick_games();

/** Number of games imported by the picker since the last call (Android); 0 elsewhere. */
int take_imported();

/** True once after the picker turned out to be missing (many Android TVs): the app offers "send from phone". */
bool take_picker_missing();

}  // namespace op::platform
