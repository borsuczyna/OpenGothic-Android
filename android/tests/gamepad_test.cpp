// Host-side test of the gamepad model. It has no Android dependencies:
//   c++ -std=c++17 -I common android/tests/gamepad_test.cpp common/ui/gamepadmodel.cpp common/ui/mobilecontrolsmodel.cpp && ./a.out
#include "ui/gamepadmodel.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

using namespace Mobile;

#define CHECK(cond) \
  do { \
    if(!(cond)) { \
      std::fprintf(stderr,"%s:%d: check failed: %s\n",__FILE__,__LINE__,#cond); \
      std::abort(); \
      } \
    } while(false)

namespace {

// the keys that a character without a weapon in the hand does not have
const uint64_t NoWeapon = ~(keyMask(Key::StrafeLeft)|keyMask(Key::StrafeRight)|keyMask(Key::AttackLeft)|keyMask(Key::AttackRight)|keyMask(Key::Block));

struct Rig {
  Controls c;
  Gamepad  pad;
  uint64_t now = 1000;
  std::vector<Event> log;

  /// armed: the weapon is in the hand (the side steps and the blows are available)
  explicit Rig(Mode mode=Mode::Game, bool armed=true) {
    c.configure(1920,1080,mode);
    c.availability(armed ? ~uint64_t(0) : NoWeapon,true,true,true);
    frame(0);
    }

  /// one frame, `ms` after the previous one; the events are kept
  void frame(uint64_t ms=16) {
    frameIn(c.mode(),ms);
    }

  void frameIn(Mode mode, uint64_t ms=16) {
    now += ms;
    pad.update(c,mode,now,1.f);
    for(auto& e:c.drain())
      log.push_back(e);
    }

  size_t count(Event::Kind kind, Key key) const {
    size_t n = 0;
    for(auto& e:log)
      n += (e.kind==kind && e.key==key) ? 1 : 0;
    return n;
    }

  size_t specials(int id) const {
    size_t n = 0;
    for(auto& e:log)
      n += (e.kind==Event::Special && int(e.code)==id) ? 1 : 0;
    return n;
    }

  float yaw() const {
    float v = 0;
    for(auto& e:log)
      v += e.kind==Event::Look ? e.x : 0;
    return v;
    }

  float pitch() const {
    float v = 0;
    for(auto& e:log)
      v += e.kind==Event::Look ? e.y : 0;
    return v;
    }

  void clear() { log.clear(); }
  };

void leftStick() {
  Rig r;
  r.pad.axes(0,-1,0,0,0,0);          // forward
  r.frame();
  CHECK(r.count(Event::Down,Key::Up)==1);
  CHECK(r.count(Event::Down,Key::StrafeLeft)==0 && r.count(Event::Down,Key::StrafeRight)==0);
  CHECK(r.yaw()==0);                 // straight ahead does not turn
  r.pad.axes(0.05f,-0.1f,0,0,0,0);   // inside of the dead zone
  r.frame();
  CHECK(r.count(Event::Up,Key::Up)==1);
  }

void sideTurn() {
  // without a weapon a push to the side turns the hero as the touch stick does, never a step to the side
  Rig r(Mode::Game,false);
  r.pad.axes(1,0,0,0,0,0);
  for(int i=0; i<10; ++i)
    r.frame(100);
  CHECK(r.count(Event::Down,Key::StrafeRight)==0 && r.count(Event::Down,Key::StrafeLeft)==0);
  CHECK(r.count(Event::Down,Key::Up)==0);
  CHECK(std::abs(r.yaw()-100.f)<1.f);     // 1 s of the full deflection
  CHECK(r.pitch()==0);
  CHECK(r.c.moveYaw()==0 && r.c.moveSide()>0.99f);

  r.clear();
  r.pad.axes(-1,0,0,0,0,0);
  for(int i=0; i<10; ++i)
    r.frame(100);
  CHECK(std::abs(r.yaw()+100.f)<1.f);
  CHECK(r.c.moveSide()<-0.99f);

  // the right stick turns faster than the left one
  Rig q(Mode::Game,false);
  q.pad.axes(1,0,0,0,0,0);
  for(int i=0; i<10; ++i)
    q.frame(100);
  const float left = q.yaw();
  q.clear();
  q.pad.axes(0,0,1,0,0,0);
  for(int i=0; i<10; ++i)
    q.frame(100);
  CHECK(q.yaw()>left);

  // back and to the side: a back step and a turn, no diagonal
  Rig b(Mode::Game,false);
  b.pad.axes(0.8f,0.8f,0,0,0,0);
  for(int i=0; i<10; ++i)
    b.frame(100);
  CHECK(b.count(Event::Down,Key::Down)==1);
  CHECK(b.yaw()>20.f);
  CHECK(b.c.moveYaw()==0);
  }

void diagonal() {
  // without a weapon: straight ahead and a small lateral deviation walk straight and do not turn
  Rig r(Mode::Game,false);
  r.pad.axes(0,-1,0,0,0,0);
  r.frame();
  CHECK(r.c.moveYaw()==0);
  r.pad.axes(0.2f,-1,0,0,0,0);
  r.frame(100);
  CHECK(r.count(Event::Down,Key::Up)==1);
  CHECK(r.yaw()==0);
  CHECK(r.c.moveYaw()==0);

  // forward and to the right: a diagonal walk, the hero does not turn and does not step to the side
  Rig d(Mode::Game,false);
  d.pad.axes(0.8f,-0.8f,0,0,0,0);
  for(int i=0; i<10; ++i)
    d.frame(100);
  CHECK(d.count(Event::Down,Key::Up)==1);
  CHECK(d.yaw()==0);
  CHECK(d.count(Event::Down,Key::StrafeRight)==0);
  CHECK(std::abs(d.c.moveYaw()+45.f)<1.f);   // the angle of the hero grows to the left: the right is negative
  d.pad.axes(-0.8f,-0.8f,0,0,0,0);
  d.frame(100);
  CHECK(std::abs(d.c.moveYaw()-45.f)<1.f);

  // a steep diagonal is held at the limit
  d.pad.axes(1,-0.45f,0,0,0,0);
  d.frame(100);
  CHECK(d.count(Event::Down,Key::Up)>=1);
  CHECK(d.c.moveYaw()<0 && d.c.moveYaw()>=-70.01f);

  // the stick is let go: straight again
  d.pad.axes(0,0,0,0,0,0);
  d.frame();
  CHECK(d.c.moveYaw()==0 && d.c.moveSide()==0);
  CHECK(d.count(Event::Up,Key::Up)==1);

  // a change of the screen drops the diagonal
  Rig s(Mode::Game,false);
  s.pad.axes(0.8f,-0.8f,0,0,0,0);
  s.frame();
  CHECK(s.c.moveYaw()!=0);
  s.frameIn(Mode::Menu);
  CHECK(s.c.moveYaw()==0 && s.c.moveSide()==0);
  }
void touchStyle() {
  const uint64_t noWeapon = ~(keyMask(Key::StrafeLeft)|keyMask(Key::StrafeRight)|keyMask(Key::AttackLeft)|keyMask(Key::AttackRight)|keyMask(Key::Block));

  // no weapon: forward and back, a push to the side turns, a diagonal is an arc (as the touch stick)
  Rig r;
  r.pad.style(Gamepad::Style::Touch);
  r.c.availability(noWeapon,true,true,true);
  r.pad.axes(1,0,0,0,0,0);
  for(int i=0; i<10; ++i)
    r.frame(100);
  CHECK(r.count(Event::Down,Key::StrafeRight)==0 && r.count(Event::Down,Key::Up)==0);
  CHECK(std::abs(r.yaw()-100.f)<1.f);

  Rig a;
  a.pad.style(Gamepad::Style::Touch);
  a.c.availability(noWeapon,true,true,true);
  a.pad.axes(0.8f,-0.8f,0,0,0,0);
  for(int i=0; i<10; ++i)
    a.frame(100);
  CHECK(a.count(Event::Down,Key::Up)==1);
  CHECK(a.yaw()>20.f && a.yaw()<100.f);      // the arc: it walks and turns
  CHECK(a.c.moveYaw()==0);                   // not the diagonal walk
  CHECK(a.count(Event::Down,Key::StrafeRight)==0);

  Rig s;
  s.pad.style(Gamepad::Style::Touch);
  s.c.availability(noWeapon,true,true,true);
  s.pad.axes(0.2f,-1,0,0,0,0);               // a small lateral deviation while walking does not turn
  s.frame(100);
  CHECK(s.count(Event::Down,Key::Up)==1 && s.yaw()==0);

  // a weapon in the hand: the walk, back and the side steps, no turn
  Rig f;
  f.pad.style(Gamepad::Style::Touch);
  f.pad.axes(1,0,0,0,0,0);
  for(int i=0; i<10; ++i)
    f.frame(100);
  CHECK(f.count(Event::Down,Key::StrafeRight)==1);
  CHECK(f.count(Event::Down,Key::Up)==0 && f.yaw()==0);
  f.pad.axes(-1,0,0,0,0,0);
  f.frame();
  CHECK(f.count(Event::Up,Key::StrafeRight)==1 && f.count(Event::Down,Key::StrafeLeft)==1);
  f.pad.axes(0,-1,0,0,0,0);
  f.frame();
  CHECK(f.count(Event::Down,Key::Up)==1 && f.count(Event::Up,Key::StrafeLeft)==1);
  f.pad.axes(0,1,0,0,0,0);
  f.frame();
  CHECK(f.count(Event::Down,Key::Down)==1 && f.count(Event::Up,Key::Up)==1);
  f.pad.axes(0.8f,-0.8f,0,0,0,0);            // forward and a side step together
  f.frame();
  CHECK(f.count(Event::Down,Key::Up)==2 && f.count(Event::Down,Key::StrafeRight)==2);
  CHECK(f.yaw()==0 && f.c.moveYaw()==0);
  f.pad.axes(0,0,0,0,0,0);
  f.frame();
  CHECK(f.count(Event::Up,Key::StrafeRight)==2 && f.count(Event::Up,Key::Up)==2);

  // the weapon is put away while the stick is held to the side: the step is let go and the stick turns
  Rig g;
  g.pad.style(Gamepad::Style::Touch);
  g.pad.axes(1,0,0,0,0,0);
  g.frame(100);
  CHECK(g.count(Event::Down,Key::StrafeRight)==1 && g.yaw()==0);
  g.c.availability(noWeapon,true,true,true);
  g.frame(100);
  CHECK(g.count(Event::Up,Key::StrafeRight)==1);
  CHECK(g.yaw()>0);

  // the style Diagonal with a weapon in the hand is the same: the side steps, no turn, no diagonal
  Rig d;
  d.pad.axes(1,0,0,0,0,0);
  for(int i=0; i<10; ++i)
    d.frame(100);
  CHECK(d.count(Event::Down,Key::StrafeRight)==1 && d.yaw()==0);
  d.pad.axes(0.8f,-0.8f,0,0,0,0);
  d.frame();
  CHECK(d.count(Event::Down,Key::Up)==1 && d.yaw()==0 && d.c.moveYaw()==0);
  d.pad.axes(0,1,0,0,0,0);
  d.frame();
  CHECK(d.count(Event::Down,Key::Down)==1 && d.count(Event::Up,Key::StrafeRight)==1 && d.yaw()==0);
  // the weapon is put away: the stick is the diagonal walk again
  d.c.availability(noWeapon,true,true,true);
  d.pad.axes(0.8f,-0.8f,0,0,0,0);
  d.frame(100);
  CHECK(std::abs(d.c.moveYaw()+45.f)<1.f && d.count(Event::Down,Key::StrafeRight)==1);

  // the right stick is the same in both styles
  Rig c;
  c.pad.style(Gamepad::Style::Touch);
  c.pad.axes(0,0,1,0,0,0);
  for(int i=0; i<10; ++i)
    c.frame(100);
  CHECK(std::abs(c.yaw()-150.f)<1.f);
  }
void camera() {
  Rig r;
  r.pad.axes(0,0,1,0,0,0);
  for(int i=0; i<10; ++i)
    r.frame(100);
  CHECK(std::abs(r.yaw()-150.f)<1.f);   // 1 s of the full right deflection
  CHECK(r.pitch()==0);

  r.clear();
  r.pad.axes(0,0,0,1,0,0);               // down
  for(int i=0; i<10; ++i)
    r.frame(100);
  CHECK(r.pitch()>80.f && r.pitch()<95.f);

  r.clear();
  r.pad.axes(0,0,0.1f,0.1f,0,0);         // inside of the dead zone
  r.frame(100);
  CHECK(r.yaw()==0 && r.pitch()==0);

  // a small push moves the camera slowly
  r.pad.axes(0,0,0.4f,0,0,0);
  r.frame(1000);
  const float slow = r.yaw();
  CHECK(slow>0 && slow<150.f*0.4f);
  }

void buttons() {
  Rig r;
  r.pad.button(Pad::A,true);
  r.frame();
  CHECK(r.count(Event::Down,Key::Action)==1);
  r.pad.axes(0,0,0,0,0,1);               // RT too: still one press of the key
  r.frame();
  CHECK(r.count(Event::Down,Key::Action)==1);
  r.pad.button(Pad::A,false);
  r.frame();
  CHECK(r.count(Event::Up,Key::Action)==0);   // RT holds it
  r.pad.axes(0,0,0,0,0,0);
  r.frame();
  CHECK(r.count(Event::Up,Key::Action)==1);

  r.clear();
  r.pad.button(Pad::X,true);
  r.pad.button(Pad::B,true);
  r.frame();
  CHECK(r.count(Event::Down,Key::Jump)==1 && r.count(Event::Down,Key::Block)==1);

  r.clear();
  r.pad.button(Pad::Y,true);
  r.frame();
  r.frame();
  CHECK(r.count(Event::Down,Key::Weapon)==1 && r.count(Event::Up,Key::Weapon)==1);   // a tap, once for a hold

  r.clear();
  r.pad.button(Pad::Select,true);
  r.pad.button(Pad::DpadUp,true);
  r.pad.button(Pad::DpadLeft,true);
  r.pad.button(Pad::DpadRight,true);
  r.pad.button(Pad::Start,true);
  r.pad.button(Pad::LeftStick,true);
  r.frame();
  CHECK(r.count(Event::Down,Key::Inventory)==1);
  CHECK(r.count(Event::Down,Key::Map)==1);
  CHECK(r.count(Event::Down,Key::Status)==1);
  CHECK(r.count(Event::Down,Key::Log)==1);
  CHECK(r.count(Event::Down,Key::Escape)==1);
  CHECK(r.count(Event::Down,Key::Sneak)==1);

  r.clear();
  r.pad.button(Pad::DpadDown,true);
  r.pad.button(Pad::RightStick,true);
  r.frame();
  CHECK(r.specials(Special::Spell)==1);
  CHECK(r.specials(Special::Target)==1);
  }

void bumpers() {
  Rig r;
  // no weapon: the left bumper switches walking and running, the right does nothing
  r.c.availability(~(keyMask(Key::AttackLeft)|keyMask(Key::AttackRight)|keyMask(Key::Block)),true,true,true);
  r.pad.button(Pad::LeftBumper,true);
  r.pad.button(Pad::RightBumper,true);
  r.frame();
  CHECK(r.count(Event::Down,Key::Walk)==1);
  CHECK(r.count(Event::Down,Key::AttackLeft)==0 && r.count(Event::Down,Key::AttackRight)==0);

  // a melee weapon in the hand: the side hits
  Rig m;
  m.c.availability(~uint64_t(0),true,true,true);
  m.pad.button(Pad::LeftBumper,true);
  m.pad.button(Pad::RightBumper,true);
  m.frame();
  CHECK(m.count(Event::Down,Key::AttackLeft)==1 && m.count(Event::Down,Key::AttackRight)==1);
  CHECK(m.count(Event::Down,Key::Walk)==0);
  m.pad.button(Pad::LeftBumper,false);
  m.frame();
  CHECK(m.count(Event::Up,Key::AttackLeft)==1);
  }

void menu() {
  Rig r(Mode::Menu);
  r.pad.axes(0,0.9f,0,0,0,0);            // down
  r.frame();
  CHECK(r.count(Event::Down,Key::Down)==1 && r.count(Event::Up,Key::Down)==1);
  r.clear();
  r.frame(300);
  CHECK(r.count(Event::Down,Key::Down)==0);        // not yet
  r.frame(100);
  CHECK(r.count(Event::Down,Key::Down)==1);        // after the delay
  r.clear();
  r.frame(110);
  CHECK(r.count(Event::Down,Key::Down)==1);        // and then often
  r.pad.axes(0,0,0,0,0,0);
  r.clear();
  r.frame(500);
  CHECK(r.count(Event::Down,Key::Down)==0);

  // across: the dominant axis only
  r.pad.axes(0.9f,0.6f,0,0,0,0);
  r.frame();
  CHECK(r.count(Event::Down,Key::Right)==1 && r.count(Event::Down,Key::Down)==0);
  r.pad.axes(0,0,0,0,0,0);
  r.frame();

  r.clear();
  r.pad.button(Pad::A,true);
  r.frame();
  CHECK(r.count(Event::Down,Key::Enter)==1);
  r.pad.button(Pad::A,false);
  r.pad.button(Pad::B,true);
  r.frame();
  CHECK(r.count(Event::Up,Key::Enter)==1 && r.count(Event::Down,Key::Escape)==1);
  }

void screenChange() {
  Rig r;
  r.pad.button(Pad::A,true);
  r.frame();
  CHECK(r.count(Event::Down,Key::Action)==1);
  r.clear();
  // the screen changes with A down: the key of the game is let go, the menu does not get a press that was not made for it
  r.frameIn(Mode::Menu);
  CHECK(r.count(Event::Up,Key::Action)==1);
  CHECK(r.count(Event::Down,Key::Enter)==0);
  r.pad.button(Pad::A,false);
  r.frameIn(Mode::Menu);
  r.pad.button(Pad::A,true);
  r.frameIn(Mode::Menu);
  CHECK(r.count(Event::Down,Key::Enter)==1);
  }

void inventory() {
  Rig r(Mode::Inventory);
  r.pad.button(Pad::RightBumper,true);
  r.frame();
  CHECK(r.pad.takeCategoryStep()==1);
  CHECK(r.pad.takeCategoryStep()==0);
  r.pad.button(Pad::RightBumper,false);
  r.pad.button(Pad::LeftBumper,true);
  r.frame();
  CHECK(r.pad.takeCategoryStep()==-1);

  r.clear();
  r.pad.button(Pad::LeftBumper,false);
  r.pad.button(Pad::X,true);
  r.pad.button(Pad::Y,true);
  r.frame();
  CHECK(r.count(Event::Down,Key::Jump)==1 && r.count(Event::Down,Key::Weapon)==1);
  }

void lockpick() {
  Rig r(Mode::Lockpick);
  r.pad.axes(-1,0,0,0,0,0);
  r.frame();
  CHECK(r.count(Event::Down,Key::Left)==1);
  r.pad.axes(1,0,0,0,0,0);
  r.frame();
  CHECK(r.count(Event::Up,Key::Left)==1 && r.count(Event::Down,Key::Right)==1);
  r.clear();
  r.pad.button(Pad::B,true);
  r.frame();
  CHECK(r.count(Event::Down,Key::Down)==1);        // cancel
  }

void transformation() {
  // the game offers the key Enter only while a transformation lasts; A then turns the character back
  Rig r;
  r.c.availability(~keyMask(Key::Enter),true,true,true);
  r.pad.button(Pad::A,true);
  r.frame();
  CHECK(r.count(Event::Down,Key::Enter)==0);
  r.pad.button(Pad::A,false);
  r.frame();

  r.c.availability(~uint64_t(0),true,true,true);
  r.clear();
  r.pad.button(Pad::A,true);
  r.frame();
  CHECK(r.count(Event::Down,Key::Enter)==1 && r.count(Event::Up,Key::Enter)==1);
  CHECK(r.count(Event::Down,Key::Action)==1);
  }

void independentOfTouch() {
  // the same key from a finger/keyboard and the pad is counted: letting go of one does not release the other
  Rig r;
  r.c.physical(Key::Action,true);
  r.pad.button(Pad::A,true);
  r.frame();
  CHECK(r.count(Event::Down,Key::Action)==1);
  r.pad.button(Pad::A,false);
  r.frame();
  CHECK(r.count(Event::Up,Key::Action)==0);
  CHECK(r.c.held(Key::Action));
  }

void blocked() {
  Rig r;
  r.c.showKeyboard(true);                // a text field has the focus
  r.pad.button(Pad::A,true);
  r.pad.axes(0,-1,0,0,0,0);
  r.frame();
  CHECK(r.count(Event::Down,Key::Action)==0 && r.count(Event::Down,Key::Up)==0);
  }

void hideTouch() {
  using P = PadHide;
  {
  P h;                                    // hides by itself
  h.update(P::Auto,false,false,1000);
  CHECK(!h.isHidden());
  h.update(P::Auto,true,false,2000);      // the pad comes: before its first button
  CHECK(h.isHidden() && !h.isLocked());
  CHECK(h.touched(3000) && !h.isHidden());
  h.update(P::Auto,true,true,4000);       // the pad and a finger together
  CHECK(!h.isHidden());
  h.update(P::Auto,true,false,20000);     // the pad lies there: nothing changes
  CHECK(!h.isHidden());
  h.update(P::Auto,true,true,20001);
  CHECK(h.isHidden());
  h.update(P::Auto,false,false,21000);    // it has gone
  CHECK(!h.isHidden());
  }
  {
  P h;                                    // never with a pad
  h.update(P::Always,true,false,1000);
  CHECK(h.isLocked() && !h.touched(2000) && h.isHidden());
  h.update(P::Always,false,false,3000);
  CHECK(!h.isHidden() && h.touched(3001));
  h.update(P::Always,true,false,4000);
  h.update(P::Show,true,true,5000);       // the setting is changed
  CHECK(!h.isHidden());
  }
  {
  P h;                                    // a pad that the system does not list: its buttons are enough
  h.update(P::Always,false,false,1000);
  CHECK(!h.isHidden());
  h.update(P::Always,false,true,2000);
  h.update(P::Always,false,false,3000);
  CHECK(h.isHidden());
  }

  Controls c;
  auto game = [&](bool hotbar) {
    int keys = 0, bar = 0;
    for(const auto& b:c.buttons())
      (b.key>=Key::One && b.key<=Key::Zero ? bar : keys)++;
    return keys==0 && (bar==10)==hotbar;
    };
  c.configure(1920,1080,Mode::Game);
  c.desk(true);
  CHECK(game(true));                      // a keyboard: its numbers are the hotbar
  c.desk(true,false);
  CHECK(game(false));                     // a gamepad: nothing at all
  c.configure(1920,1080,Mode::Menu);
  CHECK(!c.buttons().empty());            // the settings are still there
  c.configure(1920,1080,Mode::Game);
  c.desk(false);
  CHECK(!game(true) && !game(false));
  }

void badInput() {
  Rig r;
  r.pad.axes(NAN,INFINITY,-INFINITY,NAN,NAN,NAN);
  r.frame();
  CHECK(r.log.empty());
  r.pad.axes(9,9,9,9,9,9);               // out of range is clamped
  r.frame(1000);
  CHECK(r.yaw()<=15.01f);                 // a long pause between frames is not a long turn
  r.pad.reset();
  r.frame();
  CHECK(r.c.held(Key::Up)==false);
  }

}

int main() {
  leftStick();
  sideTurn();
  diagonal();
  touchStyle();
  camera();
  buttons();
  bumpers();
  menu();
  screenChange();
  inventory();
  lockpick();
  transformation();
  independentOfTouch();
  blocked();
  hideTouch();
  badInput();
  std::puts("gamepad_test: ok");
  return 0;
  }
