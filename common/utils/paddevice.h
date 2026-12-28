#pragma once

#ifdef __ANDROID__
#include <jni.h>

/// Is there a gamepad: asked of the system (org.opengothic.app.PadDevice), so the touch controls may hide before its first button
namespace PadDevice {
void onLoad(JavaVM* vm, JNIEnv* env);
bool connected();
}
#endif
