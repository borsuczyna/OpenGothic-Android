#pragma once

#ifdef OPENGOTHIC_TOUCH_UI

#include <Tempest/Sprite>
#include <array>
#include <functional>
#include <string>

#include "ui/gamepadmodel.h"
#include "ui/mobilecontrolsmodel.h"
#include "ui/mousemodel.h"

#ifdef __ANDROID__
struct AInputEvent;
#endif

namespace Tempest {
  class Font;
  class Painter;
  class PaintEvent;
  class TextureAtlas;
  class Window;
  }

namespace AndroidInput {

/// Order matches IconFiles in androidinput.cpp
enum Icon : int {
  NoIcon = -1,
  IconPause, IconStatus, IconJournal, IconMap, IconInventory, IconSneak, IconJump,
  IconAttack, IconAttackLeft, IconAttackRight, IconBlock, IconWeapon,
  IconTarget, IconInteract, IconContext, IconShoot, IconCast, IconSpells,
  IconUp, IconDown, IconConfirm, IconBack, IconTransfer, IconUse,
  IconJoystickBase, IconJoystickThumb, IconButton, IconButtonPressed, IconSlot, IconSlotSelected,
  IconBarEmpty, IconHealth, IconMana, IconOxygen, IconLungs,
  IconSettings, IconWalk, IconLeft, IconRight, IconKeyboard,
  IconCategoryAll, IconCategoryWeapons, IconCategoryArmor, IconCategoryJewelry, IconCategoryMagic,
  IconCategoryFood, IconCategoryPotion, IconCategoryDocuments, IconCategoryMisc,
  IconInvUse, IconInvDrop, IconInvTransfer, IconInvUp, IconInvDown, IconInvSlot, IconInvSlotSelected,
  IconSkip, IconTalk, IconTargetLock, IconFastForward, IconSave, IconHuman, IconInvStack,
  IconCount
  };

/// Values of the [MOBILE] section of the ini file.
struct Preferences {
  int buttons     = 120; // percent
#ifdef __ANDROID__
  int resolution  = 50;  // percent of the display resolution
  int shadows     = 256; // shadow map size, 0 disables shadows
  int effects     = 0;   // SSAO
  int fps         = 30;
#else
  int resolution  = 100; // desktop keeps the full quality by default
  int shadows     = 2048;
  int effects     = 0;
  int fps         = 60;
#endif
  int deadzone    = 28;  // percent
  int sensitivity = 100; // percent
  int vibration   = 1;   // feedback on damage
  int opacity = 100;
  int dialogsize = 90;
  int gui         = 100; // scale of the interface, percent
  int speed       = 200; // fast forward, percent of the normal speed
  int hudNumbers  = 0;   // 1: the numbers of life and mana (5/10) over the bars
  int hudXp       = 0;   // 1: the experience (500/1000) between the bars
  int strafe      = 1;   // 1: the buttons of the side steps (and the arrows forward and back) on the HUD
  int autoLock    = 0;   // 1: the lock of the target is taken by itself when a weapon is drawn
  int reflections = 1; // 1: the water reflects the scene (screen space), 0: only the sky
  int rain        = 2;   // the rain of the outdoor worlds: 0 off, 1 light, 2 normal, 3 heavy
  int wetGround   = 2;   // the ground after the rain: 0 off, 1 darker only, 2 darker with the reflections (screen space)
  int background  = 0;   // Android: 1 the game stays when the player leaves it for a moment and waits for him, 0 it ends then
  int padHide     = 1;   // the touch controls with a gamepad: 0 stay, 1 go away until the screen is touched, 2 are never there
  int padStyle    = 0;   // the left stick of a gamepad: 0 walks where it points (a diagonal), 1 as the touch stick (a turn, a side step with a weapon drawn)
  };

Preferences preferences();      // kept until the settings change
Preferences readPreferences();  // from the settings, every time

class Controller {
  public:
    struct Hud {
      float health = 0;
      float mana   = 0;
      float oxygen = 1;
      int   hp = 0, hpMax = 0;
      int   mp = 0, mpMax = 0;
      bool  diving = false;
      bool  manaVisible = false;
      int   active = -1;
      Icon  actionIcon = IconInteract;
      int   inventoryCategory = 0;
      bool  inventoryTransfer = false;
      std::string useLabel;           // action of the selected item in the inventory
      bool  targetLocked = false;
      bool  fastForward  = false;
      };

    void  bind();
    void  unbind();
    bool  update(Tempest::Window& window, Mobile::Mode mode);
    void  paint(Tempest::PaintEvent& event);
    void  loadIcons(Tempest::TextureAtlas& atlas);
    /// The sprites live in the atlas of the window: they are given back before the window starts to be destroyed
    void  releaseIcons();
    void  cancel();
    void  inventoryLists(bool two) { controls.inventoryLists(two); }
    void  dialogAnswers(bool shown) { controls.dialogAnswers(shown); }
    void  gui(float scale) { controls.gui(scale); }
    void  keyboard(bool on) { controls.showKeyboard(on); }
    void  combatLayout(bool armed) { controls.combatLayout(armed); }
    void  playerDead(bool on) { controls.playerDead(on); }
    void  modMenu(bool on) { controls.modMenu(on); }

    /// Pointer input: touches on Android, the mouse on desktop builds.
    void  pointerDown(int id, float x, float y);
    void  pointerMove(int id, float x, float y);
    void  pointerUp  (int id, float x, float y);
    void  physical(Mobile::Key key, bool down);

    void  availability(uint64_t keys, bool target, bool spells, bool movement) {
      controls.availability(keys,target,spells,movement);
      }

    const Tempest::Sprite&     icon(Icon id) const { return icons.at(size_t(id)); }
    const std::vector<Mobile::Button>& buttons() const { return controls.buttons(); }
    bool  settingsVisible() const { return controls.settingsVisible(); }
    bool  editingHud() const { return controls.editingHud(); }
    /// The player can move: the stick and the hotbar are on the screen (not in a cutscene, on a pause, when the player is down)
    bool  movementAvailable() const { return controls.movementAvailable(); }
    /// The left stick of a gamepad: the angle of a diagonal walk and the push to the side, see Mobile::Controls::padMove
    float moveYaw() const { return controls.moveYaw(); }
    float moveSide() const { return controls.moveSide(); }

    Hud   hud;

    std::function<void(float,float)>     look;
    std::function<void(float,float,int)> menuTouch;
    std::function<void(float,float)>     menuTap;
    std::function<void(float)>           menuScroll;
    std::function<void(int)>             zoom;       // the wheel of a mouse in the game
    std::function<void(int)>             action;

  private:
#ifdef __ANDROID__
    int32_t onInput(AInputEvent* event);
    int32_t onPadKey(AInputEvent* event);
    int32_t onPadMotion(AInputEvent* event);
    int32_t onMouse(AInputEvent* event);
    void    mouseButtons(float x, float y);
    void    useDesk(uint64_t sinceTouch);
    void    updateCapture();
#endif
    void    pushPadAxes();
    void    updatePadHide();
    void    applyPreferences();
    void    loadHudPlaces();
    void    saveHudPlaces();
    void    dispatch(Tempest::Window& window, Mobile::Mode mode, const Mobile::Event& input);
    void    onSpecial(int id);

    int     iconFor(const Mobile::Button& b) const;
    void    paintButton(Tempest::Painter& p, Tempest::Font& font, size_t index);
    void    paintHotbarSlot(Tempest::Painter& p, Tempest::Font& font, size_t index);
    void    paintInventoryButton(Tempest::Painter& p, Tempest::Font& font, size_t index);
    void    paintStick(Tempest::Painter& p);
    void    paintSprite(Tempest::Painter& p, Icon id, const Mobile::Rect& r, float alpha) const;

    Mobile::Controls controls;
    Mobile::Gamepad  pad;
    Mobile::Mouse    mouse;
    // a mouse and a keyboard of Android
    struct DeskState {
      uint64_t touchAt  = 0;       // the last touch of the screen, 0: none yet
      bool     mouse    = false;   // a mouse has been used
      bool     captured = false;   // what PointerCapture has been asked for
      bool     backKey  = false;   // the right button that the system says as the key "back"
      uint32_t buttons  = 0;
      bool     known    = false;   // lastX, lastY are a place to count a move from
      int32_t  finger   = -1;      // a touchpad: whose place it is
      float    lastX = 0, lastY = 0;
      } deskState;
    // what the gamepad has said last: the sticks and triggers are axes, a pad may also say the triggers and the D-pad as keys
    struct PadState {
      float lx = 0, ly = 0, rx = 0, ry = 0, lt = 0, rt = 0;
      bool  keyLt = false, keyRt = false;
      std::array<bool,4> dpadKey{}, dpadHat{};   // up, down, left, right
      } padState;
    float            padSensitivity = 1;
    Mobile::PadHide  padHide;
    bool             padDesk      = false;   // the gamepad has hidden the touch controls, not a keyboard
    bool             padConnected = false;   // what the system has said last, and when it was asked
    uint64_t         padAskedAt   = 0;
    bool             paused = false;

    std::array<Tempest::Sprite,IconCount> icons;
    std::array<float,IconCount>           iconPx{}; // side of the icon in pixels
    float                                 screenW = 0, screenH = 0;
    std::array<Mobile::Rect,IconCount>    ink;
  };

}

#endif
