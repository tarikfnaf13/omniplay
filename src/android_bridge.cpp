// JNI glue between MainActivity.kt and the C++ app (Android only; empty functions on the desktop).
#include "platform.hpp"

#if defined(__ANDROID__)
#include <SDL3/SDL.h>
#include <jni.h>

#include <atomic>

namespace {
std::atomic<int> g_imported{0};
std::atomic<bool> g_picker_missing{false};
}

extern "C" JNIEXPORT void JNICALL Java_com_tarikfnaf13_omniplay_MainActivity_nativePickerMissing(JNIEnv*, jclass) {
  g_picker_missing = true;
}

extern "C" JNIEXPORT void JNICALL Java_com_tarikfnaf13_omniplay_MainActivity_nativeGamesImported(JNIEnv*, jclass, jint count) {
  g_imported += count;
}

namespace op::platform {

void pick_games() {
  auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
  auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
  if (!env || !activity) return;
  jclass cls = env->GetObjectClass(activity);
  jmethodID m = env->GetMethodID(cls, "pickGames", "()V");
  if (m) env->CallVoidMethod(activity, m);
  if (env->ExceptionCheck()) env->ExceptionClear();
  env->DeleteLocalRef(cls);
  env->DeleteLocalRef(activity);
}

int take_imported() { return g_imported.exchange(0); }
bool take_picker_missing() { return g_picker_missing.exchange(false); }

}  // namespace op::platform

#else

namespace op::platform {
void pick_games() {}
int take_imported() { return 0; }
bool take_picker_missing() { return false; }
}  // namespace op::platform

#endif
