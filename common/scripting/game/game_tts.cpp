#include "scripting/gameapi.h"

#include "scripting/modjs.h"
#include "scripting/modutil.h"
#include "utils/tts.h"

using namespace Scripting;

namespace {

// a line of a dialogue that the mods are asked about now (dialog:line)
struct Line {
  bool open    = false;
  bool claimed = false;
  };

Line& line() {
  static Line l;
  return l;
  }

/// tts.start(): starts the speech synthesizer of the phone (it needs a moment). Nothing on a computer.
JSValue start(JSContext*, JSValueConst, int, JSValueConst*) {
  Tts::start();
  return JS_UNDEFINED;
  }

/// tts.isReady(): the synthesizer can read
JSValue isReady(JSContext* ctx, JSValueConst, int, JSValueConst*) {
  return JS_NewBool(ctx,Tts::ready());
  }

/// tts.speak(text, {voice, female, speed}) -> true when the text is being read. voice is a number (the same number: the
/// same pitch), female a woman's voice, speed in percent (50..200). The reading before it is cut.
/// While the mod handles dialog:line, a text that is being read takes the line: the game keeps the subtitle while it is read
/// and the recording of the line is silent.
JSValue speak(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
  if(argc<1)
    return JS_FALSE;
  const std::string text = js::str(ctx,argv[0]);
  int  voice  = 0;
  int  speed  = 100;
  bool female = false;
  if(argc>1 && JS_IsObject(argv[1])) {
    js::getInt (ctx,argv[1],"voice",voice);
    js::getInt (ctx,argv[1],"speed",speed);
    js::getBool(ctx,argv[1],"female",female);
    }
  const bool ok = Tts::speak(text,voice,female,speed);
  if(ok && line().open)
    line().claimed = true;
  return JS_NewBool(ctx,ok);
  }

JSValue stop(JSContext*, JSValueConst, int, JSValueConst*) {
  Tts::stop();
  return JS_UNDEFINED;
  }

JSValue speaking(JSContext* ctx, JSValueConst, int, JSValueConst*) {
  return JS_NewBool(ctx,Tts::speaking());
  }

}

bool game::dialogLine(std::string_view text, int voice, std::string_view speaker, bool isPlayer, bool recorded) {
  auto& host = ModHost::inst();
  if(!host.hasHandlers("dialog:line"))
    return false;
  line() = {true,false};
  host.emit("dialog:line",[&](JSContext* ctx) {
    JSValue o = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx,o,"text",    JS_NewString(ctx,gameToUtf8(text).c_str()));
    JS_SetPropertyStr(ctx,o,"speaker", JS_NewString(ctx,gameToUtf8(speaker).c_str()));
    JS_SetPropertyStr(ctx,o,"voice",   JS_NewInt32(ctx,voice));
    JS_SetPropertyStr(ctx,o,"player",  JS_NewBool(ctx,isPlayer));
    JS_SetPropertyStr(ctx,o,"recorded",JS_NewBool(ctx,recorded));
    return o;
    });
  const bool claimed = line().claimed;
  line() = {};
  return claimed;
  }

/// tts: the speech synthesizer of the phone (Android). On a computer `isReady()` is always false. The dialogues are read by
/// the mod mods/tts, which listens to dialog:line.
void game::installTts(JSContext* ctx) {
  JSValue global = JS_GetGlobalObject(ctx);
  JSValue tts    = JS_NewObject(ctx);
  js::fn(ctx,tts,"start",   start,   0);
  js::fn(ctx,tts,"isReady", isReady, 0);
  js::fn(ctx,tts,"speak",   speak,   2);
  js::fn(ctx,tts,"stop",    stop,    0);
  js::fn(ctx,tts,"speaking",speaking,0);
  JS_SetPropertyStr(ctx,global,"tts",tts);
  JS_FreeValue(ctx,global);
  }
