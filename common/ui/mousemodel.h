#pragma once

#include <array>
#include <cstdint>

#include "mobilecontrolsmodel.h"

/// A mouse and a keyboard of a phone (Bluetooth, USB, Samsung DeX). Has no Android dependencies, so it can be tested on the host.
namespace Mobile {

/// The character that a key of Android (AKEYCODE_*) types, 0 for a key without one. The US layout, and with AltGr the Polish
/// letters (the Polish programmer's layout).
uint32_t textFromKey(int keyCode, bool shift, bool capsLock, bool altGr);

class Mouse {
  public:
    enum Button : uint32_t { Left = 1, Right = 2, Middle = 4 };

    /// The finger of Controls that the left button is in the menus; the touch screen has its own numbers
    static constexpr int PointerId = 1000;

    /// A move in the counts of the mouse: the camera, see flush()
    void look(float dx, float dy);
    /// The place of the pointer on the screen and the buttons that are held now
    void state(Controls& c, uint32_t buttons, float x, float y, uint64_t now);
    void wheel(Controls& c, float notches);
    /// Once in a frame: a mouse says its moves up to 1000 times in a second, the camera is turned once
    void flush(Controls& c);
    /// Nothing is held (the window has lost the focus)
    void reset();

  private:
    float    dx = 0, dy = 0;
    float    wheelRest = 0;
    uint32_t held = 0;
    std::array<Key,3> keys = {Key::Count,Key::Count,Key::Count};   // what each button has pressed
    bool     pointer = false;
  };

}
