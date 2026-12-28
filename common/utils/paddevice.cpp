#include "paddevice.h"

#ifdef __ANDROID__

namespace {
JavaVM*   vm         = nullptr;
jclass    cls        = nullptr;
jmethodID connectedM = nullptr;
}

void PadDevice::onLoad(JavaVM* jvm, JNIEnv* env) {
  vm = jvm;
  jclass c = env->FindClass("org/opengothic/app/PadDevice");
  if(c!=nullptr) {
    cls        = static_cast<jclass>(env->NewGlobalRef(c));
    connectedM = env->GetStaticMethodID(cls,"connected","()Z");
    env->DeleteLocalRef(c);
    }
  if(env->ExceptionCheck())
    env->ExceptionClear();
  }

bool PadDevice::connected() {
  if(vm==nullptr || cls==nullptr || connectedM==nullptr)
    return false;

  JNIEnv* env      = nullptr;
  bool    attached = false;
  if(vm->GetEnv(reinterpret_cast<void**>(&env),JNI_VERSION_1_6)!=JNI_OK) {
    if(vm->AttachCurrentThread(&env,nullptr)!=JNI_OK)
      return false;
    attached = true;
    }

  bool ret = env->CallStaticBooleanMethod(cls,connectedM)==JNI_TRUE;
  if(env->ExceptionCheck()) {
    env->ExceptionClear();
    ret = false;
    }
  if(attached)
    vm->DetachCurrentThread();
  return ret;
  }

#endif
