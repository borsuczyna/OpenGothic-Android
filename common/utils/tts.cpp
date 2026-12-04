#include "tts.h"

#include <algorithm>
#include <string>

#ifdef __ANDROID__
namespace {
// the line is read as the player sees it: no stage directions or double spaces
std::string clean(std::string_view s) {
  std::string out;
  bool space = true;
  for(char c:s) {
    if(c=='\r' || c=='\n' || c=='\t')
      c = ' ';
    if(c==' ') {
      if(space)
        continue;
      space = true;
      } else {
      space = false;
      }
    out.push_back(c);
    }
  while(!out.empty() && out.back()==' ')
    out.pop_back();
  return out;
  }
}

namespace {
JavaVM*   vm     = nullptr;
jclass    cls    = nullptr;
jmethodID speakM = nullptr;
jmethodID stopM  = nullptr;
jmethodID startM = nullptr;
jmethodID readyM = nullptr;
jmethodID isSpkM = nullptr;

struct Env {
  JNIEnv* env      = nullptr;
  bool    attached = false;
  Env() {
    if(vm==nullptr || cls==nullptr)
      return;
    if(vm->GetEnv(reinterpret_cast<void**>(&env),JNI_VERSION_1_6)!=JNI_OK) {
      if(vm->AttachCurrentThread(&env,nullptr)!=JNI_OK) {
        env = nullptr;
        return;
        }
      attached = true;
      }
    }
  ~Env() {
    if(env!=nullptr && env->ExceptionCheck())
      env->ExceptionClear();
    if(attached)
      vm->DetachCurrentThread();
    }
  };
}

void Tts::onLoad(JavaVM* jvm, JNIEnv* env) {
  vm = jvm;
  jclass c = env->FindClass("org/opengothic/app/Tts");
  if(c!=nullptr) {
    cls    = static_cast<jclass>(env->NewGlobalRef(c));
    speakM = env->GetStaticMethodID(cls,"speak","(Ljava/lang/String;IFF)Z");
    stopM  = env->GetStaticMethodID(cls,"stop","()V");
    startM = env->GetStaticMethodID(cls,"start","()V");
    readyM = env->GetStaticMethodID(cls,"isReady","()Z");
    isSpkM = env->GetStaticMethodID(cls,"isSpeaking","()Z");
    env->DeleteLocalRef(c);
    }
  if(env->ExceptionCheck())
    env->ExceptionClear();
  if(speakM==nullptr || stopM==nullptr || isSpkM==nullptr || startM==nullptr || readyM==nullptr)
    cls = nullptr;
  }

void Tts::start() {
  Env e;
  if(e.env!=nullptr)
    e.env->CallStaticVoidMethod(cls,startM);
  }

bool Tts::ready() {
  Env e;
  if(e.env==nullptr)
    return false;
  return e.env->CallStaticBooleanMethod(cls,readyM)==JNI_TRUE;
  }

bool Tts::speak(std::string_view text, int character, bool female, int speed) {
  const std::string line = clean(text);
  if(line.empty())
    return false;
  Env e;
  if(e.env==nullptr)
    return false;
  // every speaker has his own pitch (0.88 .. 1.12): the characters can be told apart
  const float pitch = 0.88f+float(unsigned(character)%9u)*0.03f;
  const float rate  = float(std::clamp(speed,50,200))/100.f;
  jstring     str   = e.env->NewStringUTF(line.c_str());
  if(str==nullptr)
    return false;
  const jboolean ok = e.env->CallStaticBooleanMethod(cls,speakM,str,jint(female ? 1 : 0),jfloat(pitch),jfloat(rate));
  e.env->DeleteLocalRef(str);
  return ok==JNI_TRUE;
  }

void Tts::stop() {
  Env e;
  if(e.env!=nullptr)
    e.env->CallStaticVoidMethod(cls,stopM);
  }

bool Tts::speaking() {
  Env e;
  if(e.env==nullptr)
    return false;
  return e.env->CallStaticBooleanMethod(cls,isSpkM)==JNI_TRUE;
  }
#else
void Tts::start() {}
bool Tts::ready() { return false; }
bool Tts::speak(std::string_view, int, bool, int) { return false; }
void Tts::stop() {}
bool Tts::speaking() { return false; }
#endif
