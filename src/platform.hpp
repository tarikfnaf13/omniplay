// The few things that differ between the desktop and Android builds.
#pragma once

namespace op::platform {

/** True on phones/tablets: touch controls, the add-games button, no text box focus by default. */
constexpr bool kMobile =
#if defined(__ANDROID__)
    true;
#else
    false;
#endif

/** Android: opens the system file picker (MainActivity.pickGames, Kotlin); the chosen games are copied
    into the app's games folder. No-op elsewhere. */
void pick_games();

/** Number of games imported by the picker since the last call (Android); 0 elsewhere. */
int take_imported();

}  // namespace op::platform
