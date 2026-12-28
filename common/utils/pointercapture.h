#pragma once

#ifdef __ANDROID__
#include <jni.h>

/// The pointer of a mouse is taken by the game: no arrow on the screen, only its moves (android/java/.../PointerCapture.java)
namespace PointerCapture {
  void onLoad(JavaVM* vm, JNIEnv* env);
  void set(bool on);
  }
#endif
