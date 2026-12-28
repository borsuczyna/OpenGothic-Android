#include "pointercapture.h"

#ifdef __ANDROID__

namespace {
JavaVM*   vm   = nullptr;
jclass    cls  = nullptr;
jmethodID setM = nullptr;
}

void PointerCapture::onLoad(JavaVM* jvm, JNIEnv* env) {
  vm = jvm;
  jclass c = env->FindClass("org/opengothic/app/PointerCapture");
  if(c!=nullptr) {
    cls  = static_cast<jclass>(env->NewGlobalRef(c));
    setM = env->GetStaticMethodID(cls,"set","(Z)V");
    env->DeleteLocalRef(c);
    }
  if(env->ExceptionCheck())
    env->ExceptionClear();
  }

void PointerCapture::set(bool on) {
  if(vm==nullptr || cls==nullptr || setM==nullptr)
    return;

  JNIEnv* env      = nullptr;
  bool    attached = false;
  if(vm->GetEnv(reinterpret_cast<void**>(&env),JNI_VERSION_1_6)!=JNI_OK) {
    if(vm->AttachCurrentThread(&env,nullptr)!=JNI_OK)
      return;
    attached = true;
    }

  env->CallStaticVoidMethod(cls,setM,jboolean(on ? JNI_TRUE : JNI_FALSE));
  if(env->ExceptionCheck())
    env->ExceptionClear();
  if(attached)
    vm->DetachCurrentThread();
  }

#endif
