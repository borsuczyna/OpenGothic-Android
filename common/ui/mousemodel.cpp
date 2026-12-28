#include "mousemodel.h"

using namespace Mobile;

uint32_t Mobile::textFromKey(int code, bool shift, bool capsLock, bool altGr) {
  // the values of AKEYCODE_* (android/keycodes.h) are a part of the interface of Android, they do not change
  if(29<=code && code<=54) {   // A..Z
    const char c     = char('a'+code-29);
    const bool upper = shift!=capsLock;
    if(altGr) {
      switch(c) {
        case 'a': return upper ? 0x104 : 0x105;
        case 'c': return upper ? 0x106 : 0x107;
        case 'e': return upper ? 0x118 : 0x119;
        case 'l': return upper ? 0x141 : 0x142;
        case 'n': return upper ? 0x143 : 0x144;
        case 'o': return upper ? 0xD3  : 0xF3;
        case 's': return upper ? 0x15A : 0x15B;
        case 'x': return upper ? 0x179 : 0x17A;
        case 'z': return upper ? 0x17B : 0x17C;
        default:  break;
        }
      }
    return uint32_t(upper ? c-'a'+'A' : c);
    }
  if(7<=code && code<=16)      // 0..9
    return uint32_t(shift ? ")!@#$%^&*("[code-7] : char('0'+code-7));
  if(144<=code && code<=153)   // the numeric pad
    return uint32_t('0'+code-144);
  switch(code) {
    case 55:  return shift ? '<' : ',';
    case 56:  return shift ? '>' : '.';
    case 62:  return ' ';
    case 68:  return shift ? '~' : '`';
    case 69:  return shift ? '_' : '-';
    case 70:  return shift ? '+' : '=';
    case 71:  return shift ? '{' : '[';
    case 72:  return shift ? '}' : ']';
    case 73:  return shift ? '|' : '\\';
    case 74:  return shift ? ':' : ';';
    case 75:  return shift ? '"' : '\'';
    case 76:  return shift ? '?' : '/';
    case 154: return '/';
    case 155: return '*';
    case 156: return '-';
    case 157: return '+';
    case 158: return '.';
    default:  return 0;
    }
  }

void Mouse::look(float x, float y) {
  dx += x;
  dy += y;
  }

void Mouse::flush(Controls& c) {
  c.mouseLook(dx,dy);   // nothing outside of the game
  dx = dy = 0;
  }

void Mouse::wheel(Controls& c, float notches) {
  // a wheel without notches and a touchpad say parts of one
  if(wheelRest*notches<0)
    wheelRest = 0;
  wheelRest += notches;
  const int whole = int(wheelRest);
  if(whole==0)
    return;
  wheelRest -= float(whole);
  c.mouseWheel(whole>8 ? 8 : whole<-8 ? -8 : whole);
  }

void Mouse::state(Controls& c, uint32_t buttons, float x, float y, uint64_t now) {
  // the defaults of the game on a computer: the action, the parade, the weapon
  static const Key game[3] = {Key::Action,Key::Block,Key::Weapon};

  const uint32_t changed = held^buttons;
  held = buttons;
  if(pointer && (buttons & Left)!=0)
    c.move(PointerId,x,y);
  for(size_t i=0; i<keys.size(); ++i) {
    const uint32_t bit = uint32_t(1)<<i;
    if((changed & bit)==0)
      continue;
    if((buttons & bit)!=0) {
      if(c.playing())
        keys[i] = game[i]; else
      if(bit==Right)
        keys[i] = Key::Escape; else
      if(bit==Left) {
        c.down(PointerId,x,y,now);
        pointer = true;
        }
      if(keys[i]!=Key::Count)
        c.physical(keys[i],true);
      } else {
      // the screen may have changed since the press: the button lets go what it has pressed
      if(keys[i]!=Key::Count)
        c.physical(keys[i],false);
      keys[i] = Key::Count;
      if(bit==Left && pointer) {
        c.up(PointerId,x,y);
        pointer = false;
        }
      }
    }
  }

void Mouse::reset() {
  *this = Mouse();
  }
