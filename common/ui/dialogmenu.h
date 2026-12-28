#pragma once

#include <Tempest/Font>
#include <Tempest/Texture2d>
#include <Tempest/Timer>
#include <Tempest/Widget>
#include <Tempest/SoundEffect>
#include <Tempest/SoundDevice>

#include "game/gamescript.h"
#include "camera.h"

class Npc;
class Interactive;
class InventoryMenu;
class GthFont;

class DialogMenu : public Tempest::Widget {
  public:
    DialogMenu(InventoryMenu& trade);
    ~DialogMenu();

    void tick(uint64_t dt);
    void clear();
    void stopSounds();

    void onWorldChanged();

    bool isMobsiDialog() const;
    void dialogCamera(Camera& camera);

    void openPipe(Npc &player, Npc& npc, AiOuputPipe*& out);
    /// a character that speaks in the dialog besides the two of it (a trialog of the mods)
    void addGuest(Npc& guest);
    bool isNpcInDialog(const Npc* npc) const;
    /// a line that a character speaks to the hero in a scene, without a dialog: only the window with the subtitle
    void sceneLine(Npc& npc, std::string_view msg);

    bool isActive() const;
    bool hasContent() const;
#ifdef OPENGOTHIC_TOUCH_UI
    /// Answers are chosen with a tap, a tap during the phrase skips it
    void mobileTap(float x, float y);
    /// the cards with the answers are on the screen
    bool answersShown() const { return isActive() && !prompt.active && isChoiceMenuActive(); }
    void mobileTouch(float x, float y, int phase);
#endif

    void print      (std::string_view msg);
    void printScreen(std::string_view msg, int x, int y, int time, const GthFont &font);
    void drawMsg    (Tempest::Painter& p, int offsetY);

    void keyDownEvent   (Tempest::KeyEvent&   event) override;
    void keyUpEvent     (Tempest::KeyEvent&   event) override;
    void keyRepeatEvent (Tempest::KeyEvent&   event) override;

    /// A choice of the dialog asks for a text (CoM): the keys are characters, the screen keyboard is needed
    bool wantsText() const { return prompt.active; }
#ifdef OPENGOTHIC_TOUCH_UI
    /// The player tapped the box of the text after he hid the keyboard
    bool takeKeyboardRequest();
#endif

  protected:
    void paintEvent (Tempest::PaintEvent& e) override;
    void paintChoice(Tempest::PaintEvent& e);

    void mouseDownEvent (Tempest::MouseEvent& event) override;
    void mouseWheelEvent(Tempest::MouseEvent& event) override;

    void onSelect();
#ifdef OPENGOTHIC_TOUCH_UI
    struct TouchGeometry {
      std::vector<Tempest::Rect> cards;     // relative to the list
      Tempest::Rect              view;      // visible part of the list
      int                        content   = 0;
      int                        maxScroll = 0;
      int                        padd      = 0;
      float                      scale     = 1;
      };
    TouchGeometry touchGeometry() const;
    void paintTouchChoice(Tempest::PaintEvent& e);
    /// scrolls the list of the answers, so the selected answer (a key, a gamepad) is in the view
    void scrollToSelection();

    float touchScroll      = 0;
    float touchStartY      = 0;
    float touchStartScroll = 0;
    bool  touchDrag        = false;
#endif
    void setupSettings();
    bool isChoiceMenuActive() const;

  private:
    const Tempest::Texture2d* tex    =nullptr;
    const Tempest::Texture2d* ambient=nullptr;

    struct Pipe : AiOuputPipe {
      Pipe(DialogMenu& owner):owner(owner){}

      bool output   (Npc& npc, std::string_view text) override;
      bool outputSvm(Npc& npc, std::string_view text) override;
      bool outputOv (Npc& npc, std::string_view text) override;
      bool printScr (Npc& npc, int time, std::string_view msg, int x, int y, std::string_view font) override;

      bool close() override;
      bool isFinished() override;

      DialogMenu& owner;
      };

    enum {
      MAX_PRINT = 3,
      ANIM_TIME = 200,
      QUEUE_WAIT_MAX = 10000,
      };

    enum class State : uint8_t {
      Idle    =0,
      PreStart=1,
      Active  =2,
      AwaitScriptCalls
      };

    struct Entry {
      std::string txt;
      uint64_t    msgTime = 0;
      uint64_t    time    = 0;
      };

    struct Forward {
      std::string txt;
      Npc*        npc=nullptr;
      };

    struct PScreen {
      std::string    txt;
      const GthFont* font=nullptr;
      uint64_t       time=0;
      int            x=-1;
      int            y=-1;
      };

    bool onStart(Npc& pl,Npc& other,bool important=false);
    void onEntry(const GameScript::DlgChoice& e);
    void onDoneText();
    void close();
    bool aiOutput  (Npc& npc, std::string_view msg);
    bool aiPrintScr(Npc& npc, int time, std::string_view msg, int x, int y, std::string_view font);
    bool aiClose();

    bool haveToWaitOutput() const;
    bool haveToWaitQueues() const;
    bool hasPrintMsg() const;
    bool haveToShowSubtitles(bool isPl) const;

    void paintSubtitle(Tempest::Painter& p, const Entry& line, bool isPl);
    void drawTextMultiline(Tempest::Painter& p, int x, int y, int w, int h, std::string_view txt, bool isPl);
    Tempest::Size processTextMultiline(Tempest::Painter* p, int x, int y, int w, int h, std::string_view txt, bool isPl);

    void startTrade();
    void skipPhrase();
    void stopTts();
    void stopGestures(Npc* except);

    void openPrompt(const GameScript::DlgChoice& e);
    void promptKey(Tempest::KeyEvent& e);
    void promptDone(bool ok);
    void paintPrompt(Tempest::Painter& p);

    InventoryMenu&                      trade;
    Pipe                                pipe;

    Tempest::SoundDevice                soundDevice;

    std::vector<GameScript::DlgChoice>  choice;
    GameScript::DlgChoice               selected;
    Npc*                                pl   =nullptr;
    Npc*                                other=nullptr;
    std::vector<Npc*>                   guests;      // the other speakers of a trialog
    Npc*                                speaker=nullptr;   // who speaks now (the camera of the dialog looks at him)
    size_t                              dlgSel=0;
    uint32_t                            depth=0;
    std::vector<uint32_t>               except;

    State                               state=State::Idle;
    Entry                               current;
    Tempest::SoundEffect                currentSnd;
    Entry                               scene;             // the line of a scene without a dialog, and who speaks it
    std::string                         sceneName;
    bool                                sceneIsPl=false;
    bool                                ttsLine = false;   // the line is read by the synthesizer of the phone (a mod, dialog:line)
    uint64_t                            ttsHold = 0;       // how long it has been read (ms)
    bool                                curentIsPl=false;
    std::string                         subtitleName;
    uint32_t                            subtitleColor=0xFFFFFFFF;
    bool                                dlgTrade=false;
    int32_t                             mobsiState=-1;

    std::vector<PScreen>                pscreen;
    PScreen                             printMsg[MAX_PRINT];
    uint64_t                            remPrint=0;

    bool                                dlgAnimation        = true;
    bool                                showSubtitles       = true;
    bool                                showSubtitlesPlayer = true;
    uint64_t                            choiceAnimTime      = 0;
    uint64_t                            queueWaitTime       = 0;   // how long the actions of the characters keep the choices back

    struct Prompt {
      bool                  active = false;
      std::string           text;
      GameScript::DlgChoice choice;
      bool                  keyboardRequest = false;
      };
    Prompt                              prompt;
  };
