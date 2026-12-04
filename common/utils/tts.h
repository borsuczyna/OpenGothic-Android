#pragma once

#include <string_view>

#ifdef __ANDROID__
#include <jni.h>
#endif

/// The speech synthesizer of the phone (android/java/org/opengothic/app/Tts.java). The game does not read anything
/// by itself: the mod mods/tts does it (the object `tts` of the mods, common/scripting/game/game_tts.cpp).
/// Does nothing on platforms without it.
namespace Tts {

#ifdef __ANDROID__
  void onLoad(JavaVM* vm, JNIEnv* env);   // from JNI_OnLoad: finds the class of the application
#endif

  /// Starts the synthesizer (the first call only), it needs a moment before it is ready
  void start();
  bool ready();

  /// Reads a text (UTF-8). Returns true when the line is being read.
  /// `character` is a number of the speaker (the voice of the NPC): the same speaker has the same pitch every time.
  /// `female`: 0 a man, 1 a woman; `speed` in percent.
  bool speak(std::string_view text, int character, bool female, int speed);
  void stop();
  bool speaking();
  }
