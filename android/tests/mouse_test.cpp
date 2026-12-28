// Host-side test of the keyboard and the mouse of a phone (Bluetooth, USB, Samsung DeX). No Android dependencies:
//   c++ -std=c++17 -I common android/tests/mouse_test.cpp common/ui/mousemodel.cpp common/ui/mobilecontrolsmodel.cpp && ./a.out
#include "ui/mousemodel.h"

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

int count(const std::vector<Event>& v, Event::Kind kind, Key key=Key::Count) {
  int n = 0;
  for(const auto& e:v)
    if(e.kind==kind && (key==Key::Count || e.key==key))
      ++n;
  return n;
  }

bool hasButton(const Controls& c, Key key) {
  for(const auto& b:c.buttons())
    if(b.key==key && b.special==Special::None && b.character==0)
      return true;
  return false;
  }

void game(Controls& c, Mode m=Mode::Game) {
  c.configure(1920,1080,m);
  c.drain();
  }

void deskHidesTheTouchControls() {
  Controls c;
  game(c);
  CHECK(hasButton(c,Key::Action) && hasButton(c,Key::Escape));
  c.desk(true);
  CHECK(!hasButton(c,Key::Action) && !hasButton(c,Key::Escape) && !hasButton(c,Key::Jump));
  CHECK(hasButton(c,Key::One) && hasButton(c,Key::Zero));   // the hotbar stays
  CHECK(c.stickArea().w>0);

  // another screen and back: still hidden; the menus and the inventory keep what a mouse clicks
  game(c,Mode::Inventory);
  CHECK(hasButton(c,Key::Escape) && hasButton(c,Key::Weapon));
  game(c,Mode::Lockpick);
  CHECK(c.buttons().empty());
  game(c);
  CHECK(!hasButton(c,Key::Action));
  c.desk(false);
  CHECK(hasButton(c,Key::Action));
  }

void heldKeySurvivesTheSwitch() {
  Controls c;
  game(c);
  c.physical(Key::Up,true);
  c.desk(true);
  c.desk(false);
  c.desk(true);
  auto e = c.drain();
  CHECK(count(e,Event::Down,Key::Up)==1 && count(e,Event::Up)==0);
  CHECK(c.held(Key::Up));
  c.physical(Key::Up,false);
  CHECK(count(c.drain(),Event::Up,Key::Up)==1);
  }

void heldTouchButtonIsReleased() {
  Controls c;
  game(c);
  for(const auto& b:c.buttons())
    if(b.key==Key::Action && b.hold) {
      c.down(1,b.rect.x+b.rect.w/2,b.rect.y+b.rect.h/2,1000);
      break;
      }
  CHECK(c.held(Key::Action));
  c.desk(true);
  CHECK(!c.held(Key::Action));
  c.move(1,5,5);
  c.up(1,5,5);
  auto e = c.drain();
  CHECK(count(e,Event::Down,Key::Action)==1 && count(e,Event::Up,Key::Action)==1);
  }

void wakingTouchPressesNothing() {
  Controls c;
  game(c);
  Rect r;
  for(const auto& b:c.buttons())
    if(b.key==Key::Action)
      r = b.rect;
  c.desk(true);
  // as Controller::onInput: the touch first, then the controls come back
  c.down(1,r.x+r.w/2,r.y+r.h/2,1000);
  c.desk(false);
  CHECK(!c.held(Key::Action));
  c.move(1,r.x+r.w/2+50,r.y+r.h/2);
  auto e = c.drain();
  CHECK(count(e,Event::Look)==1 && count(e,Event::Down)==0);   // it turns the camera
  c.up(1,r.x,r.y);
  CHECK(count(c.drain(),Event::Down)==0);

  // the stick is a stick at once
  c.desk(true);
  c.down(2,300,700,1000);
  c.desk(false);
  c.move(2,300,300);
  CHECK(c.held(Key::Up) && std::isfinite(c.stickY()));
  c.up(2,300,300);
  CHECK(!c.held(Key::Up));
  }

void mouseInTheGame() {
  Controls c;
  Mouse    m;
  game(c);
  c.desk(true);
  for(int i=0; i<100; ++i)
    m.look(1,-0.5f);
  m.flush(c);
  auto e = c.drain();
  CHECK(e.size()==1 && e[0].kind==Event::Look && e[0].x>0 && e[0].y<0);
  CHECK(std::abs(e[0].x+2*e[0].y)<0.001f);
  m.flush(c);
  CHECK(c.drain().empty());

  const struct { uint32_t button; Key key; } map[] = {
    {Mouse::Left,Key::Action}, {Mouse::Right,Key::Block}, {Mouse::Middle,Key::Weapon}
    };
  for(auto& i:map) {
    m.state(c,i.button,0,0,1000);
    m.state(c,i.button,0,0,1010);
    e = c.drain();
    CHECK(e.size()==1 && e[0].kind==Event::Down && e[0].key==i.key);
    m.state(c,0,0,0,1020);
    e = c.drain();
    CHECK(e.size()==1 && e[0].kind==Event::Up && e[0].key==i.key);
    }

  // two buttons at once
  m.state(c,Mouse::Left|Mouse::Right,0,0,1000);
  m.state(c,Mouse::Right,0,0,1000);
  CHECK(!c.held(Key::Action) && c.held(Key::Block));
  m.reset();
  c.resetPointers();
  c.drain();
  m.state(c,0,0,0,1000);
  CHECK(c.drain().empty());

  m.wheel(c,1);
  m.wheel(c,-2);
  e = c.drain();
  CHECK(e.size()==3 && count(e,Event::Zoom)==3 && e[0].y>0 && e[1].y<0);
  m.wheel(c,0.5f);
  CHECK(c.drain().empty());
  m.wheel(c,0.5f);
  CHECK(count(c.drain(),Event::Zoom)==1);
  }

void mouseInTheMenus() {
  for(Mode mode:{Mode::Menu,Mode::Inventory,Mode::Dialog}) {
    Controls c;
    Mouse    m;
    game(c,mode);
    c.desk(true);
    m.look(50,50);
    m.flush(c);
    CHECK(c.drain().empty());

    m.state(c,Mouse::Left,900,500,1000);
    m.state(c,Mouse::Left,901,500,1010);
    m.state(c,0,901,500,1020);
    auto e = c.drain();
    CHECK(count(e,Event::Tap)==1 && count(e,Event::Down)==0);

    m.state(c,Mouse::Right,900,500,1100);
    m.state(c,0,900,500,1110);
    e = c.drain();
    CHECK(count(e,Event::Down,Key::Escape)==1 && count(e,Event::Up,Key::Escape)==1 && count(e,Event::Tap)==0);

    m.wheel(c,-1);
    CHECK(count(c.drain(),Event::Down,Key::Down)==1);
    }
  }

void buttonHeldOverAChangeOfTheScreen() {
  Controls c;
  Mouse    m;
  game(c);
  m.state(c,Mouse::Left,10,10,1000);
  game(c,Mode::Dialog);
  m.state(c,0,900,500,1100);   // pressed in the game: not a click of an answer
  CHECK(count(c.drain(),Event::Tap)==0);

  m.state(c,Mouse::Left,900,500,1200);
  game(c);
  m.state(c,0,900,500,1300);
  auto e = c.drain();
  CHECK(count(e,Event::Tap)==0 && count(e,Event::Down)==0);
  CHECK(!c.held(Key::Action));
  }

void realKeyboardTypes() {
  CHECK(textFromKey(29,false,false,false)=='a');
  CHECK(textFromKey(54,true,false,false)=='Z');
  CHECK(textFromKey(54,true,true,false)=='z');
  CHECK(textFromKey(29,false,false,true)==0x105);
  CHECK(textFromKey(40,true,false,true)==0x141);
  CHECK(textFromKey(52,false,false,true)==0x17A);
  CHECK(textFromKey(7,false,false,false)=='0' && textFromKey(16,true,false,false)=='(');
  CHECK(textFromKey(7,true,false,false)==')' && textFromKey(8,true,false,false)=='!');
  CHECK(textFromKey(62,false,false,false)==' ');
  CHECK(textFromKey(73,false,false,false)=='\\' && textFromKey(75,false,false,false)=='\'');
  CHECK(textFromKey(66,false,false,false)==0 && textFromKey(67,false,false,false)==0 && textFromKey(111,false,false,false)==0);

  Controls c;
  game(c,Mode::Menu);
  c.desk(true);
  const size_t plain = c.buttons().size();
  c.showKeyboard(true);
  CHECK(c.typing() && c.buttons().size()==plain);   // no keyboard on the screen
  c.text(0x105);
  auto e = c.drain();
  CHECK(e.size()==1 && e[0].kind==Event::Text && e[0].code==0x105);
  // the menu can still be clicked
  Mouse m;
  m.state(c,Mouse::Left,900,500,1000);
  m.state(c,0,900,500,1010);
  CHECK(count(c.drain(),Event::Tap)==1);
  c.desk(false);
  CHECK(c.buttons().size()>plain);                  // a touch: the keyboard of the screen
  }

}

int main() {
  deskHidesTheTouchControls();
  heldKeySurvivesTheSwitch();
  heldTouchButtonIsReleased();
  wakingTouchPressesNothing();
  mouseInTheGame();
  mouseInTheMenus();
  buttonHeldOverAChangeOfTheScreen();
  realKeyboardTypes();
  std::puts("PASS");
  return 0;
  }
