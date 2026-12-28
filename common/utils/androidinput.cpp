#include "androidinput.h"

#ifdef OPENGOTHIC_TOUCH_UI

#ifdef __ANDROID__
#include <Tempest/AndroidApi>
#endif
#include <Tempest/Application>
#include <Tempest/Event>
#include <Tempest/Log>
#include <Tempest/Painter>
#include <Tempest/Utf8Iterator>
#include <Tempest/SystemApi>
#include <Tempest/Window>
#ifdef __ANDROID__
#include <android/input.h>
#include "pointercapture.h"
#endif

#include <algorithm>
#include <cmath>

#include "gothic.h"
#include "utils/versioninfo.h"
#include "resources.h"
#include "winpad.h"
#include "paddevice.h"
#include "scripting/modhost.h"

#include "touchassets.h"
#include "ui/mobiletexts.h"

using namespace Tempest;
using Mobile::Key;

namespace {

constexpr int      GlyphAlpha = 48; // pixels below this are considered a halo, not a part of the glyph
constexpr char     Section[]  = "MOBILE";
// places of the buttons of the HUD: <id>_x, <id>_y (permille+1, 0: not set), <id>_h (hidden), <id>_s (size step+1)
constexpr char     HudSection[] = "MOBILE_HUD";

// Files of android/assets/touch-icons, in the order of AndroidInput::Icon
const char* const IconFiles[AndroidInput::IconCount] = {
  "pause.png", "documents.png", "journal.png", "map.png", "inventory.png", "sneak.png", "jump.png",
  "attack.png", "attack_left.png", "attack_right.png", "block.png", "weapon.png",
  "target.png", "interact.png", "context.png", "shoot.png", "cast.png", "spells.png",
  "up.png", "down.png", "confirm.png", "back.png", "transfer.png", "use.png",
  "joystick_base.png", "joystick_thumb.png", "button.png", "button_pressed.png", "slot.png", "slot_selected.png",
  "bar_empty.png", "health.png", "mana.png", "oxygen.png", "lungs.png",
  "settings.png", "walk.png", "left.png", "right.png", "keyboard.png",
  "all.png", "weapons.png", "armor.png", "jewelry.png", "magic.png",
  "food.png", "potion.png", "documents.png", "misc.png",
  "use_new.png", "drop.png", "transfer_new.png", "up_new.png", "down_new.png", "inv_slot.png", "inv_slot_selected.png",
  "skip.png", "talk.png", "target_lock.png", "fast_forward.png", "save.png", "human.png", "transfer_all.png"
  };

const char* const SettingNames[Mobile::SettingCount] = {
  "buttons", "resolution", "shadows", "effects", "fps", "deadzone", "sensitivity", "vibration", "gui",
  "speed", "hudnumbers", "hudxp", "strafe", "autolock", "reflections", "padstyle", "rain", "wetground", "background", "opacity", "dialogsize", "g1barrier", "padhide"
  };

// Gives access to the dispatch functions of SystemApi
struct Dispatch : SystemApi {
  using SystemApi::dispatchKeyDown;
  using SystemApi::dispatchKeyUp;
  };

Event::KeyType keyType(Key key) {
  switch(key) {
    case Key::Up:         return Event::K_Up;
    case Key::Down:       return Event::K_Down;
    case Key::Left:       return Event::K_Left;
    case Key::Right:      return Event::K_Right;
    case Key::Action:     return Event::K_LControl;
    case Key::Jump:       return Event::K_LAlt;
    case Key::Weapon:     return Event::K_Space;
    case Key::Inventory:  return Event::K_Tab;
    case Key::Enter:      return Event::K_Return;
    case Key::Escape:     return Event::K_ESCAPE;
    case Key::Log:        return Event::K_L;
    case Key::Map:        return Event::K_M;
    case Key::One:        return Event::K_1;
    case Key::Two:        return Event::K_2;
    case Key::Three:      return Event::K_3;
    case Key::Four:       return Event::K_4;
    case Key::Five:       return Event::K_5;
    case Key::Six:        return Event::K_6;
    case Key::Seven:      return Event::K_7;
    case Key::Eight:      return Event::K_8;
    case Key::Nine:       return Event::K_9;
    case Key::Zero:       return Event::K_0;
    case Key::Walk:       return Event::K_LShift;
    case Key::StrafeLeft: return Event::K_A;
    case Key::StrafeRight:return Event::K_D;
    case Key::Status:     return Event::K_B;
    case Key::Backspace:  return Event::K_Back;
    case Key::Block:      return Event::K_Q;
    case Key::AttackLeft: return Event::K_Z;
    case Key::AttackRight:return Event::K_X;
    case Key::Sneak:      return Event::K_C;
    case Key::Count:      break;
    }
  return Event::K_NoKey;
  }

#ifdef __ANDROID__
Key translate(int32_t keyCode) {
  switch(keyCode) {
    case AKEYCODE_DPAD_UP:
    case AKEYCODE_W:
      return Key::Up;
    case AKEYCODE_DPAD_DOWN:
    case AKEYCODE_S:
      return Key::Down;
    case AKEYCODE_DPAD_LEFT:
      return Key::Left;
    case AKEYCODE_DPAD_RIGHT:
      return Key::Right;
    case AKEYCODE_A:
      return Key::StrafeLeft;
    case AKEYCODE_D:
      return Key::StrafeRight;
    case AKEYCODE_CTRL_LEFT:
    case AKEYCODE_E:
    case AKEYCODE_BUTTON_A:
      return Key::Action;
    case AKEYCODE_ALT_LEFT:
    case AKEYCODE_CTRL_RIGHT:
    case AKEYCODE_BUTTON_X:
      return Key::Jump;
    case AKEYCODE_SPACE:
    case AKEYCODE_BUTTON_Y:
      return Key::Weapon;
    case AKEYCODE_TAB:
      return Key::Inventory;
    case AKEYCODE_ENTER:
    case AKEYCODE_NUMPAD_ENTER:
    case AKEYCODE_BUTTON_START:
      return Key::Enter;
    case AKEYCODE_BACK:
    case AKEYCODE_ESCAPE:
    case AKEYCODE_BUTTON_B:
      return Key::Escape;
    case AKEYCODE_L:
    case AKEYCODE_N:
      return Key::Log;
    case AKEYCODE_M:
      return Key::Map;
    case AKEYCODE_SHIFT_LEFT:
    case AKEYCODE_SHIFT_RIGHT:
      return Key::Walk;
    case AKEYCODE_B:
      return Key::Status;
    case AKEYCODE_DEL:
      return Key::Backspace;
    case AKEYCODE_Q:
    case AKEYCODE_MOVE_END:
      return Key::Block;
    case AKEYCODE_C:
    case AKEYCODE_X:
      return Key::Sneak;
    case AKEYCODE_FORWARD_DEL:
      return Key::AttackLeft;
    case AKEYCODE_PAGE_DOWN:
      return Key::AttackRight;
    case AKEYCODE_0:
      return Key::Zero;
    default:
      break;
    }
  if(AKEYCODE_1<=keyCode && keyCode<=AKEYCODE_9)
    return Key(int(Key::One)+keyCode-AKEYCODE_1);
  return Key::Count;
  }
#endif

int nextValue(int setting, int value) {
  switch(setting) {
    case Mobile::SettingOpacity:
      return value>=100 ? 20 : value+20;
    case Mobile::SettingDialogSize:
      return value>=150 ? 50 : value+10;
    case Mobile::SettingBarrier:
      return value ? 0 : 1;
    case Mobile::SettingButtons:
      return value<60 ? 60 : value<80 ? 80 : value<100 ? 100 : value<120 ? 120 : value<140 ? 140 : 60;
    case Mobile::SettingResolution:
      return value==25 ? 50 : value==50 ? 75 : value==75 ? 100 : 25;
    case Mobile::SettingShadows:
      return value==0 ? 128 : value==128 ? 256 : value==256 ? 512 :
             value==512 ? 1024 : value==1024 ? 2048 : 0;
    case Mobile::SettingEffects:
      return value ? 0 : 1;
    case Mobile::SettingFps:
      return value==30 ? 45 : value==45 ? 60 : 30;
    case Mobile::SettingDeadzone:
      return value>=40 ? 15 : (value/5+1)*5;
    case Mobile::SettingSensitivity:
      return value>=180 ? 60 : value+20;
    case Mobile::SettingVibration:
      return value ? 0 : 1;
    case Mobile::SettingGui:
      return value>=160 ? 60 : value+10;
    case Mobile::SettingSpeed:
      return value>=300 ? 100 : value+50;
    case Mobile::SettingHudNumbers:
    case Mobile::SettingHudXp:
    case Mobile::SettingStrafe:
    case Mobile::SettingAutoLock:
    case Mobile::SettingReflections:
    case Mobile::SettingPadStyle:
      return value ? 0 : 1;
    case Mobile::SettingPadHide:
      return value>=2 ? 0 : value+1;
    case Mobile::SettingRain:
      return value>=3 ? 0 : value+1;
    case Mobile::SettingWetGround:
      return value>=2 ? 0 : value+1;
    case Mobile::SettingBackground:
      return value ? 0 : 1;
    }
  return value;
  }

std::string settingText(int setting, const std::string& label, int lang) {
  const int value = Gothic::settingsGetI(Section,SettingNames[setting]);
  // "the name: the value", both in the language of the settings
  auto both = [lang](const char* name, const char* val) {
    return std::string(Mobile::text(lang,name))+": "+Mobile::text(lang,val);
    };
  if(setting==Mobile::SettingBarrier)
    return both("G1 magic barrier",value ? "ON" : "OFF");
  if(setting==Mobile::SettingEffects)
    return both("SSAO effects",value ? "ON" : "OFF");
  if(setting==Mobile::SettingVibration)
    return both("Vibration",value ? "ON" : "OFF");
  if(setting==Mobile::SettingHudNumbers)
    return both("HP/Mana numbers",value ? "ON" : "OFF");
  if(setting==Mobile::SettingHudXp)
    return both("XP counter",value ? "ON" : "OFF");
  if(setting==Mobile::SettingStrafe)
    return both("Step buttons",value ? "ON" : "OFF");
  if(setting==Mobile::SettingPadStyle)
    return both("Gamepad movement",value ? "Touch style" : "Diagonal");
  if(setting==Mobile::SettingPadHide)
    return both("Touch buttons with a gamepad",value<=0 ? "shown" : value==1 ? "hide by themselves" : "never");
  if(setting==Mobile::SettingReflections)
    return both("Water reflections",value ? "ON" : "sky only");
  if(setting==Mobile::SettingRain)
    return both("Rain",value<=0 ? "OFF" : value==1 ? "light" : value==2 ? "normal" : "heavy");
  if(setting==Mobile::SettingWetGround)
    return both("Wet ground",value<=0 ? "OFF" : value==1 ? "darker only" : "reflections");
  if(setting==Mobile::SettingAutoLock)
    return both("Auto lock on weapon draw",value ? "ON" : "OFF");
  if(setting==Mobile::SettingBackground)
    return both("Game in the background",value ? "ON" : "OFF");
  if(setting==Mobile::SettingSpeed)
    return label+"   "+std::to_string(value/100)+"."+std::to_string(value%100/10)+"x";

  std::string ret = label+"   "+std::to_string(value);
  const bool percent = setting==Mobile::SettingButtons || setting==Mobile::SettingResolution ||
                       setting==Mobile::SettingDeadzone || setting==Mobile::SettingSensitivity ||
                       setting==Mobile::SettingOpacity || setting==Mobile::SettingDialogSize || setting==Mobile::SettingGui;
  if(percent)
    ret += "%";
  return ret;
  }

void fill(Painter& p, const Mobile::Rect& r, const Color& color) {
  p.setBrush(Brush(color));
  p.drawRect(int(r.x),int(r.y),int(r.w),int(r.h));
  }

void stroke(Painter& p, float x0, float y0, float x1, float y1, float thickness, const Color& color) {
  const float dx  = x1-x0;
  const float dy  = y1-y0;
  const float len = std::max(0.001f,std::sqrt(dx*dx+dy*dy));
  const float nx  = -dy/len*thickness/2;
  const float ny  =  dx/len*thickness/2;
  p.setBrush(Brush(color));
  p.drawTriangle(x0+nx,y0+ny,0.f,0.f, x0-nx,y0-ny,0.f,0.f, x1+nx,y1+ny,0.f,0.f);
  p.drawTriangle(x1+nx,y1+ny,0.f,0.f, x0-nx,y0-ny,0.f,0.f, x1-nx,y1-ny,0.f,0.f);
  }

/// the width of a text in the font, its letters (UTF-8) and not its bytes
int textWidth(Font& font, const std::string& label) {
  int pen = 0;
  Utf8Iterator it(label);
  while(it.hasData())
    pen += font.letterGeometry(it.next()).advance.x;
  return pen;
  }

void disc(Painter& p, float cx, float cy, float radius, const Color& color) {
  p.setBrush(Brush(color));
  for(int i=0; i<24; ++i) {
    const float t0 = float(i)*float(M_PI)/12.f, t1 = float(i+1)*float(M_PI)/12.f+0.02f;
    p.drawTriangle(cx,cy,0.f,0.f, cx+std::cos(t0)*radius,cy+std::sin(t0)*radius,0.f,0.f, cx+std::cos(t1)*radius,cy+std::sin(t1)*radius,0.f,0.f);
    }
  }

/// A switch: a rounded bar and a knob that sits on the right when it is on
void toggleSwitch(Painter& p, float x, float y, float w, float h, bool on, float alpha) {
  const Color bar = on ? Color(0.80f,0.58f,0.20f,0.95f*alpha) : Color(0.20f,0.18f,0.16f,0.95f*alpha);
  const float rad = h/2;
  disc(p,x+rad,y+rad,rad,bar);
  disc(p,x+w-rad,y+rad,rad,bar);
  fill(p,{x+rad,y,w-2*rad,h},bar);
  const float kr = rad-std::max(2.f,h*0.14f);
  disc(p,on ? x+w-rad : x+rad,y+rad,kr,on ? Color(1.f,0.93f,0.72f,alpha) : Color(0.55f,0.52f,0.47f,alpha));
  }

/// A row of the settings: the name on the left, the value on the right, or a switch for the ones that are on or off
struct SettingView {
  std::string name, value;
  int         toggle = -1;   // -1 no switch, 0 off, 1 on
  };

SettingView settingView(int setting, const std::string& label, int lang) {
  SettingView v;
  const std::string text = settingText(setting,label,lang);
  size_t at  = text.find(": ");
  size_t len = 2;
  if(at==std::string::npos) {
    at  = text.rfind("   ");
    len = 3;
    }
  if(at==std::string::npos) {
    v.name = text;
    } else {
    v.name  = text.substr(0,at);
    v.value = text.substr(at+len);
    }
  switch(setting) {
    case Mobile::SettingEffects:
    case Mobile::SettingVibration:
    case Mobile::SettingHudNumbers:
    case Mobile::SettingHudXp:
    case Mobile::SettingStrafe:
    case Mobile::SettingAutoLock:
    case Mobile::SettingBarrier:
    case Mobile::SettingBackground:
      v.toggle = Gothic::settingsGetI(Section,SettingNames[setting])!=0 ? 1 : 0;
      break;
    }
  return v;
  }

/// align: -1 on the left edge of the rectangle, 1 on the right edge, 0 in the middle
void drawAligned(Painter& p, Font& font, const Mobile::Rect& r, const std::string& label, const Color& color, int align, float pad);

/// Dark button with a light border
void frame(Painter& p, const Mobile::Rect& r, float border, bool active, bool enabled=true) {
  const float a = enabled ? 1.f : 0.45f;
  fill(p,r,active ? Color(0.80f,0.72f,0.55f,0.95f*a) : Color(0.52f,0.52f,0.52f,0.9f*a));
  fill(p,{r.x+border,r.y+border,r.w-2*border,r.h-2*border},
       active ? Color(0.22f,0.18f,0.10f,0.96f*a) : Color(0.03f,0.04f,0.05f,0.92f*a));
  }

void setFontSize(Painter& p, Font& font, float size) {
  font.setPixelSize(size);
  p.setFont(font);
  }

/// Centers the visible part of the text, not the line box. The text is drawn from its baseline.
void drawCentered(Painter& p, Font& font, const Mobile::Rect& r, const std::string& label,
                  const Color& color = Color(1.f,1.f,1.f)) {
  int pen = 0, left = 0, right = 0, top = 0, bottom = 0;
  bool any = false;
  // the letters of UTF-8 (Polish, Cyrillic of the settings), not its bytes
  Utf8Iterator it(label);
  while(it.hasData()) {
    const char32_t ch = it.next();
    const auto g = font.letterGeometry(ch);
    if(!g.size.isEmpty()) {
      const int l = pen+g.dpos.x;
      const int t = -g.dpos.y;
      if(!any) {
        left = l; right = l+g.size.w; top = t; bottom = t-g.size.h;
        any  = true;
        } else {
        left   = std::min(left,l);
        right  = std::max(right,l+g.size.w);
        top    = std::max(top,t);
        bottom = std::min(bottom,t-g.size.h);
        }
      }
    pen += g.advance.x;
    }
  if(!any)
    return;

  p.setBrush(Brush(color));
  p.drawText(int(r.x+(r.w-float(right-left))/2)-left,int(r.y+(r.h-float(top-bottom))/2)+top,label);
  }

void drawAligned(Painter& p, Font& font, const Mobile::Rect& r, const std::string& label, const Color& color, int align, float pad) {
  const float w = float(textWidth(font,label));
  Mobile::Rect t = r;
  t.w = w;
  t.x = align<0 ? r.x+pad : align>0 ? r.x+r.w-pad-w : r.x+(r.w-w)/2;
  drawCentered(p,font,t,label,color);
  }

}

AndroidInput::Preferences AndroidInput::preferences() {
  // read several times in every frame (the controls, the scale of the interface): ~30 lookups of the ini by the name each
  // time, 5% of the time of a frame. Kept until the settings change.
  static Preferences cached;
  static uint64_t    cachedGen = 0;
  if(cachedGen==Gothic::settingsGeneration())
    return cached;
  cached    = readPreferences();
  cachedGen = Gothic::settingsGeneration();
  return cached;
  }

AndroidInput::Preferences AndroidInput::readPreferences() {
  Preferences ret;
  if(Gothic::settingsGetI(Section,"version")==0)
    return ret;
  if(!Gothic::settingsGetS(Section,"opacity").empty())
    ret.opacity = std::clamp(Gothic::settingsGetI(Section,"opacity"),20,100);
  if(!Gothic::settingsGetS(Section,"dialogsize").empty())
    ret.dialogsize = std::clamp(Gothic::settingsGetI(Section,"dialogsize"),50,150);
  if(!Gothic::settingsGetS(Section,SettingNames[Mobile::SettingPadHide]).empty())
    ret.padHide = std::clamp(Gothic::settingsGetI(Section,SettingNames[Mobile::SettingPadHide]),0,2);
  ret.buttons     = Gothic::settingsGetI(Section,SettingNames[Mobile::SettingButtons]);
  ret.resolution  = Gothic::settingsGetI(Section,SettingNames[Mobile::SettingResolution]);
  ret.shadows     = Gothic::settingsGetI(Section,SettingNames[Mobile::SettingShadows]);
  ret.effects     = Gothic::settingsGetI(Section,SettingNames[Mobile::SettingEffects]);
  ret.fps         = Gothic::settingsGetI(Section,SettingNames[Mobile::SettingFps]);
  ret.deadzone    = Gothic::settingsGetI(Section,SettingNames[Mobile::SettingDeadzone]);
  ret.sensitivity = Gothic::settingsGetI(Section,SettingNames[Mobile::SettingSensitivity]);
  if(Gothic::settingsGetI(Section,"version")>=2)
    ret.vibration = Gothic::settingsGetI(Section,SettingNames[Mobile::SettingVibration]);
  if(Gothic::settingsGetI(Section,"version")>=3)
    ret.gui = std::clamp(Gothic::settingsGetI(Section,SettingNames[Mobile::SettingGui]),50,200);
  if(Gothic::settingsGetI(Section,"version")>=4)
    ret.speed = std::clamp(Gothic::settingsGetI(Section,SettingNames[Mobile::SettingSpeed]),100,300);
  if(Gothic::settingsGetI(Section,"version")>=5) {
    ret.hudNumbers = Gothic::settingsGetI(Section,SettingNames[Mobile::SettingHudNumbers])!=0 ? 1 : 0;
    ret.hudXp      = Gothic::settingsGetI(Section,SettingNames[Mobile::SettingHudXp])!=0 ? 1 : 0;
    }
  if(Gothic::settingsGetI(Section,"version")>=6)
    ret.strafe = Gothic::settingsGetI(Section,SettingNames[Mobile::SettingStrafe])!=0 ? 1 : 0;
  if(Gothic::settingsGetI(Section,"version")>=7)
    ret.autoLock = Gothic::settingsGetI(Section,SettingNames[Mobile::SettingAutoLock])!=0 ? 1 : 0;
  if(Gothic::settingsGetI(Section,"version")>=8)
    ret.reflections = Gothic::settingsGetI(Section,SettingNames[Mobile::SettingReflections])!=0 ? 1 : 0;
  if(Gothic::settingsGetI(Section,"version")>=9)
    ret.padStyle = Gothic::settingsGetI(Section,SettingNames[Mobile::SettingPadStyle])!=0 ? 1 : 0;
  if(Gothic::settingsGetI(Section,"version")>=10)
    ret.rain = std::clamp(Gothic::settingsGetI(Section,SettingNames[Mobile::SettingRain]),0,3);
  if(Gothic::settingsGetI(Section,"version")>=11)
    ret.wetGround = std::clamp(Gothic::settingsGetI(Section,SettingNames[Mobile::SettingWetGround]),0,2);
  if(Gothic::settingsGetI(Section,"version")>=12)
    ret.background = Gothic::settingsGetI(Section,SettingNames[Mobile::SettingBackground])!=0 ? 1 : 0;
  return ret;
  }

void AndroidInput::Controller::bind() {
  if(Gothic::settingsGetI(Section,"version")==0) {
    const Preferences def;
    Gothic::settingsSetI(Section,SettingNames[Mobile::SettingButtons],    def.buttons);
    Gothic::settingsSetI(Section,SettingNames[Mobile::SettingResolution], def.resolution);
    Gothic::settingsSetI(Section,SettingNames[Mobile::SettingShadows],    def.shadows);
    Gothic::settingsSetI(Section,SettingNames[Mobile::SettingEffects],    def.effects);
    Gothic::settingsSetI(Section,SettingNames[Mobile::SettingFps],        def.fps);
    Gothic::settingsSetI(Section,SettingNames[Mobile::SettingDeadzone],   def.deadzone);
    Gothic::settingsSetI(Section,SettingNames[Mobile::SettingSensitivity],def.sensitivity);
    Gothic::settingsSetI(Section,SettingNames[Mobile::SettingVibration],  def.vibration);
    Gothic::settingsSetI(Section,SettingNames[Mobile::SettingGui],        def.gui);
    Gothic::settingsSetI(Section,SettingNames[Mobile::SettingSpeed],      def.speed);
    Gothic::settingsSetI(Section,SettingNames[Mobile::SettingHudNumbers], def.hudNumbers);
    Gothic::settingsSetI(Section,SettingNames[Mobile::SettingHudXp],      def.hudXp);
    Gothic::settingsSetI(Section,SettingNames[Mobile::SettingStrafe],     def.strafe);
    Gothic::settingsSetI(Section,SettingNames[Mobile::SettingAutoLock],   def.autoLock);
    Gothic::settingsSetI(Section,SettingNames[Mobile::SettingReflections],def.reflections);
    Gothic::settingsSetI(Section,SettingNames[Mobile::SettingPadStyle],   def.padStyle);
    Gothic::settingsSetI(Section,SettingNames[Mobile::SettingRain],       def.rain);
    Gothic::settingsSetI(Section,SettingNames[Mobile::SettingWetGround],  def.wetGround);
    Gothic::settingsSetI(Section,SettingNames[Mobile::SettingBackground], def.background);
    Gothic::settingsSetI(Section,"version",12);
    Gothic::flushSettings();
    } else
  if(Gothic::settingsGetI(Section,"version")<12) {
    // settings saved before the vibration, the scale of the interface, the fast forward, the side steps and the auto lock were added
    const Preferences def;
    const int version = Gothic::settingsGetI(Section,"version");
    if(version<2)
      Gothic::settingsSetI(Section,SettingNames[Mobile::SettingVibration],def.vibration);
    if(version<3)
      Gothic::settingsSetI(Section,SettingNames[Mobile::SettingGui],def.gui);
    if(version<4)
      Gothic::settingsSetI(Section,SettingNames[Mobile::SettingSpeed],def.speed);
    if(version<5) {
      Gothic::settingsSetI(Section,SettingNames[Mobile::SettingHudNumbers],def.hudNumbers);
      Gothic::settingsSetI(Section,SettingNames[Mobile::SettingHudXp],def.hudXp);
      }
    // the side step buttons were always there: they stay until the player switches them off
    if(version<6)
      Gothic::settingsSetI(Section,SettingNames[Mobile::SettingStrafe],def.strafe);
    // the lock of the target by itself is off until the player switches it on
    if(version<7)
      Gothic::settingsSetI(Section,SettingNames[Mobile::SettingAutoLock],def.autoLock);
    // the reflections of the water were always on (the screen space): they stay until the player switches them off
    if(version<8)
      Gothic::settingsSetI(Section,SettingNames[Mobile::SettingReflections],def.reflections);
    // the left stick keeps walking where it points
    if(version<9)
      Gothic::settingsSetI(Section,SettingNames[Mobile::SettingPadStyle],def.padStyle);
    // the rain of the original game is on (the normal one)
    if(version<10)
      Gothic::settingsSetI(Section,SettingNames[Mobile::SettingRain],def.rain);
    // the wet ground after the rain: the reflections are on
    if(version<11)
      Gothic::settingsSetI(Section,SettingNames[Mobile::SettingWetGround],def.wetGround);
    // the game ends when the player leaves it, as before, until he switches the background on
    if(version<12)
      Gothic::settingsSetI(Section,SettingNames[Mobile::SettingBackground],def.background);
    Gothic::settingsSetI(Section,"version",12);
    Gothic::flushSettings();
    }
  if(Gothic::settingsGetS(Section,"opacity").empty())
    Gothic::settingsSetI(Section,"opacity",100);
  if(Gothic::settingsGetS(Section,"dialogsize").empty())
    Gothic::settingsSetI(Section,"dialogsize",90);
  if(Gothic::settingsGetS(Section,SettingNames[Mobile::SettingPadHide]).empty())
    Gothic::settingsSetI(Section,SettingNames[Mobile::SettingPadHide],Preferences().padHide);
  loadHudPlaces();

#ifdef __ANDROID__
  AndroidApi::setInputHandler([](AInputEvent* event, void* user) {
    return static_cast<Controller*>(user)->onInput(event);
    },this);
#endif
  }

void AndroidInput::Controller::unbind() {
#ifdef __ANDROID__
  PointerCapture::set(false);
  AndroidApi::setInputHandler(nullptr,nullptr);
#endif
  if(paused) {
    Gothic::inst().popPause();
    paused = false;
    }
  }

void AndroidInput::Controller::cancel() {
  controls.resetPointers();
  padState = PadState();
  pad.reset();
  mouse.reset();
  deskState.buttons = 0;
  deskState.backKey = false;
  deskState.known   = false;
  }

#ifdef __ANDROID__
namespace {

/// the flags of the source are unsigned in the NDK
bool hasSource(int32_t source, uint32_t mask) {
  return (uint32_t(source) & mask)==mask;
  }

/// Android gives a keyboard with arrows (Bluetooth, USB) the source KEYBOARD|DPAD: its arrows walk and turn, as before the
/// gamepad was handled (0.8.3). A keyboard never has the source GAMEPAD; a D-pad alone (no keyboard) is a gamepad's
bool isPadSource(int32_t source) {
  if(hasSource(source,uint32_t(AINPUT_SOURCE_GAMEPAD)))
    return true;
  return hasSource(source,uint32_t(AINPUT_SOURCE_DPAD)) && !hasSource(source,uint32_t(AINPUT_SOURCE_KEYBOARD));
  }

/// The buttons that only a gamepad has; the D-pad is a gamepad's only when the source says so (a keyboard has the arrows too)
bool padButton(int32_t keyCode, int32_t source, Mobile::Pad& out, int& trigger) {
  trigger = 0;
  switch(keyCode) {
    case AKEYCODE_BUTTON_A:      out = Mobile::Pad::A;           return true;
    case AKEYCODE_BUTTON_B:      out = Mobile::Pad::B;           return true;
    case AKEYCODE_BUTTON_X:      out = Mobile::Pad::X;           return true;
    case AKEYCODE_BUTTON_Y:      out = Mobile::Pad::Y;           return true;
    case AKEYCODE_BUTTON_L1:     out = Mobile::Pad::LeftBumper;  return true;
    case AKEYCODE_BUTTON_R1:     out = Mobile::Pad::RightBumper; return true;
    case AKEYCODE_BUTTON_THUMBL: out = Mobile::Pad::LeftStick;   return true;
    case AKEYCODE_BUTTON_THUMBR: out = Mobile::Pad::RightStick;  return true;
    case AKEYCODE_BUTTON_START: out = Mobile::Pad::Start;       return true;
    case AKEYCODE_BUTTON_SELECT:
    case AKEYCODE_BUTTON_MODE:   out = Mobile::Pad::Select;      return true;
    case AKEYCODE_BUTTON_L2:     out = Mobile::Pad::A; trigger = -1; return true;
    case AKEYCODE_BUTTON_R2:     out = Mobile::Pad::A; trigger = +1; return true;
    case AKEYCODE_DPAD_UP:       out = Mobile::Pad::DpadUp;      return isPadSource(source);
    case AKEYCODE_DPAD_DOWN:     out = Mobile::Pad::DpadDown;    return isPadSource(source);
    case AKEYCODE_DPAD_LEFT:     out = Mobile::Pad::DpadLeft;    return isPadSource(source);
    case AKEYCODE_DPAD_RIGHT:    out = Mobile::Pad::DpadRight;   return isPadSource(source);
    default:
      break;
    }
  return false;
  }

}

void AndroidInput::Controller::pushPadAxes() {
  const auto& s = padState;
  pad.axes(s.lx,s.ly,s.rx,s.ry,std::max(s.lt,s.keyLt ? 1.f : 0.f),std::max(s.rt,s.keyRt ? 1.f : 0.f));
  static const Mobile::Pad dpad[4] = {Mobile::Pad::DpadUp,Mobile::Pad::DpadDown,Mobile::Pad::DpadLeft,Mobile::Pad::DpadRight};
  for(size_t i=0; i<4; ++i)
    pad.button(dpad[i],s.dpadKey[i] || s.dpadHat[i]);
  }

int32_t AndroidInput::Controller::onPadKey(AInputEvent* e) {
  Mobile::Pad button = Mobile::Pad::A;
  int         trigger = 0;
  const int32_t code = AKeyEvent_getKeyCode(e);
  if(!padButton(code,AInputEvent_getSource(e),button,trigger))
    return 0;

  const bool down = AKeyEvent_getAction(e)==AKEY_EVENT_ACTION_DOWN;
  if(AKeyEvent_getRepeatCount(e)!=0)
    return 1;
  if(trigger!=0) {
    (trigger<0 ? padState.keyLt : padState.keyRt) = down;
    } else
  if(code==AKEYCODE_DPAD_UP || code==AKEYCODE_DPAD_DOWN || code==AKEYCODE_DPAD_LEFT || code==AKEYCODE_DPAD_RIGHT) {
    const size_t i = code==AKEYCODE_DPAD_UP ? 0 : code==AKEYCODE_DPAD_DOWN ? 1 : code==AKEYCODE_DPAD_LEFT ? 2 : 3;
    padState.dpadKey[i] = down;
    } else {
    pad.button(button,down);
    }
  pushPadAxes();
  return 1;
  }

int32_t AndroidInput::Controller::onPadMotion(AInputEvent* e) {
  if((AMotionEvent_getAction(e) & AMOTION_EVENT_ACTION_MASK)!=AMOTION_EVENT_ACTION_MOVE)
    return 1;
  auto axis = [&](int32_t id) { return AMotionEvent_getAxisValue(e,id,0); };
  auto& s = padState;
  s.lx = axis(AMOTION_EVENT_AXIS_X);
  s.ly = axis(AMOTION_EVENT_AXIS_Y);
  // the right stick of the common pads (Xbox, DualShock/DualSense, Switch) is Z/RZ; RX/RY are the triggers of some of them
  s.rx = axis(AMOTION_EVENT_AXIS_Z);
  s.ry = axis(AMOTION_EVENT_AXIS_RZ);
  s.lt = std::max(axis(AMOTION_EVENT_AXIS_LTRIGGER),axis(AMOTION_EVENT_AXIS_BRAKE));
  s.rt = std::max(axis(AMOTION_EVENT_AXIS_RTRIGGER),axis(AMOTION_EVENT_AXIS_GAS));
  const float hx = axis(AMOTION_EVENT_AXIS_HAT_X);
  const float hy = axis(AMOTION_EVENT_AXIS_HAT_Y);
  s.dpadHat = {hy<-0.5f, hy>0.5f, hx<-0.5f, hx>0.5f};
  pushPadAxes();
  return 1;
  }

/// A keyboard or a mouse is used: the touch controls go away, unless the screen has just been touched (a player may walk with a
/// keyboard and turn the camera with a finger). A touch brings them back, see onInput
void AndroidInput::Controller::useDesk(uint64_t sinceTouch) {
  if(controls.isDesk())
    return;
  if(deskState.touchAt!=0 && Application::tickCount()-deskState.touchAt<sinceTouch)
    return;
  Log::i("input: a keyboard or a mouse, the touch controls are hidden");
  controls.desk(true);
  }

void AndroidInput::Controller::mouseButtons(float x, float y) {
  const uint32_t mask = deskState.buttons | (deskState.backKey ? uint32_t(Mobile::Mouse::Right) : 0u);
  mouse.state(controls,mask,x,y,Application::tickCount());
  }

/// The pointer belongs to the game only while a mouse plays the hero
void AndroidInput::Controller::updateCapture() {
  const bool want = deskState.mouse && controls.isDesk() && controls.playing();
  if(want==deskState.captured)
    return;
  deskState.captured = want;
  deskState.known    = false;
  PointerCapture::set(want);
  }

int32_t AndroidInput::Controller::onMouse(AInputEvent* e) {
  const int32_t source   = AInputEvent_getSource(e);
  const int32_t action   = AMotionEvent_getAction(e) & AMOTION_EVENT_ACTION_MASK;
  const bool    relative = hasSource(source,uint32_t(AINPUT_SOURCE_MOUSE_RELATIVE));   // captured: x and y are moves
  const bool    touchpad = hasSource(source,uint32_t(AINPUT_SOURCE_TOUCHPAD));         // captured: x and y are places on the pad
  const float   x        = AMotionEvent_getX(e,0);
  const float   y        = AMotionEvent_getY(e,0);
  auto&         s        = deskState;

  s.mouse = true;
  useDesk(1000);

  if(action==AMOTION_EVENT_ACTION_SCROLL) {
    mouse.wheel(controls,AMotionEvent_getAxisValue(e,AMOTION_EVENT_AXIS_VSCROLL,0));
    return 1;
    }
  if(action==AMOTION_EVENT_ACTION_CANCEL) {
    s.buttons = 0;
    s.known   = false;
    controls.resetPointers();
    mouse.reset();
    return 1;
    }

  if(relative) {
    s.known = false;
    // Android puts more moves in one event: the older ones are its history
    float dx = x, dy = y;
    for(size_t i=0; i<AMotionEvent_getHistorySize(e); ++i) {
      dx += AMotionEvent_getHistoricalX(e,0,i);
      dy += AMotionEvent_getHistoricalY(e,0,i);
      }
    mouse.look(dx,dy);
    } else {
    const int32_t finger = AMotionEvent_getPointerId(e,0);
    const bool    single = !touchpad || (AMotionEvent_getPointerCount(e)==1 && action==AMOTION_EVENT_ACTION_MOVE);
    if(s.known && single && s.finger==finger) {
      const float k = touchpad ? 0.5f : 1.f;
      mouse.look((x-s.lastX)*k,(y-s.lastY)*k);
      }
    s.known  = action!=AMOTION_EVENT_ACTION_HOVER_EXIT && (!touchpad || action!=AMOTION_EVENT_ACTION_UP);
    s.finger = finger;
    s.lastX  = x;
    s.lastY  = y;
    }

  const int32_t state = AMotionEvent_getButtonState(e);
  s.buttons = 0;
  if((state & AMOTION_EVENT_BUTTON_PRIMARY)!=0)
    s.buttons |= Mobile::Mouse::Left;
  if((state & (AMOTION_EVENT_BUTTON_SECONDARY|AMOTION_EVENT_BUTTON_BACK))!=0)
    s.buttons |= Mobile::Mouse::Right;
  if((state & AMOTION_EVENT_BUTTON_TERTIARY)!=0)
    s.buttons |= Mobile::Mouse::Middle;
  // a pointer that is down without a button (a tap on a touchpad on some systems) is a click
  if(!relative && !touchpad && state==0 && (action==AMOTION_EVENT_ACTION_DOWN || action==AMOTION_EVENT_ACTION_MOVE))
    s.buttons |= Mobile::Mouse::Left;
  mouseButtons(x,y);
  return 1;
  }

int32_t AndroidInput::Controller::onInput(AInputEvent* e) {
  if(AInputEvent_getType(e)==AINPUT_EVENT_TYPE_KEY) {
    if(onPadKey(e))
      return 1;
    const int32_t code   = AKeyEvent_getKeyCode(e);
    const int32_t source = AInputEvent_getSource(e);
    const bool    down   = AKeyEvent_getAction(e)==AKEY_EVENT_ACTION_DOWN;
    const bool    first  = AKeyEvent_getRepeatCount(e)==0;

    // the right or the side button of a mouse, some systems say it as a key (too)
    if((code==AKEYCODE_BACK || code==AKEYCODE_FORWARD) &&
       (hasSource(source,uint32_t(AINPUT_SOURCE_MOUSE)) || hasSource(source,uint32_t(AINPUT_SOURCE_MOUSE_RELATIVE)))) {
      if(code==AKEYCODE_BACK && first) {
        deskState.backKey = down;
        mouseButtons(deskState.lastX,deskState.lastY);
        }
      return 1;
      }

    if(controls.typing()) {
      // a field of text has the focus: the letters are letters, not the keys of the game
      const int32_t meta = AKeyEvent_getMetaState(e);
      const auto    ch   = Mobile::textFromKey(code,(meta & AMETA_SHIFT_ON)!=0,(meta & AMETA_CAPS_LOCK_ON)!=0,
                                               (meta & AMETA_ALT_RIGHT_ON)!=0);
      if(ch!=0) {
        useDesk(0);
        if(down)
          controls.text(ch);
        return 1;
        }
      if(code==AKEYCODE_DEL && !first) {
        if(down)
          controls.tapKey(Key::Backspace);
        return 1;
        }
      }

    if(code==AKEYCODE_F5 || code==AKEYCODE_T) {
      useDesk(10000);
      if(down && first && controls.playing())
        controls.padSpecial(code==AKEYCODE_F5 ? Mobile::Special::QuickSave : Mobile::Special::Target);
      return 1;
      }

    const auto key = translate(code);
    if(key==Key::Count)
      return 0;
    // "back" is a gesture or a button of every phone
    if(code!=AKEYCODE_BACK && hasSource(source,uint32_t(AINPUT_SOURCE_KEYBOARD)))
      useDesk(10000);
    if(first)
      controls.physical(key,down);
    return 1;
    }
  if(AInputEvent_getType(e)!=AINPUT_EVENT_TYPE_MOTION)
    return 0;

  // The sticks and the triggers of a gamepad are motion with axes, not touches: they must never move a pointer
  const int32_t source = AInputEvent_getSource(e);
  if(hasSource(source,uint32_t(AINPUT_SOURCE_JOYSTICK)) && !hasSource(source,uint32_t(AINPUT_SOURCE_TOUCHSCREEN)))
    return onPadMotion(e);
  if(!hasSource(source,uint32_t(AINPUT_SOURCE_TOUCHSCREEN)) &&
     (hasSource(source,uint32_t(AINPUT_SOURCE_MOUSE)) || hasSource(source,uint32_t(AINPUT_SOURCE_MOUSE_RELATIVE)) ||
      hasSource(source,uint32_t(AINPUT_SOURCE_TOUCHPAD))))
    return onMouse(e);

  deskState.touchAt = Application::tickCount();
  const int32_t action = AMotionEvent_getAction(e);
  const int32_t masked = action & AMOTION_EVENT_ACTION_MASK;
  const size_t  index  = size_t((action & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK)
                                >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT);
  const size_t  count  = AMotionEvent_getPointerCount(e);

  if(masked==AMOTION_EVENT_ACTION_CANCEL || masked==AMOTION_EVENT_ACTION_OUTSIDE) {
    controls.resetPointers();
    return 1;
    }

  if(masked==AMOTION_EVENT_ACTION_MOVE) {
    for(size_t i=0; i<count; ++i)
      controls.move(AMotionEvent_getPointerId(e,i),AMotionEvent_getX(e,i),AMotionEvent_getY(e,i));
    } else
  if(index<count) {
    const int32_t id = AMotionEvent_getPointerId(e,index);
    const float   x  = AMotionEvent_getX(e,index);
    const float   y  = AMotionEvent_getY(e,index);
    if(masked==AMOTION_EVENT_ACTION_DOWN || masked==AMOTION_EVENT_ACTION_POINTER_DOWN) {
      // the touch controls are off for the gamepad: no stick under the finger either. The menus are still touched
      if(!padHide.isLocked() || !controls.playing())
        controls.down(id,x,y,Application::tickCount());
      } else
    if(masked==AMOTION_EVENT_ACTION_UP || masked==AMOTION_EVENT_ACTION_POINTER_UP)
      controls.up(id,x,y);
    }

  // The touch controls are back. After the touch: the finger that brings them back does not press a button that was not there
  if(padHide.touched(Application::tickCount()) && controls.isDesk()) {
    Log::i("input: a touch, the touch controls are back");
    padDesk = false;
    controls.desk(false);
    }

  // All motion is owned here. It must never become a mouse click in MenuRoot.
  return 1;
  }
#endif

void AndroidInput::Controller::pointerDown(int id, float x, float y) {
  if(padHide.touched(Application::tickCount()) && padDesk) {
    padDesk = false;
    controls.desk(false);
    }
  controls.down(id,x,y,Application::tickCount());
  }

void AndroidInput::Controller::pointerMove(int id, float x, float y) {
  controls.move(id,x,y);
  }

void AndroidInput::Controller::pointerUp(int id, float x, float y) {
  controls.up(id,x,y);
  }

void AndroidInput::Controller::physical(Mobile::Key key, bool down) {
  controls.physical(key,down);
  }

void AndroidInput::Controller::applyPreferences() {
  const auto pref = preferences();
  controls.preferences(float(pref.buttons)/100.f,float(pref.deadzone)/100.f,float(pref.sensitivity)/100.f);
  padSensitivity = float(pref.sensitivity)/100.f;
  pad.style(pref.padStyle!=0 ? Mobile::Gamepad::Style::Touch : Mobile::Gamepad::Style::Diagonal);
  // the game is vanilla: the fast forward is on the HUD and in the settings only when a mod has asked for it
  controls.features(Scripting::ModHost::inst().fastForwardWanted(),pref.strafe!=0,Gothic::inst().version().game==1);
  controls.setLanguage(Gothic::settingsGetI(Section,"uiLanguage"));
#ifdef __ANDROID__
  // off: the window going away (home, another application) ends the game, it is not left running and heating the phone
  AndroidApi::setKeepInBackground(pref.background!=0);
#endif
  }

void AndroidInput::Controller::loadHudPlaces() {
  std::map<std::string,Mobile::HudPlace> places;
  for(bool combat : {false,true}) {
    for(const char* id:Mobile::HudIds) {
      const std::string key = combat ? "combat_"+std::string(id) : std::string(id);
      const int x = Gothic::settingsGetI(HudSection,(key+"_x").c_str());
      const int y = Gothic::settingsGetI(HudSection,(key+"_y").c_str());
      const int h = Gothic::settingsGetI(HudSection,(key+"_h").c_str());
      const int sz = Gothic::settingsGetI(HudSection,(key+"_s").c_str());   // 0: the normal size, else step+1
      Mobile::HudPlace place;
      if(x>0 && y>0) {
        place.placed = true;
        place.x      = std::clamp(float(x-1)/1000.f,0.f,1.f);
        place.y      = std::clamp(float(y-1)/1000.f,0.f,1.f);
        }
      place.hidden = h!=0;
      if(sz>=1 && sz<=Mobile::HudSizeSteps)
        place.size = sz-1;
      if(place.placed || place.hidden || place.size!=Mobile::HudPlace().size)
        places[key] = place;
      }
    }
  if(Gothic::settingsGetI(HudSection,"profiles")==0) {
    for(const char* id:Mobile::HudIds) {
      auto it = places.find(id);
      if(it!=places.end())
        places["combat_"+std::string(id)] = it->second;
      }
    controls.hudPlaces(places);
    Gothic::settingsSetI(HudSection,"profiles",1);
    saveHudPlaces();
    return;
    }
  controls.hudPlaces(places);
  }

void AndroidInput::Controller::saveHudPlaces() {
  const auto& places = controls.hudPlaces();
  for(bool combat : {false,true}) {
    for(const char* id:Mobile::HudIds) {
      const std::string key = combat ? "combat_"+std::string(id) : std::string(id);
      const auto        it  = places.find(key);
      const bool        has = it!=places.end();
      const auto        p   = has ? it->second : Mobile::HudPlace();
      Gothic::settingsSetI(HudSection,(key+"_x").c_str(),has && p.placed ? int(std::lround(p.x*1000.f))+1 : 0);
      Gothic::settingsSetI(HudSection,(key+"_y").c_str(),has && p.placed ? int(std::lround(p.y*1000.f))+1 : 0);
      Gothic::settingsSetI(HudSection,(key+"_h").c_str(),has && p.hidden ? 1 : 0);
      Gothic::settingsSetI(HudSection,(key+"_s").c_str(),has && p.size!=Mobile::HudPlace().size ? p.size+1 : 0);
      }
    }
  Gothic::flushSettings();
  }

/// The buttons, the stick and the hotbar of the screen go away for a gamepad, as the player has set it
void AndroidInput::Controller::updatePadHide() {
  const uint64_t now = Application::tickCount();
#ifdef __ANDROID__
  if(padAskedAt==0 || now-padAskedAt>1500) {
    padAskedAt   = now;
    padConnected = PadDevice::connected();
    }
#endif
  padHide.update(Mobile::PadHide::Policy(preferences().padHide),padConnected,pad.inUse(),now);
  if(padHide.isHidden()) {
    if(!padDesk)
      Log::i("input: a gamepad, the touch controls are hidden");
    padDesk = true;
    controls.desk(true,false);
    }
  else if(padDesk) {
    // the gamepad has gone, or the player has changed the setting
    padDesk = false;
    controls.desk(false);
    }
  }

bool AndroidInput::Controller::update(Window& window, Mobile::Mode mode) {
  const bool changed = controls.mode()!=mode;
  screenW = float(window.w());
  screenH = float(window.h());
  controls.configure(screenW,screenH,mode);
  applyPreferences();
  if(paused && !controls.settingsVisible()) {
    Gothic::inst().popPause();
    paused = false;
    }

  controls.tick(Application::tickCount());
#if defined(_WIN32)
  WinPad::poll(pad);
#endif
  updatePadHide();
  pad.update(controls,mode,Application::tickCount(),padSensitivity);
#ifdef __ANDROID__
  updateCapture();
#endif
  mouse.flush(controls);
  if(const int step = pad.takeCategoryStep(); step!=0 && action) {
    const int count = Mobile::CategoryCount;
    action(Mobile::Special::FirstCategory+(hud.inventoryCategory+step+count)%count);
    }
  for(const auto& input:controls.drain())
    dispatch(window,mode,input);
  if(controls.takeHudChanged())
    saveHudPlaces();
  return changed;
  }

void AndroidInput::Controller::dispatch(Window& window, Mobile::Mode mode, const Mobile::Event& input) {
  switch(input.kind) {
    case Mobile::Event::Opacity:
      if(Gothic::settingsGetI(Section,"opacity")!=int(input.x))
        Gothic::settingsSetI(Section,"opacity",int(input.x));
      if(input.code)
        Gothic::flushSettings();
      break;
    case Mobile::Event::MenuTouch:
      if(menuTouch)
        menuTouch(input.x,input.y,int(input.code));
      break;
    case Mobile::Event::Tap:
      if(menuTap)
        menuTap(input.x,input.y);
      break;
    case Mobile::Event::Scroll:
      if(menuScroll)
        menuScroll(input.y);
      break;
    case Mobile::Event::Zoom:
      if(mode==Mobile::Mode::Game && zoom)
        zoom(int(input.y));
      break;
    case Mobile::Event::Special:
      onSpecial(int(input.code));
      break;
    case Mobile::Event::Look:
      if(mode==Mobile::Mode::Game && look)
        look(input.x,input.y);
      break;
    case Mobile::Event::Text: {
      // Text input has no key: the character is the key code
      KeyEvent down(input.code,Event::M_NoModifier,Event::KeyDown);
      KeyEvent up  (input.code,Event::M_NoModifier,Event::KeyUp);
      Dispatch::dispatchKeyDown(window,down,256+input.code);
      Dispatch::dispatchKeyUp  (window,up,  256+input.code);
      break;
      }
    case Mobile::Event::Down:
    case Mobile::Event::Up: {
      const auto key  = keyType(input.key);
      const auto code = Mobile::KeyCodeBase+uint32_t(input.key);
      if(input.kind==Mobile::Event::Down) {
        KeyEvent event(key,code,Event::M_NoModifier,Event::KeyDown);
        Dispatch::dispatchKeyDown(window,event,code);
        } else {
        KeyEvent event(key,code,Event::M_NoModifier,Event::KeyUp);
        Dispatch::dispatchKeyUp(window,event,code);
        }
      break;
      }
    }
  }

void AndroidInput::Controller::onSpecial(int id) {
  if(id==Mobile::Special::Settings || id==Mobile::Special::EditHud || id==Mobile::Special::HudDone) {
    // The game stays paused while the settings are open
    if(controls.settingsVisible() && !paused) {
      Gothic::inst().pushPause();
      paused = true;
      } else
    if(paused) {
      Gothic::inst().popPause();
      paused = false;
      }
    return;
    }
  if(id==Mobile::Special::HudReset || id==Mobile::Special::Heading)
    return;
  if(id==Mobile::Special::Language) {
    // the next language (EN, PL, RU): first in the settings, applyPreferences() takes it from there at every frame
    const int next = (std::clamp(Gothic::settingsGetI(Section,"uiLanguage"),0,Mobile::LanguageCount-1)+1)%Mobile::LanguageCount;
    Gothic::settingsSetI(Section,"uiLanguage",next);
    Gothic::flushSettings();
    controls.setLanguage(next);
    return;
    }

  const int setting = id-Mobile::Special::FirstSetting;
  if(0<=setting && setting<Mobile::SettingCount) {
    const char* name = SettingNames[setting];
    const int   next = nextValue(setting,Gothic::settingsGetI(Section,name));
    Resources::device().waitIdle();
    Gothic::settingsSetI(Section,name,next);
    Gothic::flushSettings();
    applyPreferences();
    return;
    }

  if(action)
    action(id);
  }

void AndroidInput::Controller::releaseIcons() {
  for(auto& i:icons)
    i = Sprite();
  }

void AndroidInput::Controller::loadIcons(TextureAtlas& atlas) {
  for(size_t i=0; i<icons.size(); ++i) {
    const Pixmap pm = TouchAsset::pixmap(IconFiles[i]);
    if(pm.w()!=pm.h() || pm.format()!=TextureFormat::RGBA8)
      throw std::runtime_error(std::string("unexpected format of the touch icon: ")+IconFiles[i]);
    const int iconSize = int(pm.w());
    iconPx[i] = float(iconSize);
    icons[i] = atlas.load(pm);
    // The last reference to a page of the atlas crashes in Tempest (RectAllocator::Node::decref climbs to the root of the
    // page and calls remove() of its null owner). One reference of every icon is kept until the process ends.
    static auto* keepAlive = new std::vector<Sprite>();
    keepAlive->push_back(icons[i]);

    // Glyphs are centered by their visible pixels, not by the bounds of the cell
    const auto* data = reinterpret_cast<const uint8_t*>(pm.data());
    int x0 = iconSize, y0 = iconSize, x1 = -1, y1 = -1;
    for(int y=0; y<iconSize; ++y) {
      for(int x=0; x<iconSize; ++x) {
        if(data[(size_t(y)*size_t(iconSize)+size_t(x))*4+3]<GlyphAlpha)
          continue;
        x0 = std::min(x0,x);
        x1 = std::max(x1,x);
        y0 = std::min(y0,y);
        y1 = std::max(y1,y);
        }
      }
    if(x1>=x0)
      ink[i] = {float(x0),float(y0),float(x1-x0+1),float(y1-y0+1)}; else
      ink[i] = {0,0,iconPx[i],iconPx[i]};
    }
  }

int AndroidInput::Controller::iconFor(const Mobile::Button& b) const {
  const bool game      = controls.gameLayout();
  const bool inventory = controls.mode()==Mobile::Mode::Inventory;

  if(b.character!=0)
    return NoIcon;

  switch(b.special) {
    case Mobile::Special::None:
      break;
    case Mobile::Special::Keyboard:
      return IconKeyboard;
    case Mobile::Special::Settings:
      return controls.settingsVisible() ? IconBack : IconSettings;
    case Mobile::Special::Target:
      // the lock of the aim is on: the icon of the lock
      return hud.targetLocked ? IconTargetLock : IconTarget;
    case Mobile::Special::Spell:
      return IconSpells;
    case Mobile::Special::Speed:
      return IconFastForward;
    case Mobile::Special::QuickSave:
      return IconSave;
    default:
      if(inventory && b.special>=Mobile::Special::FirstCategory)
        return IconCategoryAll+b.special-Mobile::Special::FirstCategory;
      return NoIcon;
    }

  if(game && b.key==Key::Action) {
    if(controls.editingHud())
      return controls.editingCombat() ? IconAttack : IconInteract;
    return hud.actionIcon;
    }

  if(inventory) {
    switch(b.key) {
      case Key::Enter:  return IconInvUse;
      case Key::Weapon: return hud.inventoryTransfer ? IconInvTransfer : IconInvDrop;
      case Key::Jump:   return IconInvStack;   // the whole stack: its own icon, else it looks like the button of one item
      case Key::Up:     return IconInvUp;
      case Key::Down:   return IconInvDown;
      default:          break;
      }
    }

  if(controls.mode()==Mobile::Mode::Video && b.key==Key::Escape)
    return IconSkip;
  if(controls.mode()==Mobile::Mode::Dialog && b.label=="MENU")
    return IconPause;
  if(controls.mode()==Mobile::Mode::Lockpick && b.key==Key::Down)
    return IconBack;

  switch(b.key) {
    case Key::Escape:     return game ? IconPause : IconBack;
    case Key::Status:     return IconStatus;
    case Key::Log:        return IconJournal;
    case Key::Map:        return IconMap;
    case Key::Jump:       return game ? IconJump : IconTransfer;
    case Key::AttackLeft: return IconAttackLeft;
    case Key::AttackRight:return IconAttackRight;
    case Key::Walk:       return IconWalk;
    case Key::Left:       return IconLeft;
    case Key::Right:      return IconRight;
    case Key::StrafeLeft: return IconLeft;
    case Key::StrafeRight:return IconRight;
    case Key::Block:      return IconBlock;
    case Key::Sneak:      return IconSneak;
    case Key::Inventory:  return IconInventory;
    case Key::Weapon:     return game ? IconWeapon : IconTransfer;
    case Key::Up:         return game && b.id!="stepforward" ? NoIcon : IconUp;
    case Key::Down:       return game && b.id!="stepback"    ? NoIcon : IconDown;
    case Key::Enter:      return game ? (b.id=="human" ? IconHuman : IconBack) : IconConfirm;
    default:              break;
    }
  return NoIcon;
  }

void AndroidInput::Controller::paintSprite(Painter& p, Icon id, const Mobile::Rect& r, float alpha) const {
  p.setBrush(Brush(icons[size_t(id)],Color(1.f,1.f,1.f,alpha)));
  p.drawRect(r.x,r.y,r.w,r.h,0.f,0.f,iconPx[size_t(id)],iconPx[size_t(id)]);
  }

void AndroidInput::Controller::paintHotbarSlot(Painter& p, Font&, size_t index) {
  const auto& b = controls.buttons()[index];
  const auto& r = b.rect;

  const float opacity = float(preferences().opacity)/100.f;
  fill(p,r,Color(0.008f,0.012f,0.018f,0.88f*opacity));
  const bool selected = hud.active==int(b.key)-int(Key::One);
  paintSprite(p,controls.pressed(index) || selected ? IconInvSlotSelected : IconInvSlot,r,(b.enabled ? 0.95f : 0.65f)*opacity);
  }

void AndroidInput::Controller::paintButton(Painter& p, Font& font, size_t index) {
  const auto& b      = controls.buttons()[index];
  const bool  active = controls.pressed(index) || (b.special==Mobile::Special::Speed && hud.fastForward) ||
                       (b.special==Mobile::Special::Target && hud.targetLocked);
  const bool  game      = controls.gameLayout();
  const bool  inventory = controls.mode()==Mobile::Mode::Inventory;
  const float s         = controls.unit();
  auto        r         = b.rect;

  if(inventory) {
    paintInventoryButton(p,font,index);
    return;
    }

  if(b.special==Mobile::Special::HudOpacity) {
    const int value = preferences().opacity;
    fill(p,r,Color(0.06f,0.05f,0.04f,0.94f));
    setFontSize(p,font,16*s);
    drawCentered(p,font,{r.x,r.y,r.w,25*s},b.label+"  "+std::to_string(value)+"%");
    const float x = r.x+12*s, y = r.y+35*s, track = r.w-24*s;
    fill(p,{x,y-2*s,track,4*s},Color(0.55f,0.48f,0.35f));
    disc(p,x+track*float(value-20)/80.f,y,7*s,Color(1.f,0.82f,0.45f));
    return;
    }
  const int icon = iconFor(b);
  if(icon==NoIcon) {
    if(game && Key::One<=b.key && b.key<=Key::Zero) {
      paintHotbarSlot(p,font,index);
      return;
      }

    // the page of the settings: titled groups, rows with the name on the left and the value or a switch on the right
    if(controls.settingsVisible()) {
      const int  st    = b.special-Mobile::Special::FirstSetting;
      const bool isSet = 0<=st && st<Mobile::SettingCount;
      if(isSet || b.special==Mobile::Special::EditHud || b.special==Mobile::Special::Heading) {
        const Color gold(1.0f,0.82f,0.45f);
        if(b.special==Mobile::Special::Heading) {
          // the backdrop of the whole page is drawn with the first title: it covers the menu of the game behind it
          const auto& all = controls.buttons();
          size_t first = all.size();
          for(size_t i=0; i<all.size() && first==all.size(); ++i)
            if(all[i].special==Mobile::Special::Heading)
              first = i;
          if(first==index) {
            const Mobile::Rect panel = {0.f,0.f,controls.screenWidth(),controls.screenHeight()};
            fill(p,panel,Color(0.012f,0.010f,0.009f,0.94f));
            const float fr = 10.f*s, fw = std::max(1.f,1.5f*s);
            const Color line(0.70f,0.52f,0.22f,0.6f);
            fill(p,{fr,fr,panel.w-2*fr,fw},line);
            fill(p,{fr,panel.h-fr-fw,panel.w-2*fr,fw},line);
            fill(p,{fr,fr,fw,panel.h-2*fr},line);
            fill(p,{panel.w-fr-fw,fr,fw,panel.h-2*fr},line);
            }
          setFontSize(p,font,std::min(16.f*s,r.h*0.62f));
          drawAligned(p,font,r,b.label,Color(0.96f,0.76f,0.34f),-1,4.f*s);
          const float th = std::max(1.f,1.5f*s);
          fill(p,{r.x,r.y+r.h-th,r.w,th},Color(0.75f,0.55f,0.24f,0.45f));
          fill(p,{r.x,r.y+r.h-th,std::min(r.w,56.f*s),th},Color(1.0f,0.80f,0.36f,0.95f));
          return;
          }
        const SettingView view = isSet ? settingView(st,b.label,controls.language()) : SettingView{b.label,"",-1};
        const float       pad  = 14.f*s;
        fill(p,r,active ? Color(0.32f,0.21f,0.07f,0.93f) : Color(0.05f,0.044f,0.037f,0.82f));
        const float th = std::max(1.f,s);
        fill(p,{r.x,r.y+r.h-th,r.w,th},Color(0.55f,0.42f,0.20f,0.30f));
        fill(p,{r.x,r.y,std::max(2.f,3.f*s),r.h},view.toggle==1 || !isSet ? Color(0.90f,0.66f,0.24f,0.95f) : Color(0.45f,0.34f,0.17f,0.75f));
        setFontSize(p,font,std::min(18.f*s,r.h*0.6f));
        if(!isSet) {
          drawCentered(p,font,r,view.name,gold);
          return;
          }
        drawAligned(p,font,r,view.name,Color(0.93f,0.89f,0.79f),-1,pad);
        if(view.toggle>=0) {
          const float sh = std::min(26.f*s,r.h*0.56f);
          toggleSwitch(p,r.x+r.w-pad-sh*2,r.y+(r.h-sh)/2,sh*2,sh,view.toggle==1,1.f);
          } else {
          const bool off = view.value==Mobile::text(controls.language(),"OFF");
          drawAligned(p,font,r,view.value,off ? Color(0.62f,0.58f,0.50f) : gold,1,pad);
          }
        return;
        }
      }

    // Plain text button with a border
    fill(p,r,active ? Color(0.85f,0.7f,0.42f,0.95f) : Color(0.5f,0.48f,0.42f,0.7f));
    const float border = 1.5f*s;
    r.x += border;
    r.y += border;
    r.w -= 2*border;
    r.h -= 2*border;
    fill(p,r,active ? Color(0.35f,0.22f,0.07f,0.9f) : Color(0.035f,0.03f,0.025f,0.65f));

    setFontSize(p,font,(controls.settingsVisible() ? 18.f : game ? 11.f : 16.f)*s);
    const int setting = b.special-Mobile::Special::FirstSetting;
    if(0<=setting && setting<Mobile::SettingCount)
      drawCentered(p,font,r,settingText(setting,b.label,controls.language())); else
      drawCentered(p,font,r,b.label);
    return;
    }

  const float cx  = r.x+r.w/2;
  const float cy  = r.y+r.h/2;
  const float rad = std::min(r.w,r.h)/2;

  // Top bar buttons are drawn as bare glyphs
  const bool utility = game && (b.key==Key::Escape || b.key==Key::Status || b.key==Key::Log ||
                                b.key==Key::Map || b.key==Key::Inventory);
  // a button that is switched off is only a ghost in the editor of the HUD
  const float ghost = b.dimmed ? 0.3f : game ? float(preferences().opacity)/100.f : 1.f;
  paintSprite(p,active ? IconButtonPressed : IconButton,{cx-rad,cy-rad,rad*2,rad*2},ghost);

  const float alpha = (!b.enabled ? 0.28f : active ? 1.f : 0.9f)*ghost;
  p.setBrush(Brush(icons[size_t(icon)],Color(0.88f,0.92f,0.95f,alpha)));
  const auto& uv     = ink[size_t(icon)];
  const float size   = rad*(utility ? 1.35f : 1.32f);
  const float factor = size/std::max(uv.w,uv.h);
  const float iw     = uv.w*factor;
  const float ih     = uv.h*factor;
  p.drawRect(cx-iw/2,cy-ih/2,iw,ih,uv.x,uv.y,uv.x+uv.w,uv.y+uv.h);
  }

void AndroidInput::Controller::paintInventoryButton(Painter& p, Font& font, size_t index) {
  const auto& b      = controls.buttons()[index];
  const bool  active = controls.pressed(index);
  const float s      = controls.unit();
  const float border = std::max(1.5f,1.5f*s);
  auto        r      = b.rect;
  const float alpha  = b.enabled ? 1.f : 0.4f;

  auto glyph = [&](Icon id, const Mobile::Rect& area, float fitted) {
    const auto& uv   = ink[size_t(id)];
    const float f    = std::min(area.w,area.h)*fitted/std::max(uv.w,uv.h);
    const float iw   = uv.w*f;
    const float ih   = uv.h*f;
    p.setBrush(Brush(icons[size_t(id)],Color(0.88f,0.92f,0.95f,alpha)));
    p.drawRect(area.x+(area.w-iw)/2,area.y+(area.h-ih)/2,iw,ih,uv.x,uv.y,uv.x+uv.w,uv.y+uv.h);
    };

  if(b.special>=Mobile::Special::FirstCategory) {
    // The selected tab is lit
    const bool selected = b.special-Mobile::Special::FirstCategory==hud.inventoryCategory;
    frame(p,r,border,active || selected,true);
    if(selected)
      fill(p,{r.x+border,r.y+border,r.w-2*border,r.h-2*border},Color(0.16f,0.20f,0.25f,0.97f));
    glyph(Icon(IconCategoryAll+b.special-Mobile::Special::FirstCategory),r,0.82f);
    return;
    }

  if(b.key==Key::Escape) {
    frame(p,r,border,active);
    const float m = r.w*0.28f;
    const Color c(0.88f,0.92f,0.95f,0.95f);
    stroke(p,r.x+m,r.y+m,r.x+r.w-m,r.y+r.h-m,std::max(2.f,r.w*0.09f),c);
    stroke(p,r.x+r.w-m,r.y+m,r.x+m,r.y+r.h-m,std::max(2.f,r.w*0.09f),c);
    return;
    }

  frame(p,r,border,active,b.enabled);
  // Hotbar assignment buttons (keys 3-0 = slots 3-10): draw their number labels instead of icons
  if(b.key>=Key::Three && b.key<=Key::Zero) {
    setFontSize(p,font,std::min(24.f*s,r.h*0.7f));
    drawCentered(p,font,r,b.label,Color(0.88f,0.92f,0.95f,alpha));
    return;
    }
  const Icon id = b.key==Key::Enter ? IconInvUse :
                  b.key==Key::Weapon ? (hud.inventoryTransfer ? IconInvTransfer : IconInvDrop) :
                  IconInvStack;
  glyph(id,r,0.68f);
  }

void AndroidInput::Controller::paintStick(Painter& p) {
  const auto  r      = controls.stickArea();
  const float cx     = controls.stickCenterX();
  const float cy     = controls.stickCenterY();
  const bool  active = controls.stickActive();
  const float opacity = float(preferences().opacity)/100.f;
  const float alpha  = (active ? 0.9f : 0.12f)*opacity;   // only a hint of the place until the finger is down

  paintSprite(p,IconJoystickBase,{cx-r.w/2,cy-r.h/2,r.w,r.h},alpha);

  if(active) {
    // Arrows of the directions
    const float reach = r.w*0.40f;
    const float a     = r.w*0.028f;
    p.setBrush(Brush(Color(1.f,1.f,1.f,0.5f*opacity)));
    p.drawTriangle(cx,cy-reach-a,0.f,0.f, cx-a*1.3f,cy-reach+a,0.f,0.f, cx+a*1.3f,cy-reach+a,0.f,0.f);
    p.drawTriangle(cx,cy+reach+a,0.f,0.f, cx+a*1.3f,cy+reach-a,0.f,0.f, cx-a*1.3f,cy+reach-a,0.f,0.f);
    p.drawTriangle(cx-reach-a,cy,0.f,0.f, cx-reach+a,cy+a*1.3f,0.f,0.f, cx-reach+a,cy-a*1.3f,0.f,0.f);
    p.drawTriangle(cx+reach+a,cy,0.f,0.f, cx+reach-a,cy-a*1.3f,0.f,0.f, cx+reach-a,cy+a*1.3f,0.f,0.f);
    }

  const float thumb = r.w*0.455f;
  const float tx    = cx+controls.stickX()*r.w*0.3f;
  const float ty    = cy+controls.stickY()*r.h*0.3f;
  paintSprite(p,IconJoystickThumb,{tx-thumb/2,ty-thumb/2,thumb,thumb},alpha);
  }

void AndroidInput::Controller::paint(PaintEvent& event) {
  Painter p(event);
  Font    font = Application::defaultFont();
  font.setBold(true);
  setFontSize(p,font,16*controls.unit());

  if(controls.editingHud() && controls.gridStep()>0.f) {
    const auto line = Color(1.f,1.f,1.f,0.23f);
    for(float x=0; x<screenW; x+=controls.gridStep())
      fill(p,{x,0,1,screenH},line);
    for(float y=0; y<screenH; y+=controls.gridStep())
      fill(p,{0,y,screenW,1},line);
    }
  const size_t count = controls.buttons().size();
  for(size_t i=0; i<count; ++i) {
    if(controls.buttons()[i].visible)
      paintButton(p,font,i);
    }

  if(controls.editingHud()) {
    setFontSize(p,font,12*controls.unit());
    const float s = controls.unit();
    const Mobile::Rect r = {0,4*s,screenW,24*s};
    drawCentered(p,font,r,Mobile::text(controls.language(),"Drag to move, tap to resize, hold to hide"));
    }
  if(controls.settingsVisible())
    return;
  if(controls.mode()==Mobile::Mode::Menu && !controls.typing() && !controls.editingHud())
    return;

  const bool game = controls.gameLayout();
  if(game || controls.mode()==Mobile::Mode::Inventory) {
    if(game && (controls.stickActive() || !controls.isDesk() || controls.editingHud()) &&
       (controls.movementAvailable() || controls.editingHud())) {
      paintStick(p);
      }
    return;
    }
  }

#endif
