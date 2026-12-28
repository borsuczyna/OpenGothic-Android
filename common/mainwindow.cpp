#include "mainwindow.h"
#include "ui/cursorshape.h"

#include <Tempest/Except>
#include <Tempest/Painter>

#include <Tempest/Brush>
#include <Tempest/Pen>
#include <Tempest/Layout>
#include <Tempest/Application>
#include <Tempest/Log>
#ifdef __ANDROID__
#include <Tempest/AndroidApi>
#endif

#include "ui/dialogmenu.h"
#include "ui/menuroot.h"
#include "ui/stacklayout.h"
#include "ui/videowidget.h"

#include "utils/mouseutil.h"
#include "utils/string_frm.h"
#include "world/triggers/abstracttrigger.h"
#include "world/objects/npc.h"
#include "world/objects/item.h"
#include "game/originalsave.h"
#include "game/serialize.h"
#include "game/globaleffects.h"
#include "game/definitions/musicdefinitions.h"
#include "utils/gthfont.h"
#include "utils/haptics.h"
#include "game/savestore.h"
#include "game/combatfx.h"
#include "game/worldmarkers.h"
#include "scripting/gameapi.h"
#include "utils/dbgpainter.h"
#include "utils/crashlog.h"

#include "commandline.h"
#include "gothic.h"

using namespace Tempest;

MainWindow::MainWindow(Device& device)
  : Window(CommandLine::inst().isWindowMode() ? Normal : Maximized),device(device),swapchain(device,hwnd()),
    atlas(device),rootMenu(keycodec),inventory(keycodec),
    dialogs(inventory),document(keycodec),
    console(*this),
    modMenu(atlas),
#if defined(__MOBILE_PLATFORM__) && !defined(OPENGOTHIC_TOUCH_UI)
    mobileUi(player),
#endif
    player(dialogs,inventory) {
  Gothic::inst().onSettingsChanged.bind(this,&MainWindow::onSettings);
  onSettings();

  if(Gothic::inst().version().game==2)
    setWindowTitle("Gothic II"); else
    setWindowTitle("Gothic");

  if(!CommandLine::inst().isWindowMode()) {
    setFullscreen(true);
    }

  //renderer.resetSwapchain();
  setupUi();

  barBack    = Resources::loadTexture("BAR_BACK.TGA");
  barHp      = Resources::loadTexture("BAR_HEALTH.TGA");
  barMisc    = Resources::loadTexture("BAR_MISC.TGA");
  barMana    = Resources::loadTexture("BAR_MANA.TGA");

  focusImg   = Resources::loadTexture("FOCUS_HIGHLIGHT.TGA");

  loadBox    = Resources::loadTexture("PROGRESS.TGA");
  loadVal    = Resources::loadTexture("PROGRESS_BAR.TGA");

  Gothic::inst().onStartGame   .bind(this,&MainWindow::startGame);
  Gothic::inst().onLoadGame    .bind(this,&MainWindow::loadGame);
  Gothic::inst().onSaveGame    .bind(this,&MainWindow::saveGame);

  Gothic::inst().onStartLoading.bind(this,&MainWindow::onStartLoading);
  Gothic::inst().onWorldLoaded .bind(this,&MainWindow::onWorldLoaded);
  Gothic::inst().onSessionEnding.bind(this,&MainWindow::onSessionEnding);
  Gothic::inst().onSessionExit .bind(this,&MainWindow::onSessionExit);

  Gothic::inst().onVideo       .bind(this,&MainWindow::onVideo);

  Gothic::inst().onBenchmarkFinished.bind(this,&MainWindow::onBenchmarkFinished);

  if(const std::string defSave = Gothic::inst().defaultSave(); !defSave.empty()){
    Gothic::inst().load(defSave);
    rootMenu.popMenu();
    }
  else if(!CommandLine::inst().doStartMenu()) {
    startGame(Gothic::inst().defaultWorld());
    rootMenu.popMenu();
    }
  else {
    rootMenu.processMusicTheme();
    }

  funcKey[2] = Shortcut(*this,Event::M_NoModifier,Event::K_F2);
  funcKey[2].onActivated.bind(this, &MainWindow::onMarvinKey<Event::K_F2>);

  funcKey[3] = Shortcut(*this,Event::M_NoModifier,Event::K_F3);
  funcKey[3].onActivated.bind(this, &MainWindow::onMarvinKey<Event::K_F3>);

  funcKey[4] = Shortcut(*this,Event::M_NoModifier,Event::K_F4);
  funcKey[4].onActivated.bind(this, &MainWindow::onMarvinKey<Event::K_F4>);

  funcKey[5] = Shortcut(*this,Event::M_NoModifier,Event::K_F5);
  funcKey[5].onActivated.bind(this, &MainWindow::onMarvinKey<Event::K_F5>);

  funcKey[6] = Shortcut(*this,Event::M_NoModifier,Event::K_F6);
  funcKey[6].onActivated.bind(this, &MainWindow::onMarvinKey<Event::K_F6>);

  funcKey[7] = Shortcut(*this,Event::M_NoModifier,Event::K_F7);
  funcKey[7].onActivated.bind(this, &MainWindow::onMarvinKey<Event::K_F7>);

  funcKey[9] = Shortcut(*this,Event::M_NoModifier,Event::K_F9);
  funcKey[9].onActivated.bind(this, &MainWindow::onMarvinKey<Event::K_F9>);

  funcKey[10] = Shortcut(*this,Event::M_NoModifier,Event::K_F10);
  funcKey[10].onActivated.bind(this, &MainWindow::onMarvinKey<Event::K_F10>);

  displayPos = Shortcut(*this,Event::M_Alt,Event::K_P);
  displayPos.onActivated.bind(this, &MainWindow::onMarvinKey<Event::K_P>);
#ifdef OPENGOTHIC_TOUCH_UI
  setupMobileControls();
#endif
#ifdef __ANDROID__
  androidWindowGen = AndroidApi::nativeWindowGeneration();
  AndroidApi::setWindowLostHandler([](void* self) {
    reinterpret_cast<MainWindow*>(self)->androidWindowLost();
    }, this);
#endif
  Scripting::game::setup();
  }

MainWindow::~MainWindow() {
#ifdef __ANDROID__
  AndroidApi::setWindowLostHandler(nullptr,nullptr);
#endif
#ifdef OPENGOTHIC_TOUCH_UI
  androidControls.unbind();
#endif
  Scripting::ModHost::inst().stopAll();
  GameMusic::inst().stopMusic();
  Gothic::inst().cancelLoading();
  device.waitIdle();
  takeWidget(&dialogs);
  takeWidget(&inventory);
  takeWidget(&chapter);
  takeWidget(&document);
  takeWidget(&video);
  takeWidget(&rootMenu);
  takeWidget(&modMenu);
  // every child added by setupUi() is a member: removeAllWidgets() calls `delete` on whatever is left in the list
  takeWidget(&errorScreen);
#if defined(__MOBILE_PLATFORM__) && !defined(OPENGOTHIC_TOUCH_UI)
  takeWidget(&mobileUi);
#endif
  removeAllWidgets();
#ifdef OPENGOTHIC_TOUCH_UI
  // the sprites of the touch controls are copied to the inventory: give them all back while the atlas is alive
  inventory.setTouchSprites(Tempest::Sprite(),Tempest::Sprite());
  androidControls.releaseIcons();
#endif
  // unload
  Gothic::inst().setGame(std::unique_ptr<GameSession>());
  }

float MainWindow::uiScale() const {
  return SystemApi::uiScale(hwnd());
  }

void MainWindow::setupUi() {
  setLayout(new StackLayout());
  addWidget(&document);
  addWidget(&dialogs);
  addWidget(&inventory);
  addWidget(&chapter);
  addWidget(&video);
#if defined(__MOBILE_PLATFORM__) && !defined(OPENGOTHIC_TOUCH_UI)
  addWidget(&mobileUi);
#endif
  addWidget(&rootMenu);
  addWidget(&modMenu);
  addWidget(&errorScreen);

  rootMenu.setMainMenu();

  Gothic::inst().onDialogPipe  .bind(&dialogs,&DialogMenu::openPipe);
  Gothic::inst().onDialogGuest .bind(&dialogs,&DialogMenu::addGuest);
  Gothic::inst().onSceneLine   .bind(&dialogs,&DialogMenu::sceneLine);
  Gothic::inst().onDialogCameraReset.bind(this,&MainWindow::requestDialogCamera);
  Gothic::inst().onStopAllSounds.bind(&dialogs,&DialogMenu::stopSounds);
  Gothic::inst().onOpenTrade   .bind(&inventory,&InventoryMenu::trade);
  Gothic::inst().isNpcInDialogFn = std::bind(&DialogMenu::isNpcInDialog, &dialogs, std::placeholders::_1);

  Gothic::inst().onPrintScreen .bind(&dialogs,&DialogMenu::printScreen);
  Gothic::inst().onPrint       .bind(&dialogs,&DialogMenu::print);

  Gothic::inst().onIntroChapter.bind(&chapter, &ChapterScreen::show);
  Gothic::inst().onShowDocument.bind(this,&MainWindow::showDocument);
  Gothic::inst().onCloseSpriteMap.bind(&document,&DocumentMenu::closeSpriteMap);
  }

/// A letter or a recipe that the player reads from the inventory. The inventory is above the page in the order of the widgets, and it
/// stayed on the screen over the letter (the panel of the item, the slots, the numbers) and took the keys. The original engine closes it
/// for every document, in Gothic, Gothic II and in the mods, so it is closed here for every game.
void MainWindow::showDocument(const DocumentMenu::Show& doc) {
  if(inventory.isOpen()==InventoryMenu::State::Equip)
    inventory.close();
  document.show(doc);
  }

void MainWindow::paintEvent(PaintEvent& event) {
  // This frame's fence was waited before dispatchPaintEvent. Each in-flight
  // frame owns its preview meshes so resetting cannot free GPU-used buffers.
  dmaModels[cmdId].reset();
  Painter p(event);
  auto world = Gothic::inst().world();
  auto st    = Gothic::inst().checkLoading();

  if(!Gothic::inst().isInGame() && st==Gothic::LoadState::Idle && background.isEmpty()) {
    background = Resources::loadTextureUncached(CommandLine::inst().isHardcore() ? "STARTSCREEN_HARDCORE.TGA" : "STARTSCREEN.TGA");
    }

  if(world==nullptr && !background.isEmpty()) {
    p.setBrush(Color(0.0));
    p.drawRect(0,0,w(),h());

    if(st==Gothic::LoadState::Idle) {
      p.setBrush(Brush(background,Painter::NoBlend));
      p.drawRect(0,0,w(),h(),
                 0,0,background.w(),background.h());
      }
    }

  if(world!=nullptr) {
    world->globalFx()->scrBlend(p,Rect(0,0,w(),h()));
    }

  if(st!=Gothic::LoadState::Idle && st!=Gothic::LoadState::Finalize) {
    if(st==Gothic::LoadState::Saving) {
      drawSaving(p);
      } else {
      if(auto back = Gothic::inst().loadingBanner()) {
        p.setBrush(Brush(*back,Painter::NoBlend));
        p.drawRect(0,0,this->w(),this->h(),
                   0,0,back->w(),back->h());
        }
      if(loadBox!=nullptr && !loadBox->isEmpty()) {
        if(Gothic::inst().version().game==1) {
          int lw = int(w()*0.5);
          int lh = int(h()*0.05);
          drawLoading(p,(w()-lw)/2, int(h()*0.75), lw, lh);
          } else {
          drawLoading(p,int(w()*0.92)-loadBox->w(), int(h()*0.12), loadBox->w(),loadBox->h());
          }
        }
      }
    } else {
    if(world!=nullptr && world->view()){
      auto& camera = *Gothic::inst().camera();

      auto vp = camera.viewProj();
      p.setBrush(Color(1.0));

      drawMsg(p);
      drawDmaOverlay(p);

      auto focus = world->validateFocus(player.focus());
      if(auto* pl = Gothic::inst().player())
        world->script().dmaFocus(*pl,focus);
      // CoM hides the status of the player in a camera of a cutscene (OCGAME__UPDATEPLAYERSTATUS_REPLACECHECKINGGLOBALCUTSCENE)
      // a mod of Ikarus can hide the status of the player itself (MEM_Game.showPlayerStatus = 0)
      const bool inCamera = world->script().dmaCutsceneStatusHidden() || !world->script().dmaPlayerStatusShown();
      if(!inCamera) {
        paintFocus(p,focus,vp);
        CombatFx::inst().paint(p,vp,w(),h(),Gothic::interfaceScale(this));
        WorldMarkers::inst().paint(p,vp,w(),h(),Gothic::interfaceScale(this));
        }

#ifdef OPENGOTHIC_TOUCH_UI
      constexpr bool screenBars = false;
#else
      const bool     screenBars = !Gothic::inst().isDesktop();
#endif
      // CoM 2.0: the life is shown in the drinking contest also when the rest of the status is hidden
      if(auto pl = Gothic::inst().player(); pl!=nullptr && (!inCamera || world->script().dmaAlwaysShowHpBar()) && !pl->isDead()){
#ifdef OPENGOTHIC_TOUCH_UI
        drawTouchBars(p,*pl);
#endif
        if (screenBars) {
          auto& opt = Gothic::options();
          float hp  = float(pl->attribute(ATR_HITPOINTS))/float(pl->attribute(ATR_HITPOINTSMAX));
          float mp  = float(pl->attribute(ATR_MANA))     /float(pl->attribute(ATR_MANAMAX));

          bool showHealthBar = opt.showHealthBar;
          bool showManaBar   = (opt.showManaBar==2) || (opt.showManaBar==1 && (pl->weaponState()==WeaponState::Mage || inventory.isActive())) ||
                               world->script().dmaCanShowManaBar();
          bool showSwimBar   = (opt.showSwimBar==2) || (opt.showSwimBar==1 && pl->isDive());

          if(showHealthBar)
            drawBar(p,barHp, 10, h()-10, hp, AlignLeft | AlignBottom);
          if(showManaBar)
            drawBar(p,barMana, w()-10, h()-10, mp, AlignRight | AlignBottom);
          if(showSwimBar) {
            auto     v  = float(pl->diveTimeLimit())/1000.f;
            if(v>0) {
              auto t = float(pl->diveTime())/1000.f;
              drawBar(p,barMisc,w()/2,h()-10, (v-t)/(v), AlignHCenter | AlignBottom);
              }
            }
          }
        }
      }
    }

  if(auto c = Gothic::inst().camera()) {
    DbgPainter dbg(p,c->viewProj(),w(),h());
    c->debugDraw(dbg);
    if(world!=nullptr) {
      world->marchPoints(dbg);
      world->marchInteractives(dbg);
      world->view()->dbgLights(dbg);
      world->marchCsCameras(dbg);
      }
    }

  renderer.dbgDraw(p);

  const float scale = Gothic::interfaceScale(this);
  if(Gothic::inst().doFrate() && !Gothic::inst().isDesktop()) {
    char fpsT[64]={};
    std::snprintf(fpsT,sizeof(fpsT),"fps = %.2f",fps.get());

    auto& fnt = Resources::font(scale);
    fnt.drawText(p,5,fnt.pixelSize()+5,fpsT);
    }

  if(!Gothic::inst().isDesktop() && world!=nullptr) {
    if(Gothic::inst().doClock()) {
      auto hour = world->time().hour();
      auto min  = world->time().minute();
      auto& fnt = Resources::font(scale);
      string_frm clockT(int(hour),":",int(min));
      fnt.drawText(p,w()-fnt.textSize(clockT).w-5,fnt.pixelSize()+5,clockT);
      }

    auto c = Gothic::inst().camera();
    if(Gothic::inst().doVobBox() && c!=nullptr) {
      DbgPainter dbg(p,c->viewProj(),w(),h());
      world->drawVobBoxNpcNear(dbg);
      }

    if(Gothic::inst().doVobRays() && c!=nullptr) {
      DbgPainter dbg(p,c->viewProj(),w(),h());
      player.drawVobRay(dbg);
      }
    }

  if(auto wx = Gothic::inst().worldView()) {
    wx->dbgClusters(p, Vec2(float(w()), float(h())));
    }
  }

#ifdef __ANDROID__
void MainWindow::androidWindowLost() {
  // Android takes the surface when the game goes to the background: the swapchain leaves it now (else, after the return, the
  // frames went to the dead surface: a black screen). The port of New Balance, fixes 73 and 74.
  for(auto& i:fence)
    i.wait();
  device.waitIdle();
  swapchain.reset();   // no native window: the swapchain and its surface are destroyed, nothing new is made
  androidWindowGen = AndroidApi::nativeWindowGeneration();
  }

bool MainWindow::androidWindowCheck() {
  // after the background the window has the same size, so no resize event comes: the swapchain is made here on the new
  // surface. false: nothing to draw on
  const auto gen = AndroidApi::nativeWindowGeneration();
  if(gen!=androidWindowGen || swapchain.imageCount()==0) {
    for(auto& i:fence)
      i.wait();
    device.waitIdle();
    swapchain.reset();
    androidWindowGen = gen;
    if(swapchain.imageCount()==0)
      return false;
    Log::i("android: the swapchain is made anew (",swapchain.w(),"x",swapchain.h(),")");
    if(auto camera = Gothic::inst().camera())
      camera->setViewport(swapchain.w(),swapchain.h());
    }
  return true;
  }
#endif

void MainWindow::resizeEvent(SizeEvent&) {
  for(auto& i:fence)
    i.wait();
  swapchain.reset();
  if(auto camera = Gothic::inst().camera())
    camera->setViewport(swapchain.w(),swapchain.h());

  if(SystemApi::isFullscreen(hwnd())) {
    setCursorPosition(Point(w()/2,h()/2));
    }

  dMouse = Point();
  }

void MainWindow::mouseDownEvent(MouseEvent &event) {
#if defined(OPENGOTHIC_TOUCH_UI) && !defined(__ANDROID__)
  // The mouse emulates a touch screen: left button is a finger, right button is "back"
  if(event.button==Event::ButtonLeft)
    androidControls.pointerDown(0,float(event.x),float(event.y)); else
  if(event.button==Event::ButtonRight)
    androidControls.physical(Mobile::Key::Escape,true);
  return;
#endif
  if(event.button<sizeof(mouseP))
    mouseP[event.button]=true;
  if(auto* world = Gothic::inst().world(); world!=nullptr && !rootMenu.isActive() && !video.isActive() && !dialogs.wantsText()) {
    const auto code = KeyCodec::scriptKeyCode(event.button);
    if(code>0 && size_t(code)<dmaKeysDown.size() && !dmaKeysDown[size_t(code)]) {
      dmaKeysDown[size_t(code)] = true;
      world->script().dmaKeyState(code,true);
      world->script().dmaKey(code);
      }
    }
  auto act     = keycodec.tr(event);
  auto mapping = keycodec.mapping(event);
  player.onKeyPressed(act,KeyEvent::K_NoKey,mapping);
  }

void MainWindow::mouseUpEvent(MouseEvent &event) {
#if defined(OPENGOTHIC_TOUCH_UI) && !defined(__ANDROID__)
  if(event.button==Event::ButtonLeft)
    androidControls.pointerUp(0,float(event.x),float(event.y)); else
  if(event.button==Event::ButtonRight)
    androidControls.physical(Mobile::Key::Escape,false);
  return;
#endif
  const auto code = KeyCodec::scriptKeyCode(event.button);
  if(code>0 && size_t(code)<dmaKeysDown.size()) {
    dmaKeysDown[size_t(code)] = false;
    if(auto* world = Gothic::inst().world())
      world->script().dmaKeyState(code,false);
    }
  auto act     = keycodec.tr(event);
  auto mapping = keycodec.mapping(event);
  player.onKeyReleased(act,mapping);
  if(event.button<sizeof(mouseP))
    mouseP[event.button]=false;
  }

void MainWindow::mouseDragEvent(MouseEvent &event) {
#if defined(OPENGOTHIC_TOUCH_UI) && !defined(__ANDROID__)
  if(event.button==Event::ButtonLeft)
    androidControls.pointerMove(0,float(event.x),float(event.y));
  return;
#endif
  const bool fs = SystemApi::isFullscreen(hwnd());
  if(!mouseP[Event::ButtonLeft] && !fs)
    return;
  if(player.focus().npc && !fs)
    return;
  processMouse(event,true);
  }

void MainWindow::mouseMoveEvent(MouseEvent &event) {
#if defined(OPENGOTHIC_TOUCH_UI) && !defined(__ANDROID__)
  (void)event;
  return;
#endif
  processMouse(event,SystemApi::isFullscreen(hwnd()));
  }

void MainWindow::processMouse(MouseEvent& event, bool enable) {
  auto center = Point(w()/2,h()/2);
  if(enable && event.pos()!=center && hasFocus()) {
    dMouse += (event.pos()-center);
    setCursorPosition(center);
    }
  }

void MainWindow::tickMouse(uint64_t dt) {
  auto camera = Gothic::inst().camera();
  if(auto* world = Gothic::inst().world()) {
    // the scripts read the mouse first (LeGo Cursor); what they leave of it turns the camera
    int wheel = dWheel;
    world->script().dmaMouse(dMouse.x,dMouse.y,wheel,mouseP[Event::ButtonLeft],mouseP[Event::ButtonMid],mouseP[Event::ButtonRight]);
    }
  dWheel = 0;
  if(dialogs.hasContent() || Gothic::inst().isPause() || camera==nullptr || camera->isCutscene()) {
    dMouse = Point();
    return;
    }

  const bool enableMouse = Gothic::inst().settingsGetI("GAME","enableMouse");
  if(enableMouse==0) {
    dMouse = Point();
    return;
    }

  if(dMouse==Point())
    return;

  const bool  camLookaroundInverse = Gothic::inst().settingsGetI("GAME","camLookaroundInverse");
  const float mouseSensitivity     = Gothic::inst().settingsGetF("GAME","mouseSensitivity")/MouseUtil::mouseSysSpeed();
  PointF dpScaled = PointF(float(dMouse.x)*mouseSensitivity,float(dMouse.y)*mouseSensitivity);
  dpScaled.x/=float(w());
  dpScaled.y/=float(h());
  if(camLookaroundInverse)
    dpScaled.y *= -1.f;

  static float mul = 270.f;
  dpScaled *= mul;

  static float psMax = 720.f;
  const float  dtF   = float(dt)/1000.f;
  dpScaled.x = std::clamp(dpScaled.x, -(psMax*dtF), psMax*dtF);
  dpScaled.y = std::clamp(dpScaled.y, -(psMax*dtF), psMax*dtF);

  // Log::d("mouse dMouse   = ", dMouse.x,   ", ", dMouse.y);
  // Log::d("mouse dpScaled = ", dpScaled.x, ", ", dpScaled.y);

  camera->onRotateMouse(PointF(dpScaled.y,-dpScaled.x));
  if(!inventory.isActive()) {
    player.onRotateMouse(-dpScaled.x, -dpScaled.y);
    }

  dMouse = Point();
  }

void MainWindow::onSettings() {
  auto zMaxFps = Gothic::options().fpsLimit;
  if(zMaxFps<=0)
    zMaxFps = Gothic::inst().settingsGetI("ENGINE", "zMaxFps");
#ifdef OPENGOTHIC_TOUCH_UI
  zMaxFps = std::clamp(AndroidInput::preferences().fps,30,60);
#endif
  if(zMaxFps>0)
    maxFpsInv = 1000u/uint64_t(zMaxFps); else
    maxFpsInv = 0;
  }

void MainWindow::mouseWheelEvent(MouseEvent &event) {
  dWheel += event.delta;
  if(auto camera = Gothic::inst().camera())
    camera->changeZoom(event.delta);
  }

void MainWindow::keyDownEvent(KeyEvent &event) {
  if(errorScreen.isActive()) {
    event.accept();
    errorScreen.keyDownEvent(event);
    uiKeyUp=&errorScreen;
    return;
    }
  if(modMenu.isActive()) {
    event.accept();
    modMenu.keyDownEvent(event);
    uiKeyUp=&modMenu;
    return;
    }
  Scripting::game::keyEvent(event,true);

  // the mods of Ikarus and LeGo hook the keys of the game (oCGame::HandleEvent), once for a press
  if(auto* w = Gothic::inst().world(); w!=nullptr && !rootMenu.isActive() && !video.isActive() && !dialogs.wantsText()) {
    const int32_t code = KeyCodec::scriptKeyCode(event.key);
    if(code>0 && code<int32_t(dmaKeysDown.size()) && !dmaKeysDown[size_t(code)]) {
      dmaKeysDown[size_t(code)] = true;
      w->script().dmaKeyState(code,true);
      w->script().dmaKey(code);
      }
    }

  if(video.isActive()){
    event.accept();
    video.keyDownEvent(event);
    if(event.isAccepted()){
      uiKeyUp=&video;
      return;
      }
    }

  if(rootMenu.isActive()) {
    event.accept();
    rootMenu.keyDownEvent(event);
    if(event.isAccepted()){
      uiKeyUp=&rootMenu;
      return;
      }
    }

  if(chapter.isActive()){
    event.accept();
    chapter.keyDownEvent(event);
    if(event.isAccepted()){
      uiKeyUp=&chapter;
      return;
      }
    }

  if(document.isActive()){
    event.accept();
    document.keyDownEvent(event);
    if(event.isAccepted()){
      uiKeyUp=&document;
      return;
      }
    }

  if(dialogs.isActive()){
    event.accept();
    dialogs.keyDownEvent(event);
    if(event.isAccepted()){
      uiKeyUp=&dialogs;
      return;
      }
    }

  if(inventory.isActive()){
    event.accept();
    inventory.keyDownEvent(event);
    if(event.isAccepted()){
      uiKeyUp=&inventory;
      return;
      }
    }
  uiKeyUp=nullptr;

  auto act     = keycodec.tr(event);
  auto mapping = keycodec.mapping(event);
  player.onKeyPressed(act,event.key,mapping);

  if(event.key==Event::K_F11) {
    auto tex = renderer.screenshoot(cmdId, Size(int(swapchain.w()),int(swapchain.h())));
    auto pm  = device.readPixels(textureCast<const Texture2d&>(tex));
    pm.save("dbg.png");
    }
  event.accept();
  }

void MainWindow::keyRepeatEvent(KeyEvent& event) {
  if(modMenu.isActive()) {
    event.accept();
    modMenu.keyRepeatEvent(event);
    return;
    }
  if(uiKeyUp==&video){
    if(event.isAccepted())
      return;
    }
  if(uiKeyUp==&rootMenu){
    rootMenu.keyRepeatEvent(event);
    if(event.isAccepted())
      return;
    }
  if(uiKeyUp==&chapter){
    if(event.isAccepted())
      return;
    }
  if(uiKeyUp==&document){
    if(event.isAccepted())
      return;
    }
  if(uiKeyUp==&dialogs){
    dialogs.keyRepeatEvent(event);
    if(event.isAccepted())
      return;
    }
  if(uiKeyUp==&inventory){
    inventory.keyRepeatEvent(event);
    if(event.isAccepted())
      return;
    }
  }

void MainWindow::keyUpEvent(KeyEvent &event) {
  if(uiKeyUp==&errorScreen) {
    event.accept();
    errorScreen.keyUpEvent(event);
    uiKeyUp = nullptr;
    return;
    }
  Scripting::game::keyEvent(event,false);
  {
  const int32_t code = KeyCodec::scriptKeyCode(event.key);
  if(code>0 && code<int32_t(dmaKeysDown.size())) {
    dmaKeysDown[size_t(code)] = false;
    if(auto* w = Gothic::inst().world())
      w->script().dmaKeyState(code,false);
    }
  }
  if(uiKeyUp==&modMenu) {
    uiKeyUp = nullptr;
    modMenu.keyUpEvent(event);
    return;
    }
  if(uiKeyUp==&video){
    video.keyUpEvent(event);
    if(event.isAccepted())
      return;
    }
  if(uiKeyUp==&rootMenu){
    if(event.isAccepted())
      return;
    }
  if(uiKeyUp==&chapter){
    chapter.keyUpEvent(event);
    if(event.isAccepted())
      return;
    }
  if(uiKeyUp==&document){
    document.keyUpEvent(event);
    if(event.isAccepted())
      return;
    }
  if(uiKeyUp==&dialogs){
    dialogs.keyUpEvent(event);
    if(event.isAccepted())
      return;
    }
  if(uiKeyUp==&inventory){
    inventory.keyUpEvent(event);
    if(event.isAccepted())
      return;
    }


  auto act     = keycodec.tr(event);
  auto mapping = keycodec.mapping(event);

  if(sceneLocksUi() && (act==KeyCodec::Escape || act==KeyCodec::Log || act==KeyCodec::Status || act==KeyCodec::Inventory)) {
    clearInput();
    return;
    }

  std::string_view menuEv;
  if(act==KeyCodec::Escape)
    menuEv = Gothic::inst().menuMain();
  else if(act==KeyCodec::Log)
    menuEv = "MENU_LOG";
  else if(act==KeyCodec::Status)
    menuEv = "MENU_STATUS";

  if(!menuEv.empty()) {
    rootMenu.setMenu(menuEv,act);
    rootMenu.showVersion(act==KeyCodec::Escape);
    if(auto pl = Gothic::inst().player())
      rootMenu.setPlayer(*pl);
    clearInput();
    }
  else if(act==KeyCodec::Inventory && !dialogs.isActive()) {
    if(inventory.isActive()) {
      inventory.close();
      } else {
      auto pl = Gothic::inst().player();
      if(pl!=nullptr)
        inventory.open(*pl);
      }
    clearInput();
    }
  player.onKeyReleased(act, mapping);
  }

void MainWindow::focusEvent(FocusEvent &event) {
#ifdef OPENGOTHIC_TOUCH_UI
  if(!event.in) {
    androidControls.cancel();
    clearInput();
    dMouse = Point();
    }
#endif
#ifdef __ANDROID__
  // the game in the background waits for the player: the sound (effects and music) must not go on meanwhile
  if(!event.in && AndroidInput::preferences().background!=0)
    Gothic::inst().setSoundOutputPaused(true);
  if(event.in)
    Gothic::inst().setSoundOutputPaused(false);
#endif
  if(!event.in) {
    clearInput();
    return;
    }
  dMouse = Point();

  if(SystemApi::isFullscreen(hwnd()))
    setCursorPosition(Point(w()/2,h()/2));
  }

void MainWindow::paintFocus(Painter& p, const Focus& focus, const Matrix4x4& vp) {
  if(!focus || dialogs.isActive())
    return;

  const float scale = Gothic::interfaceScale(this);
  auto        world = Gothic::inst().world();
  auto        pl    = world==nullptr ? nullptr : world->player();
  if(pl==nullptr)
    return;

  auto pw  = 1.f;
  auto pos = focus.displayPosition();
  vp.project(pos.x,pos.y,pos.z,pw);

  if(pw<=0.f)
    return;

  pos /= pw;

  int   ix  = int((0.5f*pos.x+0.5f)*float(w()));
  int   iy  = int((0.5f*pos.y+0.5f)*float(h()));
  auto& fnt = Resources::font(scale);

  auto tsize = fnt.textSize(focus.displayName());
  ix-=tsize.w/2;
  if(iy<tsize.h)
    iy = tsize.h;
  if(iy>h())
    iy = h();
  uint32_t nameColor = 0;
  if(world->script().dmaFocusNameColor(nameColor)) {
    // LeGo FocusNames: the color of the name by the attitude to the hero
    const auto cl = Tempest::Color(float((nameColor>>16)&0xFF)/255.f,float((nameColor>>8)&0xFF)/255.f,
                                   float(nameColor&0xFF)/255.f,float((nameColor>>24)&0xFF)/255.f);
    fnt.tinted(cl).drawText(p,ix,iy,focus.displayName());
    } else {
    fnt.drawText(p,ix,iy,focus.displayName());
    }

  if(focus.npc!=nullptr && !focus.npc->isDead() &&
     world->script().dmaShowFocusBar(*focus.npc)) {   // CoM: no bar for the companions
    float hp = float(focus.npc->attribute(ATR_HITPOINTS))/float(focus.npc->attribute(ATR_HITPOINTSMAX));
    drawBar(p,barHp, w()/2,10, hp, AlignHCenter|AlignTop);

    // a mod asks for it (combat.configure): health of the enemy as a number, right under its bar
    const auto co = Scripting::ModHost::inst().combatOptions();
    if(co.active && co.showEnemyHp && barBack!=nullptr) {
      const int   barW = int(200.f*scale*float(std::min(w(),800))/800.f);
      const int   barH = int(float(barBack->h())*float(barW)/float(std::max(barBack->w(),1)));
      const std::string text = std::to_string(focus.npc->attribute(ATR_HITPOINTS))+"/"+
                               std::to_string(focus.npc->attribute(ATR_HITPOINTSMAX));
      const auto  ts   = fnt.textSize(text);
      const int   tx   = w()/2-ts.w/2;
      const int   ty   = 10+barH+ts.h;
      const uint32_t c = co.colorEnemyHp;
      const auto color = Tempest::Color(float((c>>16)&0xFF)/255.f,float((c>>8)&0xFF)/255.f,float(c&0xFF)/255.f,1.f);
      fnt.tinted(Tempest::Color(0.f,0.f,0.f,0.85f)).drawText(p,tx+1,ty+1,text);
      fnt.tinted(color).drawText(p,tx,ty,text);
      }
    }

  const int foc = Gothic::settingsGetI("GAME","highlightMeleeFocus");
  if(focus.npc!=nullptr  &&
     (foc==1 || foc==3) &&
     player.isPressed(KeyCodec::ActionGeneric) &&
     pl->weaponState()!=WeaponState::NoWeapon &&
     pl->weaponState()!=WeaponState::Fist) {
    auto tr = vp;
    tr.mul(focus.npc->transform());

    const auto b    = focus.npc->bounds();
    const auto bbox = b.bbox; //focus.npc->bBox();

    Vec3 bx[] = {
      {bbox[0].x, bbox[0].y, bbox[0].z},
      {bbox[1].x, bbox[0].y, bbox[0].z},
      {bbox[1].x, bbox[1].y, bbox[0].z},
      {bbox[0].x, bbox[1].y, bbox[0].z},
      {bbox[0].x, bbox[0].y, bbox[1].z},
      {bbox[1].x, bbox[0].y, bbox[1].z},
      {bbox[1].x, bbox[1].y, bbox[1].z},
      {bbox[0].x, bbox[1].y, bbox[1].z},
      };

    int min[2]={ix,iy-20}, max[2]={ix,iy-20};
    for(int i=0; i<8; ++i) {
      tr.project(bx[i]);
      int x = int((bx[i].x*0.5f+0.5f)*float(w()));
      int y = int((bx[i].y*0.5f+0.5f)*float(h()));
      min[0] = std::min(x,min[0]);
      min[1] = std::min(y,min[1]);
      max[0] = std::max(x,max[0]);
      max[1] = std::max(y,max[1]);
      }

    paintFocus(p,Rect(min[0],min[1],max[0]-min[0],max[1]-min[1]));
    }

  // focusImg
  /*
  if(auto pl = focus.interactive){
    pl->marchInteractives(p,vp,w(),h());
    }*/
  }

void MainWindow::paintFocus(Painter& p, Rect rect) {
  if(focusImg==nullptr)
    return;
  const int w2 = focusImg->w();
  const int h2 = focusImg->h();
  const int w  = w2/2;
  const int h  = h2/2;

  if(rect.w<w) {
    int dw = w-rect.w;
    rect.x -= dw/2;
    rect.w += dw;
    }
  if(rect.h<h) {
    int dh = h-rect.h;
    rect.y -= dh/2;
    rect.h += dh;
    }

  p.setBrush(Brush(*focusImg,Painter::Add));
  p.drawRect(rect.x,         rect.y,         w,h, 0,0, w, h);
  p.drawRect(rect.x+rect.w-w,rect.y,         w,h, w,0, w2,h);
  p.drawRect(rect.x,         rect.y+rect.h-h,w,h, 0,h, w, h2);
  p.drawRect(rect.x+rect.w-w,rect.y+rect.h-h,w,h, w,h, w2,h2);
  }

void MainWindow::drawBar(Painter &p, const Tempest::Texture2d* bar, int x, int y, float v, AlignFlag flg) {
  const float scale = Gothic::interfaceScale(this);
  drawBar(p,bar,x,y,int(200.f*scale*float(std::min(w(),800))/800.f),v,flg);
  }

void MainWindow::drawBar(Painter &p, const Tempest::Texture2d* bar, int x, int y, int width, float v, AlignFlag flg) {
  if(barBack==nullptr || bar==nullptr)
    return;
  const float destW   = float(width);
  const float k       = float(destW)/float(std::max(barBack->w(),1));
  const float destH   = float(barBack->h())*k;
  const float destHin = float(destH)*24.f/32.f;
  //const float destHin = 20;//float(destH)*24.f/32.f;

  v = std::max(0.f,std::min(v,1.f));
  if(flg & AlignRight)
    x-=int(destW);
  else if(flg & AlignHCenter)
    x-=int(destW)/2;
  if(flg & AlignBottom)
    y-=int(destH);

  p.setBrush(*barBack);
  p.drawRect(x,y,int(destW),int(destH), 0,0,barBack->w(),barBack->h());

  int   dy = int(0.5f*(destH-destHin));
  float pd = 9.f*k;
  p.setBrush(*bar);
  p.drawRect(x+int(pd),y+dy,int(float(destW-pd*2)*v),int(destHin),
             0,0,bar->w(),bar->h());
  }

#ifdef OPENGOTHIC_TOUCH_UI
/// The bars of the original interface: life on the left above the hotbar, mana on the right, oxygen under water
void MainWindow::drawTouchBars(Painter& p, Npc& pl) {
  const auto mode = mobileContext();
  const float hp  = float(pl.attribute(ATR_HITPOINTS))/float(std::max(1,pl.attribute(ATR_HITPOINTSMAX)));
  const float mp  = float(pl.attribute(ATR_MANA))/float(std::max(1,pl.attribute(ATR_MANAMAX)));

  // optional numbers (the settings of the touch interface): never inside of a bar, so the bars stay as they are
  const auto  pref      = AndroidInput::preferences();
  const bool  numbers   = pref.hudNumbers!=0;
  const bool  xp        = pref.hudXp!=0;
  const auto  hpText    = std::to_string(pl.attribute(ATR_HITPOINTS))+"/"+
                          std::to_string(pl.attribute(ATR_HITPOINTSMAX));
  const auto  mpText    = std::to_string(pl.attribute(ATR_MANA))+"/"+std::to_string(pl.attribute(ATR_MANAMAX));
  const auto  xpText    = std::to_string(pl.experience())+"/"+std::to_string(pl.experienceNext());
  auto        hudFont   = Resources::font(Gothic::interfaceScale(this)*1.3f);
  // the text is drawn twice, the dark one is a shadow: it can be read on any background
  auto drawText = [&](const std::string& text, int x, int baseline) {
    hudFont.tinted(Tempest::Color(0.f,0.f,0.f,0.85f)).drawText(p,x+1,baseline+1,text);
    hudFont.tinted(Tempest::Color(1.f,1.f,1.f,1.f)).drawText(p,x,baseline,text);
    };
  auto barHeight = [&](int width) {
    return barBack==nullptr ? 0 : int(float(barBack->h())*float(width)/float(std::max(barBack->w(),1)));
    };

  if(mode==Mobile::Mode::Inventory) {
    const int width = int(200.f*Gothic::interfaceScale(this)*float(std::min(w(),800))/800.f);
    const int yMana = 10+int(float(width)*0.125f)+2;
    drawBar(p,barHp,10,10,width,hp,AlignLeft);
    drawBar(p,barMana,10,yMana,width,mp,AlignLeft);
    // the numbers stand to the right of the bars, the experience under them
    const int bh = barHeight(width);
    hudFont.fit(hpText,w()-width-18,yMana-10);
    hudFont.fit(mpText,w()-width-18,yMana-10);
    const int th = hudFont.textSize(hpText).h;
    if(numbers) {
      drawText(hpText,10+width+8,10+(bh+th)/2);
      drawText(mpText,10+width+8,yMana+(bh+th)/2);
      }
    if(xp)
      drawText(xpText,10,yMana+bh+th+4);
    return;
    }
  if(mode!=Mobile::Mode::Game)
    return;
  // the bars go with the controls: no stick and no hotbar in a cutscene, on a pause, when the player is down, in the settings
  if(androidControls.settingsVisible() || !(androidControls.movementAvailable() || androidControls.editingHud()))
    return;

  // above the hotbar of the controls, same units as the model
  // the hotbar follows the size of the buttons (settings), so do the bars over it
  const float s     = std::min(float(w())/1000.f,float(h())/440.f);
  const float slot  = Mobile::hotbarSlot(float(pref.buttons)/100.f);
  const int   half  = int(slot*5*s);
  const int   width = int(slot*3.2f*s);   // the frame keeps its proportions, so it is not too tall
  const int   y     = h()-int((Mobile::HotbarBottom+slot+9)*s);

  // the bars stand over the ends of the hotbar
  drawBar(p,barHp,w()/2-half,y,width,hp,AlignLeft | AlignBottom);
  if(const int over = pl.world().script().dmaOverheal(); over>0 && barBack!=nullptr) {
    // CoM 2.0: the end of the bar is the life over the limit, the spell takes it back with the time
    const float maxHp = float(std::max(1,pl.attribute(ATR_HITPOINTSMAX)));
    const float from  = std::max(0.f,1.f-float(over)/maxHp);
    const float k     = float(width)/float(std::max(barBack->w(),1));
    const float in    = float(width)-18.f*k;
    const float destH = float(barBack->h())*k;
    const int   x0    = w()/2-half+int(9.f*k+in*from);
    const int   x1    = w()/2-half+int(9.f*k+in*std::min(hp,1.f));
    if(x1>x0) {
      p.setBrush(Color(1.f,125.f/255.f,50.f/255.f,0.75f));
      p.drawRect(x0,y-int(destH)+int(destH/8.f),x1-x0,int(destH*0.75f));
      }
    }
  const int xr = w()/2+half-width;
  if(pl.isDive()) {
    const float total = float(pl.diveTimeLimit())/1000.f;
    const float left  = total>0 ? (total-float(pl.diveTime())/1000.f)/total : 0.f;
    drawBar(p,barMisc,xr,y,width,left,AlignLeft | AlignBottom);
    } else {
    drawBar(p,barMana,xr,y,width,mp,AlignLeft | AlignBottom);
    }

  const int bh = barHeight(width);
  if(numbers) {
    hudFont.fit(hpText,width,h());
    hudFont.fit(mpText,width,h());
    }
  if(xp)
    hudFont.fit(xpText,2*(half-width)-4,h());
  const int th = hudFont.textSize(hpText).h;
  if(numbers) {
    // centered over the bars (the text is above the frame, not in it)
    const int top = y-bh-2;
    drawText(hpText,w()/2-half+(width-hudFont.textSize(hpText).w)/2,top);
    if(!pl.isDive())
      drawText(mpText,xr+(width-hudFont.textSize(mpText).w)/2,top);
    }
  if(xp) {
    // between the bars, on the level of the frames
    drawText(xpText,w()/2-hudFont.textSize(xpText).w/2,y-(bh-th)/2);
    }
  }
#endif

void MainWindow::drawMsg(Tempest::Painter& p) {
  if(barBack==nullptr)
    return;
  const float scale   = Gothic::interfaceScale(this);
  const float destW   = 200.f*scale*float(std::min(w(),800))/800.f;
  const float k       = float(destW)/float(std::max(barBack->w(),1));
  const float destH   = float(barBack->h())*k;

  const int y = 10 + int(destH) + 10;
  dialogs.drawMsg(p, y);
  }

/// The views and the texts that the scripts of Ikarus and LeGo put on the screen (bars, messages, windows of the mods)
void MainWindow::drawDmaOverlay(Tempest::Painter& p) {
  auto* world = Gothic::inst().world();
  if(world==nullptr || !world->script().hasDma())
    return;

  dmaOverlay.clear();
  world->script().dmaOverlay(dmaOverlay,w(),h());
  if(dmaOverlay.empty())
    return;

  const float sx    = float(w())/8192.f;
  const float sy    = float(h())/8192.f;
  const float scale = std::min(float(w())/800.f,float(h())/600.f);

  auto brushColor = [](uint32_t c) {
    return Color(float((c>>16)&0xFF)/255.f, float((c>>8)&0xFF)/255.f, float(c&0xFF)/255.f, float((c>>24)&0xFF)/255.f);
    };

  for(auto& it:dmaOverlay) {
    const auto color = brushColor(it.color);
    if(color.a()<=0.01f)
      continue;
    if(it.kind==GameScript::DmaOverlayItem::Model) {
      if(it.model!=nullptr && it.model->user_ptr!=nullptr) {
        const auto* item = reinterpret_cast<const Item*>(it.model->user_ptr);
        const auto width = int(it.w*sx), height = int(it.h*sy);
        if(width>0 && height>0)
          dmaModels[cmdId].drawItem(int(it.x*sx),int(it.y*sy),width,height,*item);
        }
      } else if(it.kind==GameScript::DmaOverlayItem::Triangle) {
      if(const auto* tex = Resources::loadTexture(it.name)) {
        const auto blend = it.blend==1 ? Painter::NoBlend : it.blend==3 ? Painter::Add : Painter::Alpha;
        p.setBrush(Brush(*tex,color,blend));
        const auto& a = it.vertices[0];
        const auto& b = it.vertices[1];
        const auto& c = it.vertices[2];
        const float tw = float(tex->w()), th = float(tex->h());
        p.drawTriangle(a.x*sx,a.y*sy,a.u*tw,a.v*th,
                       b.x*sx,b.y*sy,b.u*tw,b.v*th,
                       c.x*sx,c.y*sy,c.u*tw,c.v*th);
        }
      } else if(it.kind==GameScript::DmaOverlayItem::Image) {
      const int x = int(it.x*sx), y = int(it.y*sy), iw = int(it.w*sx), ih = int(it.h*sy);
      if(iw<=0 || ih<=0)
        continue;
      if(it.name=="DEFAULT.TGA") {
        p.setBrush(color);
        p.drawRect(x,y,iw,ih);
        continue;
        }
      if(const Tempest::Texture2d* tex = Resources::loadTexture(it.name)) {
        p.setBrush(Brush(*tex,color));
        p.drawRect(x,y,iw,ih,0,0,tex->w(),tex->h());
        }
      } else {
      const auto fnt = Resources::font(it.font,Resources::FontType::Normal,scale).tinted(color);
      fnt.drawText(p,int(it.x*sx),int(it.y*sy)+fnt.pixelSize(),it.name);
      }
    }
  p.setBrush(Color(1.0));
  }

void MainWindow::drawProgress(Painter &p, int x, int y, int w, int h, float v) {
  if(v<0.1f)
    v=0.1f;
  p.setBrush(*loadBox);
  p.drawRect(x,y,w,h, 0,0,loadBox->w(),loadBox->h());

  int paddL = int((float(w)*75.f)/float(loadBox->w()));
  int paddT = int((float(h)*10.f)/float(loadBox->h()));

  if(Gothic::inst().version().game==1) {
    paddL = int((float(w)*30.f)/float(loadBox->w()));
    paddT = int((float(h)* 5.f)/float(loadBox->h()));
    }

  p.setBrush(*loadVal);
  p.drawRect(x+paddL,y+paddT,int(float(w-2*paddL)*v),h-2*paddT,
             0,0,loadVal->w(),loadVal->h());
  }

void MainWindow::drawLoading(Painter &p, int x, int y, int w, int h) {
  float v = float(Gothic::inst().loadingProgress())/100.f;
  drawProgress(p,x,y,w,h,v);
  }

void MainWindow::drawSaving(Painter &p) {
  if(auto back = Gothic::inst().loadingBanner()) {
    p.setBrush(Brush(*back,Painter::NoBlend));
    p.drawRect(0,0,this->w(),this->h(),
               0,0,back->w(),back->h());
    }

  if(saveback==nullptr)
    saveback = Resources::loadTexture("SAVING.TGA");
  if(saveback==nullptr)
    return;

  const float scale = Gothic::interfaceScale(this);
  int         szX   = Gothic::options().saveGameImageSize.w;
  int         szY   = Gothic::options().saveGameImageSize.h;

  if(szX<=460 || szY<=300) {
    // way too small otherwise
    szX = 460;
    szY = 300;
    }
  szX = int(float(szX)*scale);
  szY = int(float(szY)*scale);
  drawSaving(p,*saveback,szX,szY,scale);
  }

void MainWindow::drawSaving(Painter& p, const Tempest::Texture2d& back, int sw, int sh, float scale) {
  const int x = (w()-sw)/2, y = (h()-sh)/2;

  // SAVING.TGA is semi-transparent image with the idea to accomulate alpha over time
  // ... for loop for now
  p.setBrush(back);
  for(int i=0;i<10;++i) {
    p.drawRect(x,y,sw,sh, 0,0,back.w(),back.h());
    }

  float v = float(Gothic::inst().loadingProgress())/100.f;
  drawProgress(p, x+int(100.f*scale), y+sh-int(75.f*scale), sw-2*int(100.f*scale), int(40.f*scale), v);
  }

void MainWindow::isDialogClosed(bool& ret) {
  ret = !(dialogs.isActive() || document.isActive());
  }

template<Tempest::KeyEvent::KeyType k>
void MainWindow::onMarvinKey() {
  switch(k) {
    case Event::K_F2:
      if(Gothic::inst().isMarvinEnabled()) {
        console.resize(w(),h());
        console.setFocus(true);
        console.exec();
        }
      break;
    case Event::K_F3:
      setFullscreen(!SystemApi::isFullscreen(hwnd()));
      break;
    case Event::K_F4:
      if(Gothic::inst().isMarvinEnabled()) {
        auto camera = Gothic::inst().camera();
        auto pl = Gothic::inst().player();
        if(camera!=nullptr && pl!=nullptr) {
          camera->setMarvinMode(Camera::M_Normal);
          camera->reset(pl);
          }
        }
      break;
    case Event::K_F5: {
      const bool useQuickSaveKeys = Gothic::settingsGetI("GAME", "useQuickSaveKeys")!=0;
#ifdef NDEBUG
      const bool debug = false;
#else
      const bool debug = true;
#endif
      if(!debug && Gothic::inst().isMarvinEnabled() && !dialogs.isActive()) {
        if(auto camera = Gothic::inst().camera()) {
          camera->setMarvinMode(Camera::M_Freeze);
          }
        }
      else if(Gothic::inst().isInGameAndAlive() && !Gothic::inst().isPause() && useQuickSaveKeys) {
        Gothic::inst().quickSave();
        }
      break;
      }

    case Event::K_F6:
      if(Gothic::inst().isMarvinEnabled() && !dialogs.isActive()) {
        auto camera = Gothic::inst().camera();
        auto pl     = Gothic::inst().player();
        auto inter  = pl!=nullptr ? pl->interactive() : nullptr;
        if(camera!=nullptr && inter==nullptr)
          camera->setMarvinMode(Camera::M_Free);
        }
      break;
    case Event::K_F7:
      if(Gothic::inst().isMarvinEnabled() && !dialogs.isActive()) {
        if(auto camera = Gothic::inst().camera()) {
          camera->setMarvinMode(Camera::M_Pinned);
          }
        }
      break;
    case Event::K_F8:
      //player.marvinF8();
      break;

    case Event::K_F9: {
      const bool useQuickSaveKeys = Gothic::settingsGetI("GAME", "useQuickSaveKeys")!=0;
      if(Gothic::inst().isMarvinEnabled()) {
        if(runtimeMode==R_Normal)
          runtimeMode = R_Suspended; else
          runtimeMode = R_Normal;
        }
      else if(!Gothic::inst().isPause() && useQuickSaveKeys) {
        Gothic::inst().quickLoad();
        }
      break;
      }
    case Event::K_F10:
      if(runtimeMode==R_Suspended)
        runtimeMode = R_Step; else
        modMenu.toggle();
      break;
    case Event::K_P:
      if(Gothic::inst().isMarvinEnabled()) {
        if(auto p = Gothic::inst().player()) {
          auto pos = p->position();
          string_frm buf("Position: ", pos.x,'/',pos.y,'/',pos.z);
          Gothic::inst().onPrint(buf);
          }
        }
      break;
    }
  }

uint64_t MainWindow::tick() {
  if(!brokenArchivesShown) {
    // the archives of the game that cannot be read: without them the game starts with a black world or not at all, the player
    // is told what to do instead of a game that "does not work"
    brokenArchivesShown = true;
    auto broken = Resources::brokenArchives();
    if(!broken.empty()) {
      std::string text = std::to_string(broken.size()) + " archives of the game cannot be read, the files are damaged or not whole "
                         "(an interrupted download or copy). Remove the game and download or copy it again.\n";
      for(size_t i=0; i<broken.size() && i<12; ++i)
        text += "\n" + broken[i];
      if(broken.size()>12)
        text += "\n...";
      errorScreen.report("Damaged files of the game",text);
      }
    }
  if(CommandLine::inst().doShowErrors())
    errorScreen.poll();
  if(errorScreen.isActive())
    clearInput();
  Scripting::game::tick();
  if(auto* w = Gothic::inst().world()) {
    // a script (CoM, fistfight) closes the inventory of the player
    if(w->script().dmaTakeInventoryClose() && inventory.isActive())
      inventory.close();
    }
  modMenu.refresh();
#ifdef OPENGOTHIC_TOUCH_UI
  {
    // a field of text of the menu of the mods gets the keyboard of the screen when it gets the focus
    static bool typing = false;
    const bool  wants  = modMenu.wantsText() || dialogs.wantsText() || rootMenu.wantsText();
    androidControls.modMenu(modMenu.isActive());
    if(dialogs.takeKeyboardRequest()) {
      typing = true;
      androidControls.keyboard(true);
      }
    if(wants!=typing) {
      typing = wants;
      androidControls.keyboard(wants);
      }
  }
  updateMobileControls();
#endif
  auto time = Application::tickCount();
  auto dt   = time-lastTick;
  // NOTE: limit to ~200 FPS in game logic to avoid math issues
  if(dt<5)
    return 0;
  lastTick  = time;

  auto st = Gothic::inst().checkLoading();
  if(st==Gothic::LoadState::Finalize || st==Gothic::LoadState::FailedLoad || st==Gothic::LoadState::FailedSave) {
    const std::string failure = Gothic::inst().loadError();
    Gothic::inst().finishLoading();
    if(st==Gothic::LoadState::Finalize && OriginalSave::takeSaveName(importedSaveName))
      importedSaveDelay = 30; // a few frames, the save takes a picture of the screen
    if(st==Gothic::LoadState::FailedLoad) {
      // the game was dropped by the start of loading: nothing to continue, back to the menu with the reason on the screen
      rootMenu.setMainMenu();
      errorScreen.report("Unable to load the game",
                         failure.empty() ? std::string("unknown error") : failure);
      }
    if(st==Gothic::LoadState::FailedSave) {
      Gothic::inst().onPrint("unable to write savegame file");
      if(!failure.empty())
        errorScreen.report("Unable to write the save-game",failure);
      }
    return 0;
    }
  else if(st!=Gothic::LoadState::Idle) {
    if(st==Gothic::LoadState::Loading)
      GameMusic::inst().setMusic(GameMusic::SysLoading); else
      rootMenu.processMusicTheme();
    return 0;
    }

  video.tick();
  if(video.isActive())
    return 0;

  if(importedSaveDelay>0 && --importedSaveDelay==0 && Gothic::inst().isInGame()) {
    // an imported original save gets a slot of its own right away: it is on the list of the saves like any other
    Gothic::inst().save(SaveStore::newFile(),importedSaveName);
    importedSaveName.clear();
    }

  if(Gothic::inst().isPause()) {
    return 0;
    }

  if(dt>50)
    dt=50;

  if(runtimeMode==R_Step) {
    runtimeMode = R_Suspended;
    dt = 1000/60; //60 fps
    }
  else if(runtimeMode==R_Suspended) {
    auto camera = Gothic::inst().camera();
    if(camera!=nullptr && camera->isFree()) {
      tickMouse(dt);
      }
    update();
    return 0;
    }

  realTickDt = dt;
  dialogs.tick(dt);
  inventory.tick(dt);
  document.tick(dt);

  // fast forward: more game steps in a frame, none of them longer than 50 ms
  uint64_t total = dt;
#ifdef OPENGOTHIC_TOUCH_UI
  total = fastForwardDt(dt);
#endif
  if(dialogs.isActive())
    ;//clearInput();
  const uint64_t steps = std::max<uint64_t>(1,(total+49)/50);
  for(uint64_t i=0; i<steps; ++i) {
    const uint64_t step = total/steps + (i<total%steps ? 1 : 0);
    Gothic::inst().tick(step);
    player.tickFocus();
    if(document.isActive())
      clearInput();
    if(i==0)
      tickMouse(dt);
#ifdef OPENGOTHIC_TOUCH_UI
    player.setPadMove(androidControls.moveYaw(),androidControls.moveSide());
#endif
    player.tickMove(step);
    }
  update();
  return total;
  }

void MainWindow::updateAnimation(uint64_t dt) {
  Gothic::inst().updateAnimation(dt);
  }

/// The inventory, the menu, the log: a scene of a mod without a dialog does not let the player open them (for at most two minutes,
/// so that a scene that has hung does not hold him for ever)
bool MainWindow::sceneLocksUi() const {
  if(auto* world = Gothic::inst().world(); world!=nullptr && world->script().dmaCutsceneMenuBlocked())
    return true;
  return sceneLockTime>0 && sceneLockTime<120000;
  }

void MainWindow::requestDialogCamera() {
  dialogCameraReset = true;
  }

void MainWindow::tickCamera(uint64_t dt) {
  {
  auto* w = Gothic::inst().world();
  if(w!=nullptr && w->script().hasDma() && w->isCutsceneLock() && !dialogs.isActive())
    sceneLockTime += dt; else
    sceneLockTime = 0;
  }
  auto pcamera = Gothic::inst().camera();
  auto pl      = Gothic::inst().player();
  if(pcamera==nullptr)
    return;

  auto&      camera       = *pcamera;
  if(dialogCameraReset && !camera.isCutscene()) {
    dialogCameraReset = false;
    auto* world = Gothic::inst().world();
    if(dialogs.isActive() && !camera.isFree() && world!=nullptr && !world->script().dmaDialogCameraOff()) {
      camera.setMode(Camera::Dialog);
      dialogs.dialogCamera(camera);
      }
    }
  const auto ws           = pl!=nullptr ? pl->weaponState() : WeaponState::NoWeapon;
  const bool meleeFocus   = (ws==WeaponState::Fist ||
                             ws==WeaponState::W1H  ||
                             ws==WeaponState::W2H);
  auto       pos          = pl!=nullptr ? pl->cameraBone(camera.isFirstPerson()) : Vec3();

  if(!camera.isCutscene() && !camera.isFree()) {
    const bool fs = SystemApi::isFullscreen(hwnd());
    if(!fs && mouseP[Event::ButtonLeft]) {
      camera.setSpin(camera.spin());
      camera.setTarget(pos);
      }
    else if(dialogs.isActive() && !dialogs.isMobsiDialog()) {
      dialogs.dialogCamera(camera);
      }
    else if(inventory.isActive()) {
      camera.setTarget(pos);
      }
    else if(player.focus().npc!=nullptr && meleeFocus && pl!=nullptr) {
      auto spin = camera.spin();
      spin.y = pl->rotation();
      camera.setSpin(spin);
      camera.setTarget(pos);
      }
    else if(pl!=nullptr && !camera.isFree()) {
      auto spin = camera.spin();
      if(pl->interactive()==nullptr && !pl->isDown())
        spin.y = pl->rotation();
      if(pl->isDive() && !camera.isMarvin())
        spin.x = -pl->rotationY();
      camera.setSpin(spin);
      camera.setTarget(pos);
      }
    }

  if(dt==0)
    return;
  if(camera.isToggleEnabled() && !camera.isCutscene())
    camera.setMode(solveCameraMode());
  camera.tick(dt);
  }

Camera::Mode MainWindow::solveCameraMode() const {
  const auto camera = Gothic::inst().camera();
  if(camera!=nullptr && camera->isFree())
    return Camera::Normal;

  if(dialogs.isActive()) {
    // CoM turns the camera of the dialog off in the scenes with cameras of their own
    auto* w = Gothic::inst().world();
    if(w==nullptr || !w->script().dmaDialogCameraOff())
      return Camera::Dialog;
    }

  if(camera!=nullptr && camera->isFirstPerson())
    return Camera::FirstPerson;

  if(inventory.isOpen()==InventoryMenu::State::Equip ||
     inventory.isOpen()==InventoryMenu::State::Ransack)
    return Camera::Inventory;

  if(auto pl=Gothic::inst().player()) {
    if(pl->interactive()!=nullptr)
      return Camera::Mobsi;
    }

  if(auto pl = Gothic::inst().player()) {
    if(pl->isDead())
      return Camera::Death;
    if(pl->isDive())
      return Camera::Dive;
    if(pl->isSwim())
      return Camera::Swim;
    if(pl->isFallingDeep())
      return Camera::Fall;
    bool g2 = Gothic::inst().version().game==2;
    switch(pl->weaponState()){
      case WeaponState::Fist:
      case WeaponState::W1H:
      case WeaponState::W2H:
        return Camera::Melee;
      case WeaponState::Bow:
      case WeaponState::CBow:
        return g2 ? Camera::Ranged : Camera::Normal;
      case WeaponState::Mage:
        return g2 ? Camera::Ranged : Camera::Melee;
      case WeaponState::NoWeapon:
        return Camera::Normal;
      }
    }

  return Camera::Normal;
  }

void MainWindow::startGame(std::string_view slot) {
  // before the old game is dropped: the scripts of the mod choose the picture
  const std::string banner = Gothic::loadingBannerName(Gothic::inst().world()!=nullptr ? &Gothic::inst().world()->script() : nullptr,"LOADING.TGA");
  // gothic.emitGlobalSound(gothic.loadSoundFx("NEWGAME"));

  if(Gothic::inst().checkLoading()==Gothic::LoadState::Idle){
    setGameImpl(nullptr);
    }

  Gothic::inst().startLoad(banner,[slot=std::string(slot)](std::unique_ptr<GameSession>&& game){
    game = nullptr; // clear world-memory now
    OriginalSave original;
    if(OriginalSave::pending(original)) {
      try {
        return std::unique_ptr<GameSession>(new GameSession(original));
        }
      catch(const std::exception& e) {
        // the next New game is a plain one; the reason is on the screen
        OriginalSave::retire(original,false,"");
        throw std::runtime_error(std::string("original save import: ")+e.what());
        }
      }
    std::unique_ptr<GameSession> w(new GameSession(slot));
    return w;
    });

  background = Texture2d();
  update();
  }

void MainWindow::loadGame(std::string_view slot) {
  // before the old game is dropped: the scripts of the mod choose the picture
  const std::string banner = Gothic::loadingBannerName(Gothic::inst().world()!=nullptr ? &Gothic::inst().world()->script() : nullptr,"LOADING.TGA");
  if(auto* w = Gothic::inst().world(); w!=nullptr && w->script().dmaLoadDisabled()) {
    Log::i("The scripts of the mod do not allow loading now (ENABLELOADGAME)");
    return;
    }
  if(Gothic::inst().checkLoading()==Gothic::LoadState::Idle) {
    setGameImpl(nullptr);
    }

  Gothic::inst().setBenchmarkMode(Benchmark::None);
  Gothic::inst().startLoad(banner,[slot=std::string(slot)](std::unique_ptr<GameSession>&& game){
    game = nullptr; // clear world-memory now
    try {
      Tempest::RFile file(slot);
      Serialize      s(file);
      std::unique_ptr<GameSession> w(new GameSession(s));
      return w;
      }
    catch(const std::bad_alloc&) {
      throw;
      }
    catch(const std::exception& e) {
      // the name of the file is the first thing to know about a damaged save-game
      throw std::runtime_error("save-game '"+slot+"': "+e.what());
      }
    });

  background = Texture2d();
  update();
  }

void MainWindow::saveGame(std::string_view slot, std::string_view name) {
  if(dialogs.isActive()) {
    Log::i("The game is not saved to ",slot,": a dialog is open");
    return;
    }
  if(auto w = Gothic::inst().world(); w!=nullptr && w->currentCs()!=nullptr) {
    Log::i("The game is not saved to ",slot,": a cutscene runs");
    return;
    }
  if(auto w = Gothic::inst().world(); w!=nullptr && w->script().dmaSaveDisabled()) {
    // CoM does not let the player save in its scenes
    Log::i("The scripts of the mod do not allow saving now (ENABLESAVEGAME)");
    return;
    }

  auto tex  = renderer.screenshoot(cmdId, Size(int(swapchain.w()),int(swapchain.h())));
  auto lres = Attachment();

  static int32_t kThumbW = 800;
  const  int32_t kThumbH = tex.w()>0 ? int32_t((tex.h() * kThumbW) / tex.w()) : 0;
  if(kThumbW>0 && kThumbH>0 && kThumbW<tex.w() && kThumbH<tex.h()) {
    lres = device.attachment(Tempest::TextureFormat::RGBA8, uint32_t(kThumbW), uint32_t(kThumbH));
    }

  if(!lres.isEmpty()) {
    // reduce size of the save entry preview screenshot for faster save & load
    CommandBuffer cmd;
    {
    auto enc = cmd.startEncoding(device);
    enc.setDebugMarker("Downscale screenhoot");
    enc.setFramebuffer({{lres, Vec4(), Tempest::Preserve}});
    enc.setPushData(IVec2(lres.w(), lres.h()));
    enc.setBinding(0, tex, Sampler::nearest());
    enc.setPipeline(Shaders::inst().downscale);
    enc.draw(nullptr, 0, 3);
    }
    auto sync = device.submit(cmd);
    sync.wait();
    }

  auto& thumb = lres.isEmpty() ? tex : lres;
  auto  pm    = device.readPixels(textureCast<const Texture2d&>(thumb));

  Gothic::inst().startSave(std::move(textureCast<Texture2d&>(tex)),[slot=std::string(slot),name=std::string(name),pm](std::unique_ptr<GameSession>&& game){
    if(!game)
      return std::move(game);

    {
    Tempest::WFile  f(slot);
    Serialize      s(f);
    game->save(s,name,pm);
    }

    // no print yet, because threading
    // gothic.print("Game saved");
    return std::move(game);
    });

  update();
  }

void MainWindow::onVideo(std::string_view fname) {
  if(Gothic::inst().isBenchmarkMode())
    return;
  video.pushVideo(fname);
  }

void MainWindow::onStartLoading() {
  dialogCameraReset = false;
  player   .clearInput();
  player   .clearFocus();
#ifdef OPENGOTHIC_TOUCH_UI
  fastForward = false;
#endif
  inventory.onWorldChanged();
  dialogs  .onWorldChanged();
  }

void MainWindow::onWorldLoaded() {
  dMouse = Point();

  if(Gothic::inst().isBenchmarkMode()) {
    if(auto world = Gothic::inst().world()) {
      const TriggerEvent evt("TIMEDEMO","",world->tickCount(),TriggerEvent::T_Trigger);
      world->execTriggerEvent(evt);
      }
    benchmark.clear();
    }

  player   .clearInput();
  inventory.onWorldChanged();
  dialogs  .onWorldChanged();

  device.waitIdle();
  for(auto& c:commands)
    c = device.commandBuffer();

  if(auto c = Gothic::inst().camera())
    c->setViewport(uint32_t(w()),uint32_t(h()));

  renderer.onWorldChanged();

  if(auto pl = Gothic::inst().player())
    rootMenu.setPlayer(*pl);

  if(auto pl = Gothic::inst().player())
    pl->multSpeed(1.f);
  lastTick = Application::tickCount();
  player.clearFocus();
  }

void MainWindow::onSessionEnding() {
  // called before the session goes away (GameSession::tick): no pointers to its characters and items stay in the menus
  player   .clearInput();
  player   .clearFocus();
  inventory.onWorldChanged();
  dialogs  .onWorldChanged();
  }

void MainWindow::onSessionExit() {
  rootMenu.setMainMenu();
  }

void MainWindow::onBenchmarkFinished() {
  if(benchmark.numFrames==0)
    return;

  double fps  = benchmark.fpsSum/double(benchmark.numFrames);
  double low1 = 0;
  size_t num1 = 0;
  for(size_t i=0; i<benchmark.low1procent.size(); ++i) {
    auto v = benchmark.low1procent[i];
    if(v<=0)
      continue;
    low1 += 1000.0/double(v);
    num1 += 1;
    }
  low1 = num1>0 ? low1/double(num1) : 0.0;
  benchmark.clear();

  string_frm str("Benchmark: low 1% = ", low1, " fps = ", fps);
  Log::i(str.c_str());
  console.printLine(str);

  if(Gothic::inst().isBenchmarkModeCi()) {
    Log::i("Exiting benchmark");
    Tempest::SystemApi::exit();
    return;
    }

  console.setFocus(true);
  console.exec();
  }

void MainWindow::setGameImpl(std::unique_ptr<GameSession> &&w) {
  // clear pointers to outdated game-state
  inventory.onWorldChanged();
  dialogs  .onWorldChanged();
  Gothic::inst().setGame(std::move(w));
  }

void MainWindow::clearInput() {
  player.clearInput();
  std::memset(mouseP,0,sizeof(mouseP));
  if(auto* world = Gothic::inst().world()) {
    for(size_t code=1; code<dmaKeysDown.size(); ++code)
      if(dmaKeysDown[code])
        world->script().dmaKeyState(int(code),false);
    }
  dmaKeysDown.reset();
  }

void MainWindow::setFullscreen(bool fs) {
  SystemApi::setAsFullscreen(hwnd(),fs);
  setCursorShape(fs ? HiddenCursor : CursorShape::Arrow);
  }

void MainWindow::render(){
  // what the frame was doing, for the report of the lack of memory
  const char* phase = "start";
  static int oomFrames = 0;
  try {
#ifdef __ANDROID__
    if(!androidWindowCheck())
      return;
#else
    if(swapchain.imageCount()==0) {
      // the window was minimised in the middle of a frame: the swapchain was made anew for the size 0x0 and has no images. The window comes
      // back with the same size, so no resize event comes either: it is made here
      for(auto& i:fence)
        i.wait();
      device.waitIdle();
      swapchain.reset();
      if(swapchain.imageCount()==0)
        return;
      if(auto camera = Gothic::inst().camera())
        camera->setViewport(swapchain.w(),swapchain.h());
      }
#endif
    static uint64_t time=Application::tickCount();

    static bool once=true;
    if(once) {
      // CoM supplies its own menu recording. The vanilla startup WAV is a
      // long musical cue on the SFX device, independent of the music player.
      if(!Gothic::musicDef().hasRecordedMusic())
        Gothic::inst().emitGlobalSoundWav("GAMESTART.WAV");
      once=false;
      }

    if(T_UNLIKELY(Gothic::inst().isBenchmarkModeCi())) {
      const auto st = Gothic::inst().checkLoading();
      if(st==Gothic::LoadState::Loading) {
        // skip loading frames in benchmark-ci mode, for sake of easier tooling
        return;
        }
      }

    /*
      Note: game update goes first
      once player position is updated, animation bones(cameraBone in particular) can be updated
      lastly - camera position
      */
    phase = "tick";
    uint64_t dt = 0;
    try {
      dt = tick();
      updateAnimation(dt);
      tickCamera(dt==0 ? 0 : realTickDt);
      }
    catch(const Tempest::SwapchainSuboptimal&) {
      throw;
      }
    catch(const std::bad_alloc&) {
      // bad_alloc is a std::exception too, but it is not an error of the scripts: the frame is dropped below, with the report of the memory
      throw;
      }
    catch(const std::exception& e) {
      // an exception of the scripts or of the game: it is shown with the details, the game goes on (the same error is shown once)
      Log::e("exception in the game: ",e.what());
      errorScreen.report("Exception of the game",e.what());
      }

    if(Gothic::inst().checkLoading()==Gothic::LoadState::Loading && !video.isActive()) {
      // the present of a frame waits for the vertical sync with the queue of the GPU locked, and every mesh and texture that is
      // loaded needs the same queue: with a frame drawn all the time the loader got one upload per frame. The progress bar is
      // drawn ten times a second, the queue is free for the loader between the frames
      static uint64_t lastLoadFrame = 0;
      const  uint64_t now           = Application::tickCount();
      if(now-lastLoadFrame<100) {
        Application::sleep(5);
        return;
        }
      lastLoadFrame = now;
      }

    phase = "fence";
    auto& sync = fence[cmdId];
    if(!sync.wait(0)) {
      // GPU rendering is not done, pass to next frame
      std::this_thread::yield();
      return;
      }
    Resources::resetRecycled(cmdId);
    Resources::updateTextureQuality(Gothic::settingsGetF("INTERNAL","texDetailIndex"));

    phase = "ui-paint";
    if(video.isActive()) {
      video.paint(device,cmdId);
      uiLayer.clear();
      PaintEvent p(uiLayer,atlas,this->w(),this->h());
      video.paintEvent(p);
      }
    else if(needToUpdate() || Gothic::inst().checkLoading()!=Gothic::LoadState::Idle) {
      dispatchPaintEvent(uiLayer,atlas);

      numOverlay.clear();
      PaintEvent p(numOverlay,atlas,this->w(),this->h());
      inventory.paintNumOverlay(p);
      }
    phase = "ui-mesh";
    uiMesh [cmdId].update(device,uiLayer);
    numMesh[cmdId].update(device,numOverlay);

#ifdef OPENGOTHIC_TOUCH_UI
    updateMobileOverlay();
#endif
    // Models of the inventory are drawn over everything else, hide them below a document
    inventory.setCovered(document.isActive() || chapter.isActive() || video.isActive());

    phase = "render";
    CommandBuffer& cmd = commands[cmdId];
    {
    auto enc = cmd.startEncoding(device);
    renderer.draw(swapchain[swapchain.currentImage()],enc,cmdId,uiMesh[cmdId],numMesh[cmdId],inventory,video);
    if(!dmaModels[cmdId].isEmpty() && !video.isActive() && !document.isActive() &&
       !chapter.isActive() && !rootMenu.isActive() && Gothic::inst().checkLoading()==Gothic::LoadState::Idle)
      renderer.drawUiItems(swapchain[swapchain.currentImage()],enc,dmaModels[cmdId]);
#ifdef OPENGOTHIC_TOUCH_UI
    // The last pass: controls stay above menus, video and 3D inventory
    enc.setViewport(0,0,w(),h());
    touchMesh[cmdId].draw(enc);
    if(mobileContext()==Mobile::Mode::Game && !androidControls.settingsVisible())
      renderer.drawTouchItems(swapchain[swapchain.currentImage()],enc,mobileItems[cmdId]);
#endif
    }
    phase = "submit";
    sync = device.submit(cmd);
    device.present(swapchain);
    cmdId = (cmdId+1u)%Resources::MaxFramesInFlight;

    auto t = Application::tickCount();
    auto frameTime = maxFpsInv;
    if(!Gothic::inst().isInGame() && !video.isActive())
      frameTime = std::max<uint64_t>(frameTime,16);
    else if(renderPerfSkip("fpscap"))
      frameTime = 0;   // development: the frame time below the limit is measured (perf-skip.txt, Renderer)
    if(t-time<frameTime) {
      uint32_t delay = uint32_t(frameTime-(t-time));
      Application::sleep(delay);
      t += delay;
      }
    fps.push(t-time);
    if(Gothic::inst().isBenchmarkMode() && Gothic::inst().world()!=nullptr && Gothic::inst().world()->currentCs()!=nullptr)
      benchmark.push(t-time);
    time = t;

#if defined(__ANDROID__)
    // the memory of the process, every 5 seconds, in the log that the player sends: the crash with std::bad_alloc is a matter of the time and
    // of the memory, and the last line shows how it grew (Debug lines are written to the file at once)
    {
    static uint64_t nextMemLog = 0;
    if(t>=nextMemLog) {
      nextMemLog = t+5000;
      Log::d("[mem] ",t/1000," s: ",CrashLog::memoryInfo());
      // what takes the address space, when it is big: the Mali crashes at about 420 GB of it, with 3 GB of the real memory in use
      const std::string maps = CrashLog::mappingsSummary(6,32.0);
      if(!maps.empty())
        Log::d("[maps] ",maps);
      }
    }
#endif
    oomFrames = 0;
    }
  catch(const std::bad_alloc&) {
    // a failed allocation of this frame: the frame is dropped, and the game goes on if it was a one-off. When it is not (30 frames in a row),
    // the process ends as before, with the report of the crash.
    // Nothing in the handler may throw (the memory is short): an exception from here would end the process at once.
    try {
      Log::e("out of memory (std::bad_alloc) in the frame, phase: ",phase,", the frames lost in a row: ",oomFrames+1,", ",CrashLog::memoryInfo());
      const std::string maps = CrashLog::mappingsSummary(10);
      if(!maps.empty())
        Log::e(maps);
      }
    catch(...) {
      }
    if(++oomFrames>=30)
      throw;
    }
  catch(const Tempest::SwapchainSuboptimal&) {
    Log::e("swapchain is outdated - reset renderer");
    device.waitIdle();
    swapchain.reset();
    }
  }

double MainWindow::Fps::get() const {
  uint64_t sum=0,num=0;
  for(auto& i:dt)
    if(i>0) {
      sum+=i;
      num++;
      }
  if(num==0 || sum==0)
    return 60;
  uint64_t fps = (1000*100*num)/sum;
  return double(fps)/100.0;
  }

void MainWindow::Fps::push(uint64_t t) {
  for(size_t i=9;i>0;--i)
    dt[i]=dt[i-1];
  dt[0]=t;
  }

void MainWindow::BenchmarkData::push(uint64_t t) {
  fpsSum += t>0 ? (1000.0/double((t))) : 60.0;
  numFrames++;
  auto at = std::lower_bound(low1procent.begin(), low1procent.end(), t, std::greater<uint64_t>());
  low1procent.insert(at, t);
  low1procent.resize(std::min(low1procent.size(), (numFrames+99)/100));
  }

void MainWindow::BenchmarkData::clear() {
  low1procent.reserve(128);
  low1procent.clear();
  numFrames = 0;
  fpsSum = 0;
  }

#ifdef OPENGOTHIC_TOUCH_UI
static_assert(Mobile::CategoryCount==InventoryMenu::CatCount, "touch categories do not match the inventory");

namespace {
// Hotbar slots: melee weapon, ranged weapon and the magic slots
const Item* hotbarItem(Npc& pl, int index) {
  if(index==0)
    return pl.currentMeleeWeapon();
  if(index==1)
    return pl.currentRangedWeapon();
  if(auto item = pl.quickConsumable(uint8_t(index+1)))
    return item;
  return pl.inventory().currentSpell(uint8_t(index-2));
  }

void cycleSpell(Npc& pl) {
  constexpr int count = 8; // magic slots 3..10
  const int slot  = int(pl.inventory().currentSpellSlot());
  const int start = (3<=slot && slot<=10) ? slot-3 : -1;
  for(int n=1; n<=count; ++n) {
    const int next = (start+n)%count;
    if(!pl.quickConsumable(uint8_t(next+3)) && pl.inventory().currentSpell(uint8_t(next))) {
      pl.drawMage(uint8_t(next+3));
      break;
      }
    }
  }
}

Mobile::Mode MainWindow::mobileContext() const {
  if(errorScreen.isActive())
    return Mobile::Mode::Menu;
  if(modMenu.isActive())
    return Mobile::Mode::Menu;
  if(Gothic::inst().checkLoading()!=Gothic::LoadState::Idle)
    return Mobile::Mode::Loading;
  if(video.isActive() || chapter.isActive() || document.isActive())
    return Mobile::Mode::Video;
  if(rootMenu.isActive())
    return rootMenu.isTouchMenu() ? Mobile::Mode::Menu : Mobile::Mode::Dialog;
  if(inventory.isOpen()==InventoryMenu::State::LockPicking)
    return Mobile::Mode::Lockpick;
  if(inventory.isActive())
    return Mobile::Mode::Inventory;
  if(dialogs.isActive())
    return Mobile::Mode::Dialog;
  return Gothic::inst().isInGame() ? Mobile::Mode::Game : Mobile::Mode::Loading;
  }

void MainWindow::setupMobileControls() {
  androidControls.update(*this,mobileContext());

  androidControls.look = [this](float dx, float dy) {
    auto camera = Gothic::inst().camera();
    if(!hasFocus() || mobileContext()!=Mobile::Mode::Game || camera==nullptr ||
       camera->isCutscene() || Gothic::inst().isPause())
      return;
    if(Gothic::inst().settingsGetI("GAME","camLookaroundInverse"))
      dy = -dy;
    camera->onRotateMouse(PointF(dy,-dx));
    player.onRotateMouse(-dx,-dy);
    };
  androidControls.zoom = [](int delta) {
    auto camera = Gothic::inst().camera();
    if(camera!=nullptr && !camera->isCutscene() && !Gothic::inst().isPause())
      camera->changeZoom(delta);
    };
  androidControls.menuTouch = [this](float x, float y, int phase) {
    if(modMenu.isActive())
      modMenu.mobileTouch(x,y,phase); else
    if(rootMenu.isActive())
      rootMenu.mobileTouch(x,y,phase); else
    if(inventory.isActive())
      inventory.mobileTouch(x,y,phase); else
    if(dialogs.isActive())
      dialogs.mobileTouch(x,y,phase);
    };
  androidControls.menuTap = [this](float x, float y) {
    if(errorScreen.isActive())
      errorScreen.dismiss(); else
    if(modMenu.isActive())
      modMenu.mobileTap(x,y); else
    if(rootMenu.isActive())
      rootMenu.mobileTap(x,y); else
    if(inventory.isActive())
      inventory.mobileTap(x,y); else
    if(dialogs.isActive())
      dialogs.mobileTap(x,y);
    };
  androidControls.menuScroll = [this](float dy) {
    if(errorScreen.isActive())
      errorScreen.scroll(dy>0 ? 2 : -2); else
    if(rootMenu.isActive())
      rootMenu.mobileScroll(dy); else
    if(inventory.isActive())
      inventory.mobileScroll(dy);
    };
  androidControls.action = [this](int id) {
    onMobileAction(id);
    };

  androidControls.loadIcons(atlas);
  inventory.setTouchSprites(androidControls.icon(AndroidInput::IconInvSlot),
                            androidControls.icon(AndroidInput::IconInvSlotSelected));
  androidControls.bind();
  }

uint64_t MainWindow::fastForwardDt(uint64_t dt) {
  // the fast forward exists only while a mod asks for it (touch.fastForward), else the game is vanilla
  if(!Scripting::ModHost::inst().fastForwardWanted())
    fastForward = false;
  if(!fastForward)
    return dt;
  auto* world  = Gothic::inst().world();
  auto* camera = Gothic::inst().camera();
  if(world==nullptr || camera==nullptr || mobileContext()!=Mobile::Mode::Game)
    return dt;
  if(auto* pl = Gothic::inst().player(); pl!=nullptr && pl->isDead()) {
    fastForward = false;
    return dt;
    }
  if(dialogs.isActive() || inventory.isActive() || document.isActive() ||
     camera->isCutscene() || world->isCutsceneLock() || Gothic::inst().isInDialog())
    return dt;
  const int speed = std::clamp(AndroidInput::preferences().speed,100,300);
  return dt*uint64_t(speed)/100;
  }

void MainWindow::onMobileAction(int id) {
  if(id==Mobile::Special::Mods) {
    modMenu.open();
    return;
    }

  const int category = id-Mobile::Special::FirstCategory;
  if(0<=category && category<Mobile::CategoryCount) {
    if(mobileContext()==Mobile::Mode::Inventory)
      inventory.setCategory(category);
    return;
    }

  if(id==Mobile::Special::QuickSave) {
    auto* pl = Gothic::inst().player();
    auto* w  = Gothic::inst().world();
    if(mobileContext()==Mobile::Mode::Game && pl!=nullptr && w!=nullptr && !pl->isDown() &&
       !dialogs.isActive() && w->currentCs()==nullptr && !w->script().dmaSaveDisabled()) {
      const int n = Gothic::inst().quickSave();
      Gothic::inst().onPrint("Quick save "+std::to_string(n));
      }
    return;
    }

  if(id==Mobile::Special::LoadSave) {
    // the player is dead: the newest save, whatever slot it is in
    auto* pl = Gothic::inst().player();
    if(pl!=nullptr && pl->isDead()) {
      const auto saves = SaveStore::list();
      if(saves.empty()) {
        Gothic::inst().onPrint("No save to load");
        } else {
        Gothic::inst().load(saves.front().file);
        }
      }
    return;
    }

  if(id==Mobile::Special::Speed) {
    if(Scripting::ModHost::inst().fastForwardWanted())
      fastForward = !fastForward;
    return;
    }
  if(mobileContext()!=Mobile::Mode::Game)
    return;
  if(id==Mobile::Special::Target)
    player.cycleTarget();
  if(id==Mobile::Special::Spell) {
    if(auto pl = Gothic::inst().player())
      cycleSpell(*pl);
    }
  }

/// The option of the settings: a weapon in the hand locks the opponent by itself, as the lock button does
void MainWindow::updateAutoLock() {
  auto* pl = Gothic::inst().player();
  const bool drawn = pl!=nullptr && pl->weaponState()!=WeaponState::NoWeapon;
  const bool fresh = drawn && !weaponWasDrawn;
  weaponWasDrawn   = drawn;
  if(!fresh || AndroidInput::preferences().autoLock==0)
    return;
  if(mobileContext()!=Mobile::Mode::Game || pl->isDown() || pl->interactive()!=nullptr)
    return;
  player.autoLock();
  }

/// Damage is felt: the stronger the hit, the longer and stronger the vibration
void MainWindow::updateHaptics() {
  auto pl = Gothic::inst().player();
  if(pl==nullptr) {
    lastHitpoints = -1;
    return;
    }

  const int hp = pl->attribute(ATR_HITPOINTS);
  if(lastHitpoints>0 && hp<lastHitpoints && AndroidInput::preferences().vibration!=0) {
    const int lost = lastHitpoints-hp;
    if(hp<=0)
      Haptics::vibrate(450,255); else
      Haptics::vibrate(std::clamp(30+lost*2,30,160),std::clamp(90+lost*5,90,255));
    }
  lastHitpoints = hp;
  }

void MainWindow::updateMobileControls() {
  updateHaptics();
  updateAutoLock();
  updateMobileAvailability();
  androidControls.inventoryLists(inventory.mobileTwoLists());
  androidControls.dialogAnswers(!rootMenu.isActive() && dialogs.answersShown());
  androidControls.gui(Gothic::interfaceScale(this));
  if(androidControls.update(*this,mobileContext())) {
    clearInput();
    dMouse = Point();
    }
  }

/// Controls of actions that are not possible at the moment are hidden or disabled
void MainWindow::updateMobileAvailability() {
  using Mobile::Key;
  using Mobile::keyMask;

  uint64_t allowed = keyMask(Key::Escape);
  const auto mode  = mobileContext();

  // a dead player: no button of the speed, a button that loads the newest save instead
  const auto* dead = Gothic::inst().player();
  androidControls.playerDead(mode==Mobile::Mode::Game && dead!=nullptr && dead->isDead());

  if(mode==Mobile::Mode::Game) {
    bool target = false, spells = false, movement = false;
    // the slides of the ending of CoM: the stick, the buttons and the hotbar lay over their text
    if(auto* w = Gothic::inst().world(); w!=nullptr && w->script().dmaInFinalBoards()) {
      androidControls.availability(allowed,target,spells,movement);
      return;
      }
    if(auto pl = Gothic::inst().player()) {
      const auto camera = Gothic::inst().camera();
      const bool alive  = !pl->isDead() && !pl->isDown();
      const bool active = !Gothic::inst().isPause() && camera!=nullptr && !camera->isCutscene();
      const bool free   = alive && pl->interactive()==nullptr && active;
      const bool ground = free && !pl->isSwim() && !pl->isDive();

      const auto ws     = pl->weaponState();
      const bool armed  = ws!=WeaponState::NoWeapon;
      const bool ranged = ws==WeaponState::Bow || ws==WeaponState::CBow;
      androidControls.combatLayout(armed);
      const bool melee  = armed && !ranged && ws!=WeaponState::Mage;

      movement = alive && active;
      if(alive)
        allowed |= keyMask(Key::Status) | keyMask(Key::Log) | keyMask(Key::Map);
      if(alive && pl->isTransformed())
        allowed |= keyMask(Key::Enter);   // the only way back to the human form: the touch screen has no keyboard
      if(ground) {
        allowed |= keyMask(Key::Inventory) | keyMask(Key::Weapon) | keyMask(Key::Walk);
        if(pl->canSneak())
          allowed |= keyMask(Key::Sneak);

        const bool canAttack = armed && (!ranged || pl->hasAmmunition()) &&
                               (ws!=WeaponState::Mage || pl->attribute(ATR_MANA)>0);
        if(canAttack || (!armed && bool(player.focus())))
          allowed |= keyMask(Key::Action);
        if(melee)
          allowed |= keyMask(Key::AttackLeft) | keyMask(Key::AttackRight) | keyMask(Key::Block);
        if(armed) {
          allowed |= keyMask(Key::StrafeLeft) | keyMask(Key::StrafeRight);
          // the arrows forward and back with the side steps (the back one is the jump back of the fight)
          allowed |= keyMask(Key::Up) | keyMask(Key::Down);
          }

        target = armed;

        int spellCount = 0;
        for(int i=0; i<10; ++i) {
          if(hotbarItem(*pl,i)==nullptr)
            continue;
          allowed |= keyMask(Key(int(Key::One)+i));
          if(i>=2 && !pl->quickConsumable(uint8_t(i+1)))
            ++spellCount;
          }
        spells = ws==WeaponState::Mage && spellCount>1;
        }
      // in the water there is no fight, no talk and no mob, but an item can be taken (the diving hook of CoM: the packages with the
      // weapons on the sea floor) and a body searched: without the button the touch screen has no way to do it
      if(free && !ground && !armed) {
        const auto focus = player.focus();
        if(focus.item!=nullptr || (focus.npc!=nullptr && focus.npc->isDown()))
          allowed |= keyMask(Key::Action);
        }
      if(free && !pl->isInAir() && !pl->isJump())
        allowed |= keyMask(Key::Jump);
      if(alive && pl->interactive()!=nullptr)
        allowed |= keyMask(Key::Action);
      }
    androidControls.availability(allowed,target,spells,movement);
    return;
    }

  if(mode==Mobile::Mode::Inventory) {
    if(inventory.canAssignHotbar())
      for(int key=int(Key::Three);key<=int(Key::Zero);++key)
        allowed |= keyMask(Key(key));
    if(inventory.hasSelectedItem()) {
      allowed |= keyMask(Key::Enter) | keyMask(Key::Weapon) |
                 keyMask(Key::Up) | keyMask(Key::Down) | keyMask(Key::Left) | keyMask(Key::Right);
      if(inventory.isOpen()!=InventoryMenu::State::Equip)
        allowed |= keyMask(Key::Jump);
      }
    androidControls.availability(allowed,false,false,false);
    }
  }

/// Prepares the touch HUD for rendering: status bars, hotbar models and the controls themselves
void MainWindow::updateMobileOverlay() {
  struct HotbarItem {
    const Item*  item;
    Mobile::Rect rect;
    };
  std::vector<HotbarItem> hotbar;
  std::string             stamp;

  auto& hud = androidControls.hud;
  hud = {};
  hud.inventoryCategory = inventory.category();
  hud.inventoryTransfer = inventory.isOpen()!=InventoryMenu::State::Equip;
  hud.targetLocked = player.hasLock();
  hud.fastForward  = fastForward;
  if(mobileContext()==Mobile::Mode::Inventory)
    hud.useLabel = std::string(inventory.mobileActionLabel());

  const auto mode = mobileContext();
  auto       pl   = Gothic::inst().player();
  if((mode==Mobile::Mode::Game || mode==Mobile::Mode::Inventory) && !androidControls.settingsVisible() && pl!=nullptr) {
    const auto ws = pl->weaponState();
    if(ws==WeaponState::NoWeapon) {
      const auto focus = player.focus();
      hud.actionIcon = focus.npc!=nullptr         ? AndroidInput::IconTalk    :
                       focus.interactive!=nullptr ? AndroidInput::IconContext : AndroidInput::IconInteract;
      } else
    if(ws==WeaponState::Mage)
      hud.actionIcon = AndroidInput::IconCast; else
    if(ws==WeaponState::Bow || ws==WeaponState::CBow)
      hud.actionIcon = AndroidInput::IconShoot; else
      hud.actionIcon = AndroidInput::IconAttack;

    hud.health      = float(pl->attribute(ATR_HITPOINTS))/float(std::max(1,pl->attribute(ATR_HITPOINTSMAX)));
    hud.mana        = float(pl->attribute(ATR_MANA))/float(std::max(1,pl->attribute(ATR_MANAMAX)));
    hud.hp          = pl->attribute(ATR_HITPOINTS);
    hud.hpMax       = pl->attribute(ATR_HITPOINTSMAX);
    hud.mp          = pl->attribute(ATR_MANA);
    hud.mpMax       = pl->attribute(ATR_MANAMAX);
    hud.diving      = pl->isDive();
    hud.manaVisible = ws==WeaponState::Mage || pl->attribute(ATR_MANA)<pl->attribute(ATR_MANAMAX);

    const auto diveTime = float(pl->diveTimeLimit())/1000.f;
    hud.oxygen = diveTime>0 ? 1.f-float(pl->diveTime())/(1000.f*diveTime) : 0.f;

    for(const auto& b:androidControls.buttons()) {
      if(!b.visible || b.key<Mobile::Key::One || b.key>Mobile::Key::Zero)
        continue;
      const int   index = int(b.key)-int(Mobile::Key::One);
      const Item* item  = hotbarItem(*pl,index);
      if(item==nullptr)
        continue;
      if(item==pl->activeWeapon())
        hud.active = index;
      hotbar.push_back({item,b.rect});
      stamp += std::string(item->handle().visual)+":"+std::to_string(index)+":"+
               std::to_string(b.rect.x)+":"+std::to_string(b.rect.y)+":"+
               std::to_string(b.rect.w)+":"+std::to_string(b.rect.h)+";";
      }
    }

  // Models are cached, and rebuilt only when the hotbar changes
  if(stamp!=mobileItemStamp[cmdId]) {
    mobileItems[cmdId].reset();
    for(const auto& slot:hotbar) {
      const auto& r = slot.rect;
      mobileItems[cmdId].drawItem(int(r.x+r.w*0.12f),int(r.y+r.h*0.22f),int(r.w*0.76f),int(r.h*0.66f),*slot.item);
      }
    mobileItemStamp[cmdId] = std::move(stamp);
    }

  touchLayer.clear();
  {
    PaintEvent p(touchLayer,atlas,w(),h());
    androidControls.paint(p);
  }
  touchMesh[cmdId].update(device,touchLayer);
  }
#endif
