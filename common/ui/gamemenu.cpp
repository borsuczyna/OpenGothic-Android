#include "gamemenu.h"
#include "readingfont.h"
#include "utils/androidinput.h"
#include "ui/cursorshape.h"

#include <Tempest/Painter>
#include <Tempest/Log>
#include <Tempest/TextCodec>
#include <Tempest/Dialog>

#include <algorithm>
#include <cctype>

#include "utils/string_frm.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "ui/menuroot.h"
#include "ui/credits.h"
#include "utils/gthfont.h"
#include "utils/fileutil.h"
#include "utils/keycodec.h"
#include "game/definitions/musicdefinitions.h"
#include "game/serialize.h"
#include "game/savegameheader.h"
#include "gothic.h"
#include "resources.h"
#include "build.h"

using namespace Tempest;

static const float scriptDiv=8192.0f;

struct GameMenu::ListContentDialog : Dialog {
  ListContentDialog(Item& textView):textView(textView) {
    setFocusPolicy(ClickFocus);
    setCursorShape(HiddenCursor);
    setFocus(true);
    }

  void mouseDownEvent(MouseEvent& e) override {
    if(e.button==Event::ButtonRight) {
      close();
      }
    }

  void mouseWheelEvent(Tempest::MouseEvent& event) override {
    onMove(-event.delta);
    }

  void keyDownEvent(KeyEvent &e) override { e.accept(); }
  void keyUpEvent  (KeyEvent &e) override {
    if(e.key==Event::K_ESCAPE) {
      close();
      return;
      }
    if(e.key==Event::K_W || e.key==Event::K_Up) {
      onMove(-1);
      }
    if(e.key==Event::K_S || e.key==Event::K_Down) {
      onMove(+1);
      }
    }

  void onMove(int dy) {
    if(dy<0) {
      if(textView.scroll>0)
        textView.scroll--;
      }
    if(dy>0) {
      // will be clamped at draw
      textView.scroll++;
      }
    }

  void paintEvent (PaintEvent&) override {}
  void paintShadow(PaintEvent&) override {}

  Item& textView;
  };

/// A page of the bestiary or a wanted poster: left and right go to the next one
struct GameMenu::CardDialog : ListContentDialog {
  CardDialog(GameMenu& owner, Item& textView, Item& list, const GameScript::LogSection& sec, QuestStat st)
    :ListContentDialog(textView), owner(owner), list(list), sec(sec), st(st) {}

  void keyUpEvent(KeyEvent &e) override {
    const int num = int(sec.cards.size());
    int       dx  = 0;
    if(e.key==Event::K_A || e.key==Event::K_Left)
      dx = -1;
    if(e.key==Event::K_D || e.key==Event::K_Right)
      dx = +1;
    if(dx==0 || num==0) {
      ListContentDialog::keyUpEvent(e);
      return;
      }
    list.value = (list.value+dx+num)%num;
    owner.showCard(sec,size_t(list.value),st);
    update();
    }

  GameMenu&                     owner;
  Item&                         list;
  const GameScript::LogSection& sec;
  QuestStat                     st;
  };

struct GameMenu::ListViewDialog : Dialog {
  ListViewDialog(GameMenu& owner, Item& list):owner(owner),list(list){
    setFocusPolicy(ClickFocus);
    setCursorShape(HiddenCursor);
    setFocus(true);
    status = toStatus(list.handle->user_string[0]);
    }

  void mouseDownEvent(MouseEvent& e) override {
    if(e.button==Event::ButtonLeft) {
      showQuest();
      }
    if(e.button==Event::ButtonRight) {
      close();
      }
    }

  void showQuest() {
    auto  prev = owner.curItem;
    if(auto* sec = owner.logSection(status)) {
      if(list.value<0 || size_t(list.value)>=sec->cards.size())
        return;
      const std::string_view viewer = status==QuestStat::Bestiary ? "MENU_ITEM_BESTIARY_CONTENT_VIEWER" : "MENU_ITEM_BOUNTYLOG_CONTENT_VIEWER";
      for(uint32_t i=0; i<zenkit::IMenu::item_count; ++i) {
        if(owner.hItems[i].name!=viewer)
          continue;
        owner.showCard(*sec,size_t(list.value),status);
        owner.curItem = i;
        CardDialog dlg(owner,owner.hItems[i],list,*sec,status);
        dlg.resize(owner.owner.size());
        dlg.exec();
        owner.curItem = prev;
        for(auto& it:owner.hItems)
          if(isCardItem(it.name))
            it.visible = false;
        break;
        }
      return;
      }
    auto* next = owner.selectedContentItem(&list);
    auto* ql   = selectedQuest();
    if(next==nullptr || ql==nullptr)
      return;

    auto vis = next->visible;
    next->visible = true;

    std::string text;
    for(size_t i=0; i<ql->entry.size(); ++i) {
      text += ql->entry[i];
      if(i+1<ql->entry.size())
        text+="\n---\n";
      }
    next->scroll          = 0;
    next->handle->text[0] = text;

    for(uint32_t i=0; i<zenkit::IMenu::item_count; ++i)
      if(&owner.hItems[i]==next) {
        owner.curItem = i;
        break;
        }

    ListContentDialog dlg(*next);
    dlg.resize(owner.owner.size());
    dlg.exec();
    next->visible = vis;
    owner.curItem = prev;
    }

  void keyDownEvent(KeyEvent &e) override { e.accept(); }

  void keyRepeatEvent(KeyEvent &e) override {
    keyUpEvent(e);
    }

  void keyUpEvent  (KeyEvent &e) override {
    if(e.key==Event::K_Return) {
      showQuest();
      return;
      }
    if(e.key==Event::K_ESCAPE) {
      close();
      return;
      }
    if(e.key==Event::K_W || e.key==Event::K_Up) {
      onMove(-1);
      }
    if(e.key==Event::K_S || e.key==Event::K_Down) {
      onMove(+1);
      }
    }

  void mouseWheelEvent(Tempest::MouseEvent& event) override {
    onMove(-event.delta);
    }

  void onMove(int dy) {
    if(dy<0) {
      if(list.value>0)
        list.value--;
      }
    if(dy>0) {
      const size_t num = numQuests();
      if(list.value+1<int(num))
        list.value++;
      }
    update();
    }

  void paintEvent (PaintEvent&) override {}
  void paintShadow(PaintEvent&) override {}

  size_t numQuests() const {
    if(auto* sec = owner.logSection(status))
      return sec->cards.size();
    return size_t(GameMenu::numQuests(Gothic::inst().questLog(),status));
    }

  const QuestLog::Quest* selectedQuest() const {
    int32_t num = 0;
    if(auto ql=Gothic::inst().questLog()) {
      for(size_t i=0; i<ql->questCount(); ++i) {
        auto& quest = ql->quest(ql->questCount()-i-1);
        if(!isCompatible(quest,status))
          continue;
        if(num==list.value)
          return &quest;
        ++num;
        }
      }
    return nullptr;
    }

  GameMenu& owner;
  Item&     list;
  QuestStat status = QuestStat::Log;
  };

struct GameMenu::KeyEditDialog : Dialog {
  KeyEditDialog(){
    setFocusPolicy(ClickFocus);
    setCursorShape(HiddenCursor);
    setFocus(true);
    }
  void keyDownEvent(KeyEvent &e) override { e.accept(); }
  void keyUpEvent  (KeyEvent &e) override {
    close();
    key = e.key;
    }

  void mouseDownEvent(MouseEvent& e) override { e.accept(); }
  void mouseUpEvent  (MouseEvent& e) override {
    close();
    mkey = e.button;
    }

  void paintEvent (PaintEvent&) override {}
  void paintShadow(PaintEvent&) override {}

  Event::KeyType     key  = Event::K_ESCAPE;
  Event::MouseButton mkey = Event::ButtonNone;
  };

struct GameMenu::SavNameDialog : Dialog {
  SavNameDialog(std::string& text):text(text), text0(text) {
    setFocusPolicy(ClickFocus);
    setCursorShape(HiddenCursor);
    setFocus(true);
    }

  void mouseDownEvent(MouseEvent& e) override { e.accept(); }
  void mouseUpEvent  (MouseEvent&) override {
    close();
    accepted = true;
    }

  void keyDownEvent(KeyEvent &e) override { e.accept(); }
  void keyUpEvent  (KeyEvent &e) override {
    update();

    if(e.key==Event::K_ESCAPE) {
      text = text0;
      close();
      return;
      }
    if(e.key==Event::K_Return) {
      accepted = true;
      close();
      return;
      }
    if(e.key==Event::K_Back && text.size()>0) {
      text.pop_back();
      return;
      }

    char ch[2] = {'\0','\0'};
    if(('a'<=e.code && e.code<='z') || ('A'<=e.code && e.code<='Z')  ||
       ('0'<=e.code && e.code<='9') || e.code==' ' || e.code=='.')
      ch[0] = char(e.code);
    if(ch[0]=='\0')
      return;
    text = text + ch;
    }

  void paintEvent (PaintEvent&) override {}
  void paintShadow(PaintEvent&) override {}

  std::string& text;
  std::string  text0;

  bool         accepted = false;
  };

GameMenu::GameMenu(MenuRoot &owner, KeyCodec& keyCodec, zenkit::DaedalusVm& vm, std::string_view menuSection, KeyCodec::Action kClose)
  :owner(owner), keyCodec(keyCodec), vm(&vm), kClose(kClose) {
  setCursorShape(HiddenCursor);
  timer.timeout.bind(this,&GameMenu::onTick);
  timer.start(100);

  textBuf.reserve(64);
  {
  std::string section(menuSection);
  for(auto& ch:section)
    ch = char(std::toupper(static_cast<unsigned char>(ch)));
  statusMenu = section.find("STATUS")!=std::string::npos && section.find("LOG")==std::string::npos;
  }

  auto* menuSectionSymbol = vm.find_symbol_by_name(menuSection);
  if(menuSectionSymbol!=nullptr) {
    menu = vm.init_instance<zenkit::IMenu>(menuSectionSymbol);
    } else {
    Tempest::Log::e("Cannot initialize menu ", menuSection, ": Symbol not found.");
    menu = std::make_shared<zenkit::IMenu>();
    }

  back = Resources::loadTexture(menu->back_pic);
#ifdef OPENGOTHIC_TOUCH_UI
  int savesKind = -1;
  {
    // character sheet and log keep their original layout
    std::string section(menuSection);
    for(auto& ch:section)
      ch = char(std::toupper(static_cast<unsigned char>(ch)));
    touch.log    = section.find("MENU_LOG")!=std::string::npos && section.find("STATUS")==std::string::npos;
    touch.list = section.find("STATUS")==std::string::npos && section.find("LOG")==std::string::npos;

    const bool loadScreen = section.find("SAVEGAME_LOAD")!=std::string::npos;
    const bool saveScreen = section.find("SAVEGAME_SAVE")!=std::string::npos;
    if(loadScreen || saveScreen) {
      touch.list = false;
      touch.log  = false;
      savesKind = loadScreen ? 0 : 1;
      }
    if(section=="MENU_OPTIONS") {
      optView.host = true;
      touch.list   = false;
      }
  }
#endif

  initItems();
  initLogSections();
#ifdef OPENGOTHIC_TOUCH_UI
  scanPolish(); // the main menu says the language, the menus under it have not always a word to tell it by
  if(savesKind>=0)
    saves.reset(new SaveScreen(savesKind==0 ? SaveScreen::Load : SaveScreen::Save,scanPolish()));
#endif
  float infoX = 1000.0f/scriptDiv;
  float infoY = 7500.0f/scriptDiv;

  // There could be script-defined values
  if(vm.find_symbol_by_name("MENU_INFO_X") != nullptr && vm.find_symbol_by_name("MENU_INFO_X") != nullptr) {
    auto* symX = vm.find_symbol_by_name("MENU_INFO_X");
    auto* symY = vm.find_symbol_by_name("MENU_INFO_Y");

    infoX = float(symX->get_int())/scriptDiv;
    infoY = float(symY->get_int())/scriptDiv;
    }
  setPosition(int(infoX*float(w())),int(infoY*float(h())));

  setSelection(Gothic::inst().isInGameAndAlive() ? menu->default_ingame : menu->default_outgame);
  updateValues();
  slider = Resources::loadTexture("MENU_SLIDER_POS.TGA");

  up     = Resources::loadTexture("O.TGA");
  down   = Resources::loadTexture("U.TGA");

  Gothic::inst().pushPause();
  }

GameMenu::~GameMenu() {
  if(statusMenu) {
    if(auto w = Gothic::inst().world())
      w->script().dmaStatusScreen(false);
    }
  Gothic::flushSettings();
  Gothic::inst().popPause();
  Resources::device().waitIdle(); // safe-delete savethumb
  }

void GameMenu::resetVm(zenkit::DaedalusVm* inVm) {
  vm = inVm;
  for(int i=0; i<zenkit::IMenu::item_count; ++i){
    hItems[i].handle = nullptr;
    }
#ifdef OPENGOTHIC_TOUCH_UI
  if(optView.pane!=nullptr)
    optView.pane->resetVm(inVm);
#endif
  if(vm==nullptr)
    return;
  initItems();
  updateValues();
  }

GameMenu::QuestStat GameMenu::toStatus(std::string_view str) {
  if(str=="CURRENTMISSIONS")
    return QuestStat::Current;
  if(str=="OLDMISSIONS")
    return QuestStat::Old;
  if(str=="FAILEDMISSIONS")
    return QuestStat::Failed;
  if(str=="LOG")
    return QuestStat::Log;
  if(str=="BESTIARY")
    return QuestStat::Bestiary;
  if(str=="BOUNTYLOG")
    return QuestStat::Bounties;
  return QuestStat::Log;
  }

/// The parts of a page of the bestiary and of a wanted poster, they are shown only with the page
bool GameMenu::isCardItem(std::string_view name) {
  if(name=="MENU_ITEM_BOUNTYLOG_COMPLETED_INFO")
    return false;
  return name.starts_with("MENU_ITEM_BESTIARY_") || name.starts_with("MENU_ITEM_BOUNTYLOG_");
  }

const GameScript::LogSection* GameMenu::logSection(QuestStat st) const {
  if(st!=QuestStat::Bestiary && st!=QuestStat::Bounties)
    return nullptr;
  auto& sec = logSections[st==QuestStat::Bestiary ? 0 : 1];
  return sec.exists ? &sec : nullptr;
  }

/// The bestiary and the wanted posters of CoM 2.0: the scripts of the game make their pages, here they come to the items of the menu
void GameMenu::initLogSections() {
  bool cards = false;
  for(auto& it:hItems) {
    if(!isCardItem(it.name))
      continue;
    it.visible = false;
    cards      = true;
    }
  if(!cards)
    return;

  if(auto* w = Gothic::inst().world()) {
    logSections[0] = w->script().dmaLogSection(false);
    logSections[1] = w->script().dmaLogSection(true);
    }

  // the section that the player has not found yet cannot be chosen (IT_DISABLED of the scripts)
  for(auto& it:hItems) {
    if(it.handle==nullptr)
      continue;
    const bool best = it.name=="MENU_ITEM_SEL_BESTIARY";
    if(best || it.name=="MENU_ITEM_SEL_BOUNTYLOG") {
      const auto flags = uint32_t(it.handle->flags);
      if(logSections[best ? 0 : 1].unlocked)
        it.handle->flags = zenkit::MenuItemFlag(flags & ~uint32_t(zenkit::MenuItemFlag::DISABLED)); else
        it.handle->flags = zenkit::MenuItemFlag((flags | uint32_t(zenkit::MenuItemFlag::DISABLED)) & ~uint32_t(zenkit::MenuItemFlag::SELECTABLE));
      }
    }
  }

void GameMenu::showCard(const GameScript::LogSection& sec, size_t id, QuestStat st) {
  if(id>=sec.cards.size())
    return;
  auto&             card   = sec.cards[id];
  const std::string pref   = st==QuestStat::Bestiary ? "MENU_ITEM_BESTIARY_" : "MENU_ITEM_BOUNTYLOG_";
  const std::string viewer = pref+"CONTENT_VIEWER";
  for(auto& it:hItems) {
    if(it.handle==nullptr || !it.name.starts_with(pref) || !isCardItem(it.name))
      continue;
    it.visible = true;
    it.scroll  = 0;
    if(it.name==viewer)
      it.handle->text[0] = card.text;
    else if(it.name==viewer+"_TITLE")
      it.handle->text[0] = card.title;
    else if(it.name==viewer+"_DETAILS")
      it.handle->text[0] = card.details;
    else if(it.name==viewer+"_IMAGE")
      it.img = card.image.empty() ? nullptr : Resources::loadTexture(card.image);
    else if(it.name==viewer+"_BACK" && !card.back.empty())
      it.img = Resources::loadTexture(card.back);
    }
  update();
  }

bool GameMenu::isCompatible(const QuestLog::Quest& q, QuestStat st) {
  if(q.section==QuestLog::Section::Note && st==QuestStat::Log)
    return true;
  return (uint8_t(q.status)==uint8_t(st) && q.section!=QuestLog::Section::Note);
  }

int32_t GameMenu::numQuests(const QuestLog* ql, QuestStat st) {
  if(ql==nullptr)
    return 0;
  int32_t num = 0;
  for(size_t i=0; i<ql->questCount(); ++i)
    if(isCompatible(ql->quest(i),st))
      ++num;
  return num;
  }

void GameMenu::initItems() {
  for(int i=0; i<zenkit::IMenu::item_count; ++i){
    if(menu->items[i].empty())
      continue;

    hItems[i].name = menu->items[i];

    auto* menuItemSymbol = vm->find_symbol_by_name(hItems[i].name);
    if (menuItemSymbol != nullptr) {
      hItems[i].handle = vm->init_instance<zenkit::IMenuItem>(menuItemSymbol);
      } else {
      Tempest::Log::e("Cannot initialize menu item ", hItems[i].name, ": Symbol not found.");
      hItems[i].handle = std::make_shared<zenkit::IMenuItem>();
      }

    hItems[i].img = Resources::loadTexture(hItems[i].handle->backpic);

    if(hItems[i].handle->type==zenkit::MenuItemType::LISTBOX) {
      hItems[i].visible = false;
      }
    updateItem(hItems[i]);
    }
  }

#ifdef OPENGOTHIC_TOUCH_UI
std::string GameMenu::touchRowLabel(uint32_t index, uint32_t controlId) const {
  const auto& item    = hItems[index];
  const auto& control = hItems[controlId];
  const bool  choiceRow = control.handle->type==zenkit::MenuItemType::CHOICEBOX;

  std::string label = item.handle->text[0];
  if(choiceRow && controlId==index) {
    const auto sep = label.find('#');
    label = sep==std::string::npos ? control.handle->text[1] : label.substr(0,sep);
    }
  if(label.empty()) {
    // scripts often place the label in a separate, non-selectable TEXT item
    int best = 8193;
    for(const auto& candidate:hItems) {
      if(!candidate.handle || !candidate.visible || candidate.handle->type!=zenkit::MenuItemType::TEXT ||
         candidate.handle->text[0].empty() || candidate.handle->pos_x>=control.handle->pos_x)
        continue;
      const int distance = std::abs(candidate.handle->pos_y-control.handle->pos_y);
      if(distance<best && distance<350) {
        best  = distance;
        label = candidate.handle->text[0];
        }
      }
    }
  if(control.handle->type==zenkit::MenuItemType::INPUT && label.empty())
    label = "---";
  return label;
  }

namespace {
// Layout of the touch list, in fractions of the menu size
constexpr float TouchLeft       = 0.035f;
constexpr float TouchRight      = 0.965f;
constexpr float TouchTop        = 0.20f;
constexpr float TouchBottom     = 0.902f;
constexpr float TouchRowHeight  = 0.078f;
constexpr int   TouchRows       = 9;
constexpr float TouchLabelX     = 0.10f;
constexpr float TouchControlX   = 0.49f; // sliders react to touches on the right of it
constexpr float TouchSliderX    = 0.52f;
constexpr float TouchSliderW    = 0.30f;
constexpr float TouchChoiceMid  = 0.66f; // a tap on the left of it selects the previous value
}

// Label and value of a row are separate items, linked through the EFFECTS flag
uint32_t GameMenu::touchControl(uint32_t row) const {
  uint32_t at = row;
  for(unsigned n=0; n<zenkit::IMenu::item_count; ++n) {
    const auto& h = hItems[at].handle;
    if(!h)
      return row;
    if(h->type==zenkit::MenuItemType::SLIDER || h->type==zenkit::MenuItemType::CHOICEBOX ||
       h->type==zenkit::MenuItemType::INPUT)
      return at;
    if(!(h->flags & zenkit::MenuItemFlag::EFFECTS))
      return row;
    do {
      at = (at+1)%zenkit::IMenu::item_count;
      } while(at!=row && !isEnabled(hItems[at].handle));
    if(at==row)
      return row;
    }
  return row;
  }

std::vector<uint32_t> GameMenu::touchRows() const {
  std::vector<uint32_t> rows;
  for(uint32_t i=0; i<zenkit::IMenu::item_count; ++i) {
    const auto& item = hItems[i];
    if(!item.visible || (!isSelectable(item.handle) && !isHorSelectable(item.handle)))
      continue;
    if(embedded) {
      bool back = false;
      for(size_t a=0; a<zenkit::IMenuItem::select_action_count; ++a)
        back = back || item.handle->on_sel_action[a]==int(zenkit::MenuItemSelectAction::BACK);
      if(back)
        continue;
      }

    bool paired = false;
    for(auto prev:rows) {
      if(touchControl(prev)==i)
        paired = true;
      }
    if(!paired)
      rows.push_back(i);
    }
  return rows;
  }

/// A text that belongs to the page itself: no button, no name of an option
bool GameMenu::isPageNote(uint32_t index) const {
  const auto& it = hItems[index];
  if(!it.handle || !it.visible || it.handle->type!=zenkit::MenuItemType::TEXT || it.handle->text[0].empty() ||
     isHidden(it.handle) || isSelectable(it.handle) || isHorSelectable(it.handle))
    return false;
  for(const auto& c:hItems) {
    // the name of an option that has none in its own item, see touchRowLabel
    if(c.handle && c.visible && isSelectable(c.handle) && c.handle->text[0].empty() &&
       c.handle->pos_x>it.handle->pos_x && std::abs(c.handle->pos_y-it.handle->pos_y)<350)
      return false;
    }
  return true;
  }

bool GameMenu::isPage() const {
  if(!touch.list || embedded)
    return false;
  const auto rows = touchRows();
  if(rows.empty())
    return false;

  bool options = false;
  int  top     = int(scriptDiv);
  for(auto r:rows) {
    const auto& h = hItems[touchControl(r)].handle;
    top = std::min(top,hItems[r].handle->pos_y);
    if(h->type==zenkit::MenuItemType::SLIDER || h->type==zenkit::MenuItemType::INPUT)
      return false;
    options |= h->type==zenkit::MenuItemType::CHOICEBOX;
    }
  // the rows have to be far enough from each other for a finger
  for(auto a:rows)
    for(auto b:rows) {
      const auto& l = hItems[a].handle;
      const auto& r = hItems[b].handle;
      if(a!=b && std::abs(l->pos_y-r->pos_y)<400 && std::abs(l->pos_x-r->pos_x)<2000)
        return false;
      }

  int notes = 0, headline = 0;
  for(uint32_t i=0; i<zenkit::IMenu::item_count; ++i) {
    const auto& it = hItems[i];
    if(it.handle && it.visible && it.handle->type==zenkit::MenuItemType::TEXT && it.handle->text[0].empty() &&
       it.img!=nullptr && it.img->w()>=256 && !isHidden(it.handle) && !isSelectable(it.handle))
      return false;   // the logo of the game: the main menu
    if(!isPageNote(i))
      continue;
    if(it.handle->pos_y<=top)
      ++headline; else
      ++notes;
    }
  return notes>0 || (!options && headline>0);
  }

std::vector<GameMenu::PageItem> GameMenu::pageItems() const {
  const float W  = float(w());
  const float H  = float(h());
  const float cw = std::min(W*0.96f,H*1.55f);
  const float x0 = (W-cw)/2;
  auto X = [&](int v) { return int(x0+float(v)/scriptDiv*cw); };
  auto Y = [&](int v) { return int(H*(0.035f+float(v+750)/(scriptDiv+750.f)*0.92f)); };
  const int line = int(H*0.054f);

  const auto rows = touchRows();
  std::vector<PageItem> ret;
  for(uint32_t i=0; i<zenkit::IMenu::item_count; ++i) {
    const bool row = std::find(rows.begin(),rows.end(),i)!=rows.end();
    if(!row && !isPageNote(i))
      continue;
    const auto& h = hItems[i].handle;
    PageItem it;
    it.index   = i;
    it.control = row ? touchControl(i) : i;
    it.row     = row;
    it.text.x  = X(h->pos_x);
    it.text.y  = Y(h->pos_y);
    it.text.w  = h->dim_x>0 ? int(float(h->dim_x)/scriptDiv*cw) : std::max(1,X(int(scriptDiv))-it.text.x);
    it.text.h  = line;
    if(!row && h->pos_y<0) {
      // the headline, its place in the script fits the font of the original
      it.text.x = int(x0);
      it.text.w = int(cw);
      }
    if(it.control!=i) {
      const auto& c = hItems[it.control].handle;
      it.value.x = X(c->pos_x);
      it.value.y = Y(c->pos_y);
      it.value.w = c->dim_x>0 ? int(float(c->dim_x)/scriptDiv*cw) :
                   X(c->pos_x<int(scriptDiv/2) ? int(scriptDiv)-c->pos_x : int(scriptDiv))-it.value.x;
      it.value.h = line;
      }
    ret.push_back(it);
    }
  return ret;
  }

int GameMenu::pageRowAt(float px, float py) const {
  int   ret  = -1;
  float best = 0;
  auto test = [&](const PageItem& it, const Rect& r) {
    if(r.w<=0)
      return;
    const float dy = std::abs(py-float(r.y+r.h/2))/float(r.h);
    const float dx = std::abs(px-float(r.x+r.w/2))/float(r.w);
    if(dy>1.f || dx>0.6f)
      return;
    const float d = dy+dx*2.f;
    if(ret<0 || d<best) {
      ret  = int(it.index);
      best = d;
      }
    };
  for(auto& it:pageItems())
    if(it.row) {
      test(it,it.text);
      test(it,it.value);
      }
  return ret;
  }

int GameMenu::touchRowAt(float px, float py) const {
  if(isPage())
    return pageRowAt(px,py);
  if(!embedded && isButtonList()) {
    const auto m = mainRows();
    if(px<float(w())*0.04f || px>float(w())*0.34f)
      return -1;
    for(size_t i=size_t(touch.offset); i<m.rows.size(); ++i) {
      const int top = m.y0+m.top[i]-m.top[size_t(touch.offset)];
      if(py>=float(top) && py<float(top+m.rowH))
        return int(m.rows[i]);
      }
    return -1;
    }
  if(embedded) {
    const auto g = panelGeom();
    if(px<0 || px>float(w()) || py<float(g.rowsTop) || py>=float(g.rowsTop+g.rowH*g.visible))
      return -1;
    const auto rows = touchRows();
    const int  n    = touch.offset+int((py-float(g.rowsTop))/float(g.rowH));
    return n>=0 && size_t(n)<rows.size() ? int(rows[size_t(n)]) : -1;
    }
  if(px<float(w())*TouchLeft || px>float(w())*TouchRight ||
     py<float(h())*TouchTop  || py>=float(h())*TouchBottom)
    return -1;

  const auto rows = touchRows();
  const int  n    = touch.offset+int((py/float(h())-TouchTop)/TouchRowHeight);
  return n>=0 && size_t(n)<rows.size() ? int(rows[size_t(n)]) : -1;
  }

void GameMenu::textKey(const Tempest::KeyEvent& e) {
  if(saves==nullptr)
    return;
  saves->key(e);
  update();
  }

bool GameMenu::closeInner() {
  if(saves==nullptr)
    return false;
  const bool closed = saves->cancel();
  update();
  return closed;
  }

/// what the screen of the saves has asked for: the menu is the last thing that is touched, it can be gone after this
void GameMenu::finishSaves() {
  if(saves==nullptr)
    return;
  switch(saves->takeResult()) {
    case SaveScreen::Result::None:
      break;
    case SaveScreen::Result::Back:
      owner.popMenu();
      break;
    case SaveScreen::Result::Close:
      owner.closeAll();
      break;
    }
  }

/// phase: 0 - down, 1 - move, 2 - up, 3 - cancel
void GameMenu::mobileTouch(float px, float py, int phase) {
  if(optView.host) {
    optionsTouch(px,py,phase);
    return;
    }
  if(saves!=nullptr) {
    saves->touch(px,py,phase,w(),h());
    update();
    return;
    }
  if(touch.log) {
    mobileLogTouch(px,py,phase);
    return;
    }
  if(phase==3 || !isTouchMenu() || ctrlInput!=nullptr) {
    touch.slider   = -1;
    touch.dragging = false;
    touch.consumed = false;
    return;
    }

  if(phase==0) {
    touch.slider   = -1;
    touch.consumed = false;
    touch.dragging = false;
    touch.startX   = px;
    touch.startY   = py;

    const int row = touchRowAt(px,py);
    if(row<0 || !isEnabled(hItems[row].handle) || px<(embedded ? float(panelGeom().trackX0)-float(h())*0.04f : float(w())*TouchControlX))
      return;
    const auto id = touchControl(uint32_t(row));
    auto&      h  = hItems[id].handle;
    if(h->type!=zenkit::MenuItemType::SLIDER || h->on_chg_set_option.empty())
      return;
    touch.slider  = int(id);
    touch.preview = Gothic::settingsGetF(h->on_chg_set_option_section,h->on_chg_set_option);
    setSelection(row);
    return;
    }

  if(touch.slider<0)
    return;

  // vertical swipes scroll the list, they must not change the slider
  const float dx = std::abs(px-touch.startX);
  const float dy = std::abs(py-touch.startY);
  if(!touch.dragging && dy>float(h())*0.035f && dy>dx) {
    touch.slider = -1;
    return;
    }
  if(dx>float(h())*0.02f && dx>dy*1.25f)
    touch.dragging = true;
  if(touch.dragging || phase==2) {
    if(embedded) {
      const auto g = panelGeom();
      touch.preview = std::clamp((px-float(g.trackX0))/float(std::max(1,g.trackX1-g.trackX0)),0.f,1.f);
      } else {
      touch.preview = std::clamp((px/float(w())-TouchSliderX)/TouchSliderW,0.f,1.f);
      }
    }
  update();

  if(phase==2) {
    touch.consumed = true;
    auto& item = hItems[touch.slider];
    Gothic::settingsSetF(item.handle->on_chg_set_option_section,item.handle->on_chg_set_option,touch.preview);
    updateItem(item);
    touch.slider   = -1;
    touch.dragging = false;
    }
  }

void GameMenu::mobileScroll(float dy) {
  if(touch.log || saves!=nullptr)
    return;
  if(optView.host) {
    if(optView.pane!=nullptr)
      optView.pane->mobileScroll(dy);
    return;
    }
  if(touch.consumed || ctrlInput!=nullptr)
    return;
  if(isPage())
    return;
  if(!touch.list) {
    onKeyboard(dy<0 ? KeyCodec::Back : KeyCodec::Forward);
    return;
    }
  const int rows = int(touchRows().size());
  const int vis  = visibleRows();
  touch.offset = std::clamp(touch.offset+(dy<0 ? 2 : -2),0,std::max(0,rows-vis));
  update();
  }

void GameMenu::mobileTap(float px, float py) {
  if(optView.host) {
    optionsTap(px,py);
    return;
    }
  if(saves!=nullptr) {
    saves->tap(px,py,w(),h());
    update();
    finishSaves();
    return;
    }
  if(touch.log) {
    mobileLogTap(px,py);
    return;
    }
  if(!isTouchMenu() || ctrlInput!=nullptr || touch.consumed)
    return;

  const int row = touchRowAt(px,py);
  if(row<0 || !isEnabled(hItems[row].handle))
    return;
  setSelection(row);

  const auto id      = touchControl(uint32_t(row));
  auto&      control = hItems[id];
  if(control.handle->type==zenkit::MenuItemType::SLIDER)
    return;
  if(control.handle->type==zenkit::MenuItemType::CHOICEBOX) {
    float mid = embedded ? float(panelGeom().valueR)-float(w())*0.12f : float(w())*TouchChoiceMid;
    if(isPage()) {
      for(auto& it:pageItems())
        if(it.index==uint32_t(row))
          mid = float(it.value.x+it.value.w/2);
      }
    int         dir = px<mid ? -1 : 1;
    if(embedded && strEnumSize(control.handle->text[0])==2) {
      // a switch: a tap changes it, whatever the place
      const bool on = Gothic::settingsGetI(control.handle->on_chg_set_option_section,control.handle->on_chg_set_option)!=0;
      dir = on ? -1 : 1;
      }
    exec(hItems[row],dir,dir<0 ? KeyCodec::Left : KeyCodec::Right);
    } else {
    onKeyboard(KeyCodec::ActionGeneric);
    }
  }

namespace {
const Color Gold     (0.82f,0.66f,0.34f,0.95f);
const Color GoldSoft (0.82f,0.66f,0.34f,0.55f);
const Color Hairline (0.60f,0.64f,0.70f,0.28f);

void touchBar(Painter& p, int x0, int y, int x1, int th, const Color& c) {
  if(x1<=x0)
    return;
  p.setBrush(Brush(c));
  p.drawRect(x0,y-th/2,x1-x0,th);
  }

void touchDiamond(Painter& p, float cx, float cy, float r, const Color& c) {
  p.setBrush(Brush(c));
  p.drawTriangle(cx-r,cy,0.f,0.f, cx,cy-r,0.f,0.f, cx+r,cy,0.f,0.f);
  p.drawTriangle(cx-r,cy,0.f,0.f, cx+r,cy,0.f,0.f, cx,cy+r,0.f,0.f);
  }

/// A line with a diamond in the middle
void touchDivider(Painter& p, int x0, int x1, int y, float ms, const Color& c, float diamond) {
  const int   cx  = (x0+x1)/2;
  const float r   = diamond*ms;
  const int   gap = int(r*2.2f);
  const int   th  = std::max(1,int(ms*1.2f));
  touchBar(p,x0,y,cx-gap,th,c);
  touchBar(p,cx+gap,y,x1,th,c);
  touchDiamond(p,float(cx),float(y),r,c);
  }

void touchStroke(Painter& p, float x0, float y0, float x1, float y1, float thickness, const Color& c) {
  const float dx  = x1-x0;
  const float dy  = y1-y0;
  const float len = std::max(0.001f,std::sqrt(dx*dx+dy*dy));
  const float nx  = -dy/len*thickness/2;
  const float ny  =  dx/len*thickness/2;
  p.setBrush(Brush(c));
  p.drawTriangle(x0+nx,y0+ny,0.f,0.f, x0-nx,y0-ny,0.f,0.f, x1+nx,y1+ny,0.f,0.f);
  p.drawTriangle(x1+nx,y1+ny,0.f,0.f, x0-nx,y0-ny,0.f,0.f, x1-nx,y1-ny,0.f,0.f);
  }

void touchFrame(Painter& p, int x, int y, int w, int h, int th, const Color& border, const Color& body) {
  p.setBrush(Brush(border));
  p.drawRect(x,y,w,h);
  p.setBrush(Brush(body));
  p.drawRect(x+th,y+th,w-2*th,h-2*th);
  }
}

void GameMenu::paintPage(Painter& p) {
  const int   W  = w();
  const int   H  = h();
  const float ms = std::min(float(W)/1000.f,float(H)/540.f);
  p.setBrush(Brush(Color(0.f,0.f,0.f,0.82f)));
  p.drawRect(0,0,W,H);

  // the size of the letters follows the page, not the font of the game: the lines of the script stand close to each other
  auto fontFor = [&](const Item& item, Resources::FontType type) {
    const auto&  name  = item.handle->fontname;
    const bool   small = name.find("10")!=std::string::npos;
    auto         fnt   = Resources::font(name,type,1.f);
    const float  px    = float(H)*(small ? 0.040f : 0.050f);
    fnt.setScale(px/float(std::max(1,fnt.pixelSize())));
    return fnt;
    };
  auto line = [&](GthFont fnt, const Rect& r, std::string_view txt, bool center) {
    const int tw = fnt.textSize(txt).w;
    if(tw>r.w && tw>0) {
      const float px = float(fnt.pixelSize())*std::max(0.5f,float(r.w)/float(tw));
      fnt.setScale(1.f);
      fnt.setScale(px/float(std::max(1,fnt.pixelSize())));
      }
    const int x = center ? r.x+(r.w-fnt.textSize(txt).w)/2 : r.x;
    fnt.drawText(p,x,r.y+r.h/2+fnt.pixelSize()/2,txt);
    return x;
    };

  int bottom = 0;
  for(auto& it:pageItems()) {
    auto&       item     = hItems[it.index];
    const auto& flags    = item.handle->flags;
    const bool  selected = it.row && &item==selectedItem();
    const auto  type     = it.row && !isEnabled(item.handle) ? Resources::FontType::Disabled :
                           (selected ? Resources::FontType::Hi : Resources::FontType::Normal);
    auto        fnt      = fontFor(item,type);
    const bool  center   = (flags & zenkit::MenuItemFlag::CENTERED) && (item.handle->dim_x>0 || item.handle->pos_y<0);
    bottom = std::max(bottom,it.text.y);

    if(!it.row) {
      if(flags & zenkit::MenuItemFlag::MULTILINE)
        fnt.drawText(p,it.text.x,it.text.y+fnt.pixelSize(),it.text.w,H-it.text.y,item.handle->text[0],center ? AlignHCenter : NoAlign); else
        line(fnt,it.text,item.handle->text[0],center);
      continue;
      }

    const std::string label = touchRowLabel(it.index,it.control);
    const int         x     = line(fnt,it.text,label,center);
    if(it.control==it.index) {
      if(selected)
        touchDiamond(p,float(x)-14.f*ms,float(it.text.y+it.text.h/2),5.f*ms,Gold);
      continue;
      }

    // the value of the option
    auto&       control = hItems[it.control];
    const auto& r       = it.value;
    const int   th      = std::max(2,int(2*ms));
    const int   yc      = r.y+r.h/2;
    getText(control,textBuf);
    touchFrame(p,r.x,r.y,r.w,r.h,th,selected ? Gold : GoldSoft,Color(0.02f,0.03f,0.05f,0.82f));
    const int arrow = int(26*ms);
    auto      val   = fontFor(item,type);
    line(val,Rect(r.x+arrow,r.y,r.w-2*arrow,r.h),textBuf.data(),true);
    touchStroke(p,float(r.x)+16.f*ms,float(yc)-6.f*ms,float(r.x)+10.f*ms,float(yc),2.f*ms,Gold);
    touchStroke(p,float(r.x)+10.f*ms,float(yc),float(r.x)+16.f*ms,float(yc)+6.f*ms,2.f*ms,Gold);
    touchStroke(p,float(r.x+r.w)-16.f*ms,float(yc)-6.f*ms,float(r.x+r.w)-10.f*ms,float(yc),2.f*ms,Gold);
    touchStroke(p,float(r.x+r.w)-10.f*ms,float(yc),float(r.x+r.w)-16.f*ms,float(yc)+6.f*ms,2.f*ms,Gold);
    }

  // the second text of the selected item is its description
  if(auto sel=selectedItem(); sel!=nullptr && sel->handle->type==zenkit::MenuItemType::TEXT && !sel->handle->text[1].empty() &&
     bottom<int(float(H)*0.80f)) {
    auto fnt = Resources::font(Resources::FontType::Normal,1.f);
    fnt.setScale(float(H)*0.038f/float(std::max(1,fnt.pixelSize())));
    line(fnt,Rect(int(float(W)*0.05f),int(float(H)*0.89f),int(float(W)*0.80f),int(float(H)*0.05f)),sel->handle->text[1],true);
    }
  }

void GameMenu::paintTouch(Painter& p) {
  if(isPage()) {
    paintPage(p);
    return;
    }
  if(isButtonList()) {
    paintMainList(p);
    return;
    }
  const auto rows = touchRows();
  touch.offset = std::clamp(touch.offset,0,std::max(0,int(rows.size())-TouchRows));

  const float ms    = std::min(float(w())/1000.f,float(h())/540.f)*Gothic::interfaceScale(this);
  const int   W     = w();
  const int   H     = h();
  const int   left  = int(float(W)*TouchLabelX);
  const int   rowH  = int(float(H)*TouchRowHeight);
  const int   midX  = W/2;

  // the screen is darkened under the text
  p.setBrush(Brush(Color(0.f,0.f,0.f,0.42f)));
  p.drawRect(0,0,W,H);

  // rows with a value (slider, choice) are options, the rest is a list of buttons
  auto isValued = [&](uint32_t index) {
    const auto id = touchControl(index);
    const auto t  = hItems[id].handle->type;
    return t==zenkit::MenuItemType::SLIDER || t==zenkit::MenuItemType::CHOICEBOX ||
           (t==zenkit::MenuItemType::INPUT && hItems[id].handle->on_chg_set_option_section=="KEYS");
    };
  bool options = false;
  for(auto r:rows)
    options = options || isValued(r);

  // title: the heading of the menu, or the game
  std::string heading;
  {
    int best = 1800;
    for(const auto& candidate:hItems) {
      if(!candidate.handle || !candidate.visible || candidate.handle->type!=zenkit::MenuItemType::TEXT ||
         candidate.handle->text[0].empty() || isSelectable(candidate.handle) || candidate.handle->pos_y>=best)
        continue;
      best    = candidate.handle->pos_y;
      heading = candidate.handle->text[0];
      }
    if(heading.empty() || !options)
      heading = Gothic::inst().version().game==2 ? "GOTHIC II" : "GOTHIC";
  }

  auto title = Resources::font(Resources::FontType::Normal,ms*1.45f);
  title.drawText(p,midX-title.textSize(heading).w/2,int(float(H)*0.125f),heading);
  touchDivider(p,int(float(W)*0.28f),int(float(W)*0.72f),int(float(H)*0.155f),ms,Gold,5.f);

  for(int row=0; row<TouchRows && size_t(touch.offset+row)<rows.size(); ++row) {
    const uint32_t index     = rows[size_t(touch.offset+row)];
    const uint32_t controlId = touchControl(index);
    auto&          item      = hItems[index];
    auto&          control   = hItems[controlId];

    const bool selected = &item==selectedItem();
    auto type = !isEnabled(item.handle) ? Resources::FontType::Disabled :
                (selected ? Resources::FontType::Hi : Resources::FontType::Normal);
    const float baseScale = ms*(options ? 0.95f : 1.15f);
    auto font = Resources::font(item.handle->fontname,type,baseScale);

    const bool sliderRow = control.handle->type==zenkit::MenuItemType::SLIDER;
    const bool choiceRow = control.handle->type==zenkit::MenuItemType::CHOICEBOX;
    const bool keysRow   = control.handle->type==zenkit::MenuItemType::INPUT &&
                           control.handle->on_chg_set_option_section=="KEYS";
    const bool hasValue  = sliderRow || choiceRow || keysRow;

    const std::string label = touchRowLabel(index,controlId);

    // The text fits its row: the fonts of the mods are bigger than the ones of the game, and the scale follows the width of the
    // screen, on a screen of 4:3 (a foldable, a tablet) the buttons ran into each other ("Dalej" over "Wroc" of New Balance) and
    // the long names of the options were cut in the middle. Smaller down to a half, what is still too long is cut as before.
    {
      float k = 1.f;
      const int maxH = int(float(rowH)*(hasValue ? 0.80f : 0.85f));
      if(font.pixelSize()>maxH && font.pixelSize()>0)
        k = float(maxH)/float(font.pixelSize());
      const float maxW = hasValue ? float(W)*(TouchSliderX-TouchLabelX)-20.f*ms : float(W)*0.80f;
      const int   tw   = font.textSize(label).w;
      if(tw>0 && float(tw)*k>maxW)
        k = maxW/float(tw);
      k = std::max(k,0.5f);
      if(k<1.f)
        font.setScale(baseScale*k);
    }

    const int  yy        = int(float(H)*(TouchTop+float(row)*TouchRowHeight));
    const int  yc        = yy+rowH/2;
    const int  yText     = yc+font.pixelSize()/2;
    if(!hasValue) {
      // a button: centered, the selected one is framed with ornaments
      const int tw = font.textSize(label).w;
      font.drawText(p,midX-tw/2,yText,label);
      if(selected && isEnabled(item.handle)) {
        const int   th  = std::max(2,int(ms*1.6f));
        const int   gap = int(24*ms);
        const int   len = int(float(W)*(options ? 0.07f : 0.09f));
        const float r   = 5.f*ms;
        touchBar(p,midX-tw/2-gap-len,yc,midX-tw/2-gap,th,Gold);
        touchBar(p,midX+tw/2+gap,yc,midX+tw/2+gap+len,th,Gold);
        touchDiamond(p,float(midX-tw/2-gap),float(yc),r,Gold);
        touchDiamond(p,float(midX+tw/2+gap),float(yc),r,Gold);
        }
      if(!options && row+1<TouchRows && size_t(touch.offset+row+1)<rows.size())
        touchDivider(p,int(float(W)*0.37f),int(float(W)*0.63f),yy+rowH,ms,Hairline,3.f);
      continue;
      }

    p.setScissor(int(float(W)*TouchLeft),yy,int(float(W)*0.44f),rowH);
    font.drawText(p,left,yText,label);
    p.setScissor(0,0,W,H);

    // values of the options
    const int x1 = int(float(W)*TouchSliderX);
    const int ww = int(float(W)*TouchSliderW);
    if(sliderRow) {
      const float value = int(controlId)==touch.slider ? touch.preview :
        Gothic::settingsGetF(control.handle->on_chg_set_option_section,control.handle->on_chg_set_option);
      const float v     = std::clamp(value,0.f,1.f);
      const int   th    = std::max(5,int(7*ms));
      p.setBrush(Brush(Color(0.02f,0.03f,0.05f,0.90f)));
      p.drawRect(x1,yc-th/2-1,ww,th+2);
      p.setBrush(Brush(Gold));
      p.drawRect(x1,yc-th/2,int(float(ww)*v),th);
      touchDiamond(p,float(x1)+float(ww)*v,float(yc),11.f*ms,Color(0.98f,0.86f,0.50f,1.f));
      } else
    if(keysRow) {
      auto value = KeyCodec::keysStr(Gothic::settingsGetS(control.handle->on_chg_set_option_section,
                                                          control.handle->on_chg_set_option));
      font.drawText(p,x1,yText,value);
      } else
    if(choiceRow) {
      getText(control,textBuf);
      const std::string value = textBuf.data();
      const bool        toggle = strEnumSize(control.handle->text[0])==2;
      const int         ph     = int(float(rowH)*0.66f);
      const int         px     = x1-int(6*ms);
      const int         pw     = toggle ? int(float(W)*0.17f) : ww+int(12*ms);
      const int         th     = std::max(2,int(2*ms));
      touchFrame(p,px,yc-ph/2,pw,ph,th,GoldSoft,Color(0.02f,0.03f,0.05f,0.82f));

      const int avail = pw-int(70*ms);
      auto valueFont  = font;
      if(font.textSize(value).w>avail && avail>0)
        valueFont.setScale(ms*0.95f*float(avail)/float(font.textSize(value).w));
      if(toggle) {
        const int  r    = ph/2-th-int(3*ms);
        const bool on   = Gothic::settingsGetI(control.handle->on_chg_set_option_section,control.handle->on_chg_set_option)!=0;
        const int  knob = on ? px+pw-r-th-int(5*ms) : px+r+th+int(5*ms);
        valueFont.drawText(p,on ? px+int(14*ms) : px+pw-int(14*ms)-valueFont.textSize(value).w,yText,value);
        touchDiamond(p,float(knob),float(yc),float(r)*1.25f,Color(0.95f,0.80f,0.45f,1.f));
        } else {
        valueFont.drawText(p,px+pw/2-valueFont.textSize(value).w/2,yText,value);
        font.drawText(p,px+int(14*ms),yText,"<");
        font.drawText(p,px+pw-int(14*ms)-font.textSize(">").w,yText,">");
        }
      }
    touchDivider(p,left,int(float(W)*0.88f),yy+rowH,ms,Hairline,3.f);
    }

  // description of the selected button and the version
  if(!options) {
    if(auto sel=selectedItem()) {
      const auto& h = sel->handle;
      if(h->type==zenkit::MenuItemType::BUTTON && !h->text[1].empty()) {
        auto small = Resources::font(Resources::FontType::Normal,ms*0.85f);
        const std::string& txt = h->text[1];
        small.drawText(p,midX-small.textSize(txt).w/2,int(float(H)*0.935f),txt);
        touchDivider(p,int(float(W)*0.33f),int(float(W)*0.67f),int(float(H)*0.895f),ms,Gold,5.f);
        }
      }
    }
  if(owner.hasVersionLine()) {
    auto small = Resources::font(Resources::FontType::Disabled,ms*0.8f);
    small.drawText(p,midX-small.textSize(appBuild).w/2,int(float(H)*0.975f),appBuild);
    }

  if(rows.size()>size_t(TouchRows)) {
    auto small = Resources::font(ms);
    const int last = std::min(touch.offset+TouchRows,int(rows.size()));
    string_frm page(touch.offset+1," - ",last," / ",int(rows.size()));
    small.drawText(p,left,int(float(H)*0.975f),page);
    }
  }
/// The frame of the original menu, as large as the screen allows
Tempest::Rect GameMenu::touchFrameRect() const {
  float fw = float(w())*0.96f;
  float fh = float(h())*0.96f;
  const auto orig = originalSize();
  if(orig.w>0 && orig.h>0) {
    const float aspect = float(orig.w)/float(orig.h);
    if(fw/fh>aspect)
      fw = fh*aspect; else
      fh = fw/aspect;
    }
  return Tempest::Rect(int((float(w())-fw)/2),int((float(h())-fh)/2),int(fw),int(fh));
  }

void GameMenu::paintTouchFrame(Painter& p, const Tempest::Rect& r) {
  p.setBrush(Brush(Color(0.f,0.f,0.f,0.38f)));
  p.drawRect(0,0,w(),h());
  if(back!=nullptr) {
    p.setBrush(*back);
    p.drawRect(r.x,r.y,r.w,r.h,0,0,back->w(),back->h());
    } else {
    touchFrame(p,r.x,r.y,r.w,r.h,3,Color(0.45f,0.45f,0.47f,1.f),Color(0.03f,0.03f,0.035f,1.f));
    }
  }

/// The journal for a phone, in the frame of the original one: sections on the left, quests or their notes on the right
GameMenu::LogView GameMenu::touchLogView() const {
  LogView v;
  v.frame = touchFrameRect();
  const auto& f = v.frame;
  auto fx = [&](float n) { return f.x+int(float(f.w)*n); };
  auto fy = [&](float n) { return f.y+int(float(f.h)*n); };

  // slots of the sections are drawn by the picture of the menu
  if(touchLogTabs().size()==6) {
    // CoM 2.0: six sections, the first one is above the first line of the picture
    for(int i=0; i<6; ++i)
      v.tab[i] = Tempest::Rect(fx(0.045f),fy(0.154f+0.1235f*float(i-1)),int(float(f.w)*0.317f),int(float(f.h)*0.1235f));
    } else {
    for(int i=0; i<4; ++i)
      v.tab[i] = Tempest::Rect(fx(0.045f),fy(0.150f+0.1255f*float(i)),int(float(f.w)*0.317f),int(float(f.h)*0.1255f));
    }

  v.area = Tempest::Rect(fx(0.380f),fy(0.070f),int(float(f.w)*0.560f),int(float(f.h)*0.845f));
  v.back = Tempest::Rect(v.area.x,v.area.y,int(float(f.h)*0.085f),int(float(f.h)*0.085f));
  return v;
  }

std::vector<GameMenu::LogEntry> GameMenu::touchLogQuests() const {
  const auto tabs = touchLogTabs();
  const auto stat = tabs[size_t(std::clamp(touchLog.tab,0,int(tabs.size())-1))].stat;
  std::vector<LogEntry> ret;
  if(auto* sec = logSection(stat)) {
    for(auto& c:sec->cards) {
      LogEntry e;
      e.name  = c.title;
      e.image = c.image;
      e.paper = c.back;
      e.entry.push_back(c.text);
      if(!c.details.empty())
        e.entry.push_back(c.details);
      ret.push_back(std::move(e));
      }
    return ret;
    }
  if(auto ql = Gothic::inst().questLog()) {
    for(size_t i=0; i<ql->questCount(); ++i) {
      auto& quest = ql->quest(ql->questCount()-i-1); // the newest is the first
      if(isCompatible(quest,stat)) {
        LogEntry e;
        e.name = quest.name;
        for(auto& s:quest.entry)
          e.entry.push_back(s);
        ret.push_back(std::move(e));
        }
      }
    }
  return ret;
  }

std::vector<GameMenu::LogTab> GameMenu::touchLogTabs() const {
  static const std::pair<QuestStat,std::string_view> items[6] = {
    {QuestStat::Current,  "MENU_ITEM_SEL_MISSIONS_ACT"},
    {QuestStat::Old,      "MENU_ITEM_SEL_MISSIONS_OLD"},
    {QuestStat::Failed,   "MENU_ITEM_SEL_MISSIONS_FAILED"},
    {QuestStat::Log,      "MENU_ITEM_SEL_LOG"},
    {QuestStat::Bestiary, "MENU_ITEM_SEL_BESTIARY"},
    {QuestStat::Bounties, "MENU_ITEM_SEL_BOUNTYLOG"},
    };
  std::vector<LogTab> ret;
  if(logSection(QuestStat::Bestiary)!=nullptr && logSection(QuestStat::Bounties)!=nullptr) {
    for(auto& [stat,name]:items)
      for(auto& it:hItems)
        if(it.name==name && it.handle!=nullptr) {
          auto* sec = logSection(stat);
          ret.push_back({stat,it.handle->text[0],sec!=nullptr && !sec->unlocked});
          break;
          }
    if(ret.size()==6)
      return ret;
    ret.clear();
    }
  const auto names = touchLogTabNames();
  for(size_t i=0; i<names.size(); ++i)
    ret.push_back({items[i].first,names[i],false});
  return ret;
  }

/// Names of the sections are taken from the buttons of the menu, in the order of the screen
std::array<std::string,4> GameMenu::touchLogTabNames() const {
  std::array<std::string,4> names = {"Current","Finished","Failed","Info"};

  // the sections are the selectable texts of the left column
  auto collect = [&](bool selectableOnly) {
    std::vector<const Item*> found;
    for(const auto& it:hItems) {
      if(!it.handle || !it.visible || isHidden(it.handle) || it.handle->text[0].empty())
        continue;
      if(it.handle->type==zenkit::MenuItemType::LISTBOX || it.handle->type==zenkit::MenuItemType::SLIDER)
        continue;
      if(it.handle->pos_x>3600 || it.handle->pos_y<600 || it.handle->pos_y>5600)
        continue;
      if(selectableOnly && !isSelectable(it.handle))
        continue;
      found.push_back(&it);
      }
    std::sort(found.begin(),found.end(),[](const Item* a, const Item* b){
      return a->handle->pos_y<b->handle->pos_y;
      });
    return found;
    };

  auto found = collect(true);
  if(found.size()<4)
    found = collect(false);
  if(found.size()>=4) {
    for(size_t i=0; i<4; ++i)
      names[i] = found[i]->handle->text[0];
    }
  return names;
  }

void GameMenu::mobileLogTouch(float px, float py, int phase) {
  const auto v = touchLogView();
  if(phase==0) {
    touchLog.drag   = 0;
    touchLog.startY = py;
    if(v.area.contains(int(px),int(py))) {
      touchLog.drag        = touchLog.notes ? 2 : 1;
      touchLog.startScroll = touchLog.notes ? touchLog.textScroll : touchLog.listScroll;
      }
    return;
    }
  if(phase>=2 || touchLog.drag==0) {
    touchLog.drag = 0;
    return;
    }

  // a finger that only trembles is a tap, not a scroll
  const float dead = float(h())*0.012f;
  float dy = touchLog.startY-py;
  dy = dy>dead ? dy-dead : dy<-dead ? dy+dead : 0.f;

  if(touchLog.drag==1)
    touchLog.listScroll = std::clamp(touchLog.startScroll+dy,0.f,float(touchLog.listMax)); else
    touchLog.textScroll = std::clamp(touchLog.startScroll+dy,0.f,float(touchLog.textMax));
  update();
  }

void GameMenu::mobileLogTap(float px, float py) {
  const auto v    = touchLogView();
  const auto tabs = touchLogTabs();
  for(int i=0; i<int(tabs.size()); ++i) {
    if(!v.tab[i].contains(int(px),int(py)))
      continue;
    if(tabs[size_t(i)].locked)
      return;
    touchLog.tab        = i;
    touchLog.sel        = 0;
    touchLog.notes      = false;
    touchLog.listScroll = 0;
    touchLog.textScroll = 0;
    Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_BROWSE"));
    update();
    return;
    }

  if(touchLog.notes) {
    if(v.back.contains(int(px),int(py))) {
      touchLog.notes = false;
      Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_BROWSE"));
      update();
      }
    return;
    }

  if(v.area.contains(int(px),int(py))) {
    const int at = int(py)-v.area.y+int(touchLog.listScroll);
    for(size_t i=0; i<touchLog.rows.size(); ++i) {
      if(at<touchLog.rows[i].first || at>=touchLog.rows[i].first+touchLog.rows[i].second)
        continue;
      touchLog.sel        = int(i);
      touchLog.notes      = true;
      touchLog.textScroll = 0;
      Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_SELECT"));
      update();
      return;
      }
    }
  }

void GameMenu::paintTouchLog(Painter& p) {
  const auto  v  = touchLogView();
  const auto& f  = v.frame;
  const float ms = std::min(float(f.w)/1000.f,float(f.h)/700.f);
  const auto prefs = AndroidInput::preferences();
  const float textPx = 29*ms*(float(prefs.gui)/100.f)*(float(prefs.dialogsize)/100.f);
  const int   W  = w();
  const int   H  = h();

  paintTouchFrame(p,f);

  // sections: the text is in the middle of its slot, the chosen one is bright
  const auto tabs  = touchLogTabs();
  const int  tabsN = int(tabs.size());
  for(int i=0; i<tabsN; ++i) {
    const auto& name = tabs[size_t(i)].name;
    ReadingFont font(textPx,i==touchLog.tab ? Gold : (tabs[size_t(i)].locked ? Color(0.45f,0.45f,0.45f,1.f) : Color(1.f)));
    const auto& r  = v.tab[i];
    const int   pw = r.w-int(24*ms);
    while(font.pixelSize()>1 && font.textSize(pw,name).h>r.h)
      font.shrink();
    const int   th = font.textSize(pw,name).h;
    font.drawText(p,r.x+int(12*ms),r.y+(r.h-th)/2+font.pixelSize(),pw,0,name,Tempest::AlignHCenter);
    if(i==touchLog.tab) {
      const int   tw = font.textSize(pw,name).w;
      const float cy = float(r.y)+float(r.h)*0.5f;
      const float d  = 4.5f*ms;
      touchDiamond(p,float(r.x+r.w/2-tw/2)-14*ms,cy,d,Gold);
      touchDiamond(p,float(r.x+r.w/2+tw/2)+14*ms,cy,d,Gold);
      }
    }

  // Keep the script's localized labels, but lay out each label with its value.
  {
    std::array<const Item*,2> values = {};
    for(const auto& it:hItems) {
      if(!it.visible || !it.handle)
        continue;
      if(it.name=="MENU_ITEM_DAY") values[0] = &it;
      if(it.name=="MENU_ITEM_TIME") values[1] = &it;
      }
    std::array<std::string,2> rows;
    for(const auto& it:hItems) {
      if(!it.visible || !it.handle || it.handle->type!=zenkit::MenuItemType::TEXT ||
         it.handle->pos_x>3000 || it.handle->pos_y<5000 || &it==values[0] || &it==values[1] || it.name.starts_with("MENU_ITEM_SEL_"))
        continue;
      const auto distance = [&](const Item* value) {
        return value ? std::abs(int(it.handle->pos_y)-int(value->handle->pos_y)) : std::numeric_limits<int>::max();
        };
      auto& row = rows[distance(values[0])<=distance(values[1]) ? 0u : 1u];
      if(!it.handle->text[0].empty())
        row += it.handle->text[0]+" ";
      }
    const auto& tab = v.tab[tabsN-1];
    const int top = tab.y+tab.h;
    const int rowHeight = std::max(1,(f.y+int(float(f.h)*(tabsN>4 ? 0.95f : 0.90f))-top)/2);
    ReadingFont font(textPx*0.85f);
    for(size_t i=0;i<rows.size();++i) {
      if(values[i])
        rows[i] += values[i]->handle->text[0];
      while(font.pixelSize()>1 && (font.textSize(tab.w,rows[i]).h>font.pixelSize() || font.pixelSize()>rowHeight))
        font.shrink();
      }
    for(size_t i=0;i<rows.size();++i)
      font.drawText(p,tab.x,top+int(i)*rowHeight+(rowHeight+font.pixelSize())/2,tab.w,0,rows[i],AlignHCenter);
  }

  const auto quests = touchLogQuests();
  touchLog.sel = std::clamp(touchLog.sel,0,std::max(0,int(quests.size())-1));
  if(quests.empty())
    touchLog.notes = false;

  auto        a   = v.area;
  const int   pad = int(12*ms);

  if(auto* sec = logSection(tabs[size_t(std::clamp(touchLog.tab,0,tabsN-1))].stat); sec!=nullptr && !sec->info.empty() && !touchLog.notes) {
    ReadingFont font(textPx*0.85f,Gold);
    const int ih = font.pixelSize()+2*pad;
    a.h -= ih;
    font.drawText(p,a.x+pad,a.y+a.h+pad+font.pixelSize(),a.w-2*pad,0,sec->info,Tempest::AlignHCenter);
    }

  if(!touchLog.notes) {
    // list of the quests
    ReadingFont fnt(textPx);
    touchLog.rows.clear();
    int y = 0;
    for(auto& q:quests) {
      const int th = fnt.textSize(a.w-2*pad,q.name).h;
      const int rh = std::max(th+2*pad,int(float(f.h)*0.085f));
      touchLog.rows.emplace_back(y,rh);
      y += rh;
      }
    touchLog.listMax    = std::max(0,y-a.h);
    touchLog.listScroll = std::clamp(touchLog.listScroll,0.f,float(touchLog.listMax));

    p.setScissor(a.x,a.y,a.w,a.h);
    for(size_t i=0; i<quests.size(); ++i) {
      const int ry = a.y+touchLog.rows[i].first-int(touchLog.listScroll);
      const int rh = touchLog.rows[i].second;
      if(ry+rh<a.y || ry>a.y+a.h)
        continue;
      const int th = fnt.textSize(a.w-2*pad,quests[i].name).h;
      fnt.drawText(p,a.x+pad,ry+(rh-th)/2+fnt.pixelSize(),a.w-2*pad,0,quests[i].name,Tempest::AlignLeft);
      touchBar(p,a.x+pad,ry+rh,a.x+a.w-pad,1,Hairline);
      }
    p.setScissor(0,0,W,H);

    if(touchLog.listMax>0) {
      const int bw = std::max(3,int(3*ms));
      const int th = std::max(bw*4,int(float(a.h)*float(a.h)/float(a.h+touchLog.listMax)));
      const int ty = a.y+int(float(a.h-th)*touchLog.listScroll/float(touchLog.listMax));
      p.setBrush(Brush(Color(0.86f,0.68f,0.30f,0.75f)));
      p.drawRect(a.x+a.w-bw-2,ty,bw,th);
      }
    return;
    }

  // notes of the quest
  ReadingFont head(textPx,Gold);
  ReadingFont fnt(textPx);
  auto& q   = quests[size_t(touchLog.sel)];

  // the way back to the list
  {
    const auto& b = v.back;
    const float r  = float(b.w)*0.18f;
    const float cx = float(b.x)+float(b.w)*0.5f;
    const float cy = float(b.y)+float(b.h)*0.5f;
    const float th = std::max(2.f,2.5f*ms);
    touchStroke(p,cx+r*0.6f,cy-r*1.5f,cx-r*0.8f,cy,th,Gold);
    touchStroke(p,cx-r*0.8f,cy,cx+r*0.6f,cy+r*1.5f,th,Gold);
    }

  const int hx = a.x+v.back.w;
  const int hw = a.w-v.back.w-pad;
  while(head.pixelSize()>1 && head.textSize(hw,q.name).h>a.h/3)
    head.shrink();
  const int hh = std::max(head.textSize(hw,q.name).h,v.back.h);
  head.drawText(p,hx,a.y+(hh-head.textSize(hw,q.name).h)/2+head.pixelSize(),hw,0,q.name,Tempest::AlignLeft);
  touchDivider(p,a.x+pad,a.x+a.w-pad,a.y+hh+int(4*ms),ms,Gold,4.f);

  const Tempest::Rect view(a.x,a.y+hh+int(12*ms),a.w,a.h-hh-int(12*ms));
  const int tw = view.w-2*pad;

  // the picture of the bestiary and of a wanted poster is above the text
  const Tempest::Texture2d* pic  = q.image.empty() ? nullptr : Resources::loadTexture(q.image);
  int                       picW = 0, picH = 0;
  if(pic!=nullptr && pic->w()>0 && pic->h()>0) {
    const float k = std::min(float(tw)*0.8f/float(pic->w()),float(view.h)*0.75f/float(pic->h()));
    picW = int(float(pic->w())*k);
    picH = int(float(pic->h())*k);
    }

  int total = pad+(picH>0 ? picH+pad : 0);
  for(auto& e:q.entry)
    total += fnt.textSize(tw,e).h+pad*2;
  touchLog.textMax    = std::max(0,total-view.h);
  touchLog.textScroll = std::clamp(touchLog.textScroll,0.f,float(touchLog.textMax));

  p.setScissor(view.x,view.y,view.w,view.h);
  int y = view.y+pad-int(touchLog.textScroll);
  if(picH>0) {
    if(auto* paper = q.paper.empty() ? nullptr : Resources::loadTexture(q.paper)) {
      p.setBrush(Brush(*paper,Painter::Alpha));
      p.drawRect(view.x+(view.w-picW)/2,y,picW,picH,0,0,paper->w(),paper->h());
      }
    p.setBrush(Brush(*pic,Painter::Alpha));
    p.drawRect(view.x+(view.w-picW)/2,y,picW,picH,0,0,pic->w(),pic->h());
    y += picH+pad;
    }
  for(auto& e:q.entry) {
    fnt.drawText(p,view.x+pad,y+fnt.pixelSize(),tw,0,e,Tempest::AlignLeft);
    y += fnt.textSize(tw,e).h+pad;
    touchBar(p,view.x+pad,y,view.x+view.w-pad,1,Hairline);
    y += pad;
    }
  p.setScissor(0,0,W,H);

  if(touchLog.textMax>0) {
    const int bw = std::max(3,int(3*ms));
    const int th = std::max(bw*4,int(float(view.h)*float(view.h)/float(view.h+touchLog.textMax)));
    const int ty = view.y+int(float(view.h-th)*touchLog.textScroll/float(touchLog.textMax));
    p.setBrush(Brush(Color(0.86f,0.68f,0.30f,0.75f)));
    p.drawRect(view.x+view.w-bw-2,ty,bw,th);
    }
  }

#endif

void GameMenu::paintEvent(PaintEvent &e) {
  const float scale = fontScale();

  Painter p(e);
  p.setScissor(-x(),-y(),owner.w(),owner.h());
#ifdef OPENGOTHIC_TOUCH_UI
  if(saves!=nullptr) {
    saves->paint(p,w(),h());
    return;
    }
  if(optView.host) {
    paintOptionsHost(p);
    return;
    }
  if(embedded) {
    paintPanel(p);
    return;
    }
  if(touch.log) {
    paintTouchLog(p);
    return;
    }
  if(touch.list) {
    paintTouch(p);
    return;
    }
#endif

  if(back) {
    p.setBrush(*back);
    p.drawRect(0,0,w(),h(),
               0,0,back->w(),back->h());
    }

  for(auto& hItem:hItems)
    drawItem(p,hItem);

  if(menu->flags & zenkit::MenuFlag::SHOW_INFO) {
    if(auto sel=selectedItem()) {
      auto& item = sel->handle;
      if(item->text->size()>0) {
        auto             fnt   = Resources::font(scale);
        std::string_view txt   = item->text[1];
        int              tw    = fnt.textSize(txt).w;

        fnt.drawText(p,(w()-tw)/2,h()-int(7*scale),txt);
        }
      }
    }

  if(owner.hasVersionLine()) {
    auto&       fnt   = Resources::font(scale);
    fnt.drawText(p, w()-fnt.textSize(appBuild).w-int(25*scale), h()-int(25*scale), appBuild);
    }
  }

void GameMenu::drawItem(Painter& p, Item& hItem) {
  if(!hItem.visible || hItem.name.empty())
    return;
  if(isHidden(hItem.handle))
    return;

  auto& item  = hItem.handle;
  auto flags = item->flags;
  getText(hItem,textBuf);

  const auto rect = itemRect(hItem);
  const int x = rect.x, y = rect.y, szX = rect.w, szY = rect.h;

  if(hItem.img && !hItem.img->isEmpty()) {
    p.setBrush(*hItem.img);
    p.drawRect(x,y,szX,szY,
               0,0,hItem.img->w(),hItem.img->h());
    }

  auto fnt = getTextFont(hItem);
  int  tw  = szX;
  int  th  = szY;

  AlignFlag txtAlign=NoAlign;
  if(flags & zenkit::MenuItemFlag::CENTERED) {
    txtAlign = AlignHCenter | AlignVCenter;
    }

  //p.setBrush(Color(1,1,1,1));
  //p.drawRect(x,y,szX,szY);
  {
  int padd = 0;
  if((flags & zenkit::MenuItemFlag::MULTILINE) &&
     std::min(tw,th)>100*2+fnt.pixelSize()) {
    padd = 100; // TODO: find out exact padding formula
    }
  int paddX = padd;
  if(isCardItem(hItem.name) && (flags & zenkit::MenuItemFlag::MULTILINE)) {
    // the frame of the script: the text and its picture are side by side on the page
    paddX = int(float(w()*item->frame_sizex)/scriptDiv);
    padd  = int(float(h()*item->frame_sizey)/scriptDiv);
    }
  auto tRect   = Rect(x+paddX,y+fnt.pixelSize()+padd,
                      tw-2*paddX, th-2*padd);

  if(flags & zenkit::MenuItemFlag::MULTILINE) {
    int lineCnt     = fnt.lineCount(tRect.w,textBuf.data());
    int linesInView = tRect.h/fnt.pixelSize();

    hItem.scroll = std::min(hItem.scroll, std::max(lineCnt-linesInView,0));
    hItem.scroll = std::max(hItem.scroll, 0);
    if(lineCnt>linesInView+hItem.scroll) {
      p.setBrush(*down);
      p.drawRect(x+(tw-down->w())/2, y+th-padd,
                 down->w(), down->h());
      }
    if(hItem.scroll>0) {
      p.setBrush(*up);
      p.drawRect(x+(tw-up->w())/2, y+padd-up->h(),
                 up->w(), up->h());
      }
    } else {
    tRect.h = std::max(tRect.h, fnt.pixelSize());
    }

  fnt.drawText(p, tRect.x,tRect.y, tRect.w, tRect.h,
               textBuf.data(), txtAlign, hItem.scroll);
  }

  if(item->type==zenkit::MenuItemType::SLIDER && slider!=nullptr) {
    drawSlider(p,hItem,x,y,szX,szY);
    }
  else if(item->type==zenkit::MenuItemType::LISTBOX) {
    if(auto ql = Gothic::inst().questLog()) {
      const int px = int(float(w()*item->frame_sizex)/scriptDiv);
      const int py = int(float(h()*item->frame_sizey)/scriptDiv);

      auto st = toStatus(item->user_string[0]);
      drawQuestList(p, hItem, x+px,y+py, szX-2*px,szY-2*py, *ql,st);

      if(auto* sec = logSection(st); sec!=nullptr && !sec->info.empty()) {
        for(auto& i:hItems)
          if(i.name=="MENU_ITEM_BOUNTYLOG_COMPLETED_INFO" && i.handle!=nullptr) {
            const auto r = itemRect(i);
            auto       f = getTextFont(i);
            f.drawText(p,r.x,r.y+f.pixelSize(),r.w,r.h,sec->info,AlignHCenter);
            }
        }
      }
    }
  else if(item->type==zenkit::MenuItemType::INPUT) {
    string_frm textBuf;
    if(item->on_chg_set_option_section=="KEYS") {
      auto keys = Gothic::settingsGetS(item->on_chg_set_option_section, item->on_chg_set_option);
      if(&hItem!=ctrlInput)
        textBuf = KeyCodec::keysStr(keys); else
        textBuf = "_";
      }
    else {
      auto str = string_frm(item->text[0]);
      if(str.empty() && &hItem!=ctrlInput && saveSlotId(hItem)!=size_t(-1))
        str = "---";
      if(&hItem!=ctrlInput)
        textBuf = std::string_view(str); else
        textBuf = string_frm(str,"_");
      }

    fnt.drawText(p,
                 x,y+fnt.pixelSize(),
                 szX, std::max(szY,fnt.pixelSize()),
                 textBuf,
                 txtAlign);
    }
  }

void GameMenu::drawSlider(Painter& p, Item& it, int x, int y, int sw, int sh) {
  float k = float(sh/2)/float(slider->h());
  int w = int(float(slider->w())*k);
  int h = int(float(slider->h())*k);
  p.setBrush(*slider);

  auto& sec = it.handle->on_chg_set_option_section;
  auto& opt = it.handle->on_chg_set_option;
  if(sec.empty() || opt.empty())
    return;

  float v  = Gothic::settingsGetF(sec, opt);
  int   dx = int(float(sw-w)*std::max(0.f,std::min(v,1.f)));
  p.drawRect(x+dx,y+(sh-h)/2,w,h,
             0,0,p.brush().w(),p.brush().h());
  }

void GameMenu::drawQuestList(Painter& p, Item& it, int x, int y, int w, int h,
                             const QuestLog& log, QuestStat st) {
  std::vector<std::string_view> names;
  if(auto* sec = logSection(st)) {
    for(auto& i:sec->cards)
      names.push_back(i.title);
    } else {
    for(size_t i=0; i<log.questCount(); i++) {
      auto& quest = log.quest(log.questCount()-i-1);
      if(isCompatible(quest,st))
        names.push_back(quest.name);
      }
    }

  int     itY       = y;
  int32_t listId    = -1;
  int32_t listLen   = int32_t(names.size());
  int32_t listBegin = it.scroll;
  int32_t listEnd   = listLen;

  const float scale = fontScale();
  for(auto& name:names) {
    ++listId;
    if(listId<listBegin)
      continue;

    auto ft = Resources::FontType::Normal;
    if(listId==it.value && selectedItem()==&it)
      ft = Resources::FontType::Hi;

    auto& fnt = Resources::font(it.handle->fontname,ft,scale);
    auto sz  = fnt.textSize(w,name);
    if(itY+sz.h>h+y) {
      listEnd = listId;
      break;
      }

    fnt.drawText(p,x,itY+int(fnt.pixelSize()),w,sz.h,name,Tempest::AlignLeft);
    itY+=sz.h;
    }

  if(listBegin>it.value) {
    it.scroll = std::max(it.scroll-1,0);
    update();
    }
  if(listEnd<=it.value) {
    it.scroll = std::min(it.scroll+1,listLen);
    update();
    }

  if(listEnd<listLen && down!=nullptr) {
    p.setBrush(*down);
    p.drawRect(x+w-down->w(),y+h-down->h(),
               down->w(),down->h());
    }
  if(listBegin>0 && up!=nullptr) {
    p.setBrush(*up);
    p.drawRect(x+w-up->w(),y,
               up->w(),up->h());
    }
  }

void GameMenu::resizeEvent(SizeEvent &) {
  onTick();
  }

Rect GameMenu::itemRect(const Item& it) const {
  const auto& item = it.handle;
  const int dimx = item->dim_x!=-1 ? item->dim_x : 8192;
  const int dimy = item->dim_y!=-1 ? item->dim_y : 750;
  return Rect(int(float(w()*item->pos_x)/scriptDiv),int(float(h()*item->pos_y)/scriptDiv),
              int(float(w()*dimx)/scriptDiv),int(float(h()*dimy)/scriptDiv));
  }

GameMenu::Item* GameMenu::touchHitTest(Item& p, Point pos) {
  auto* it = &p;
  while(it!=nullptr) {
    auto rect = itemRect(*it);
    if(rect.contains(pos))
      return it;
    if(it->handle->flags & zenkit::MenuItemFlag::EFFECTS) {
      auto next=selectedNextItem(it);
      if(next!=&p)
        it=next;
      } else {
      it=nullptr;
      }
    }
  return nullptr;
  }

void GameMenu::onBeginTouch(Point pos) {
  touchSlider = nullptr;
  touchActive = false;

  // reverse of draw order
  for(uint32_t i = zenkit::IMenu::item_count; i-- > 0;) {
    if(hItems[i].handle==nullptr)
      continue;
    auto& item = hItems[i].handle;
    if(!isEnabled(item) || isHidden(item))
      continue;
    if(!isSelectable(item))
      continue;
    auto hit = touchHitTest(hItems[i], pos);
    if(hit==nullptr)
      continue;
    setSelection(int(i), -1);
    if(auto s = selectedItem()) {
      updateSavThumb(*s);
      touchActive = true;
      }
    if(hit->handle->type==zenkit::MenuItemType::SLIDER) {
      touchSlider = hit;
      break;
      }
    break;
    }
  }

void GameMenu::onDragTouch(Point pos) {
  if(touchSlider==nullptr)
    return;
  const auto  rect = itemRect(*touchSlider);
  const auto& sec  = touchSlider->handle->on_chg_set_option_section;
  const auto& opt  = touchSlider->handle->on_chg_set_option;
  if(rect.w<=0 || sec.empty() || opt.empty())
    return;

  float value = std::clamp(float(pos.x-rect.x)/float(rect.w),0.f,1.f) * 100.f;
  float stp   = sliderStep(touchSlider->handle) * 100.f;
  if(stp<=1.f)
    stp = 1.f;

  value = std::clamp(std::round(value/stp)*stp,0.f,100.f);

  Gothic::settingsSetF(sec,opt,value/100.f);
  update();
  }

void GameMenu::onEndTouch(bool activate) {
  const bool tap = touchActive && touchSlider==nullptr;
  touchSlider = nullptr;
  touchActive = false;
  if(activate && tap)
    onKeyboard(KeyCodec::ActionGeneric);
  }

void GameMenu::onKeyboard(KeyCodec::Action key) {
#ifdef OPENGOTHIC_TOUCH_UI
  if(saves!=nullptr) {
    if(key==KeyCodec::Forward)
      saves->step(-1);
    else if(key==KeyCodec::Back)
      saves->step(+1);
    else if(key==KeyCodec::ActionGeneric)
      saves->confirm();
    update();
    finishSaves();
    return;
    }
  if(optView.host && !optView.cats.empty()) {
    if(key==KeyCodec::Forward || key==KeyCodec::Back) {
      const int n = int(optView.cats.size());
      optionsSelect((optView.active+(key==KeyCodec::Forward ? n-1 : 1))%n);
      } else
    if(optView.pane!=nullptr) {
      optView.pane->onKeyboard(key);
      }
    update();
    return;
    }
#endif
  auto sel = selectedItem();
  if(sel!=nullptr && isHorSelectable(sel->handle)) {
    if(key==KeyCodec::Left)
      key = KeyCodec::Forward;
    else if(key==KeyCodec::Right)
      key = KeyCodec::Back;
    }

  if(key==KeyCodec::Forward || key==KeyCodec::Back) {
    Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_BROWSE"));
    const int dy = (key==KeyCodec::Forward) ? -1 : +1;
    setSelection(int(curItem)+dy, dy);
    if(auto s = selectedItem())
      updateSavThumb(*s);
    update();
    }

  if((key==KeyCodec::Left || key==KeyCodec::Right) && sel!=nullptr) {
    const int dx = (key==KeyCodec::Left) ? -1 : +1;
    exec(*sel,dx,key);
    }

  if(key==KeyCodec::ActionGeneric && sel!=nullptr) {
    Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_SELECT"));
    exec(*sel,0,key);
    }
  if(key==KeyCodec::K_Del && sel!=nullptr) {
    Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_SELECT"));
    exec(*sel,0,key);
    }
  }

void GameMenu::onTick() {
  update();

#ifdef OPENGOTHIC_TOUCH_UI
  if(embedded)
    return;   // the panel of the options sets the place of it
  if(optView.host) {
    resize(owner.size());
    setPosition(0,0);
    optionsUpdate();
    return;
    }
  if(touch.list || touch.log || saves!=nullptr) {
    resize(owner.size());
    setPosition(0,0);
    return;
    }

  {
    const auto orig = originalSize();
    if(orig.w>0 && orig.h>0) {
      touchK = std::min(0.96f*float(owner.w())/float(orig.w),0.96f*float(owner.h())/float(orig.h));
      resize(int(float(orig.w)*touchK),int(float(orig.h)*touchK));
      setPosition((owner.w()-w())/2,(owner.h()-h())/2);
      return;
      }
  }
#endif
  const float scale = Gothic::interfaceScale(this);
  const float fx    = 640.0f * scale;
  const float fy    = 480.0f * scale;

  const float wx = float(owner.w());
  const float wy = float(owner.h());

  Size size = {0, 0};
  if(menu->flags & zenkit::MenuFlag::DONT_SCALE_DIMENSION) {
    size = {int(float(menu->dim_x)*fx/scriptDiv),int(float(menu->dim_y)*fy/scriptDiv)};
    } else {
    size = {int(float(menu->dim_x)*wx/scriptDiv),int(float(menu->dim_y)*wy/scriptDiv)};
    }
  resize(size);

  if(menu->flags & zenkit::MenuFlag::ALIGN_CENTER) {
    setPosition((owner.w()-w())/2, (owner.h()-h())/2);
    } else {
    setPosition(int(float(menu->pos_x)/scriptDiv*fx), int(float(menu->pos_y)/scriptDiv*fy));
    }
  }

void GameMenu::processMusicTheme() {
  // CoM leaves C_MENU.MUSICTHEME empty: KmLib normally starts its menu
  // recording outside the script theme system. Select it explicitly here.
  const auto& music = Gothic::musicDef();
  if(!Gothic::inst().isInGame() && music.hasRecordedMusic()) {
    if(auto theme = music["SYS_MENU"]) {
      GameMusic::inst().clearTrackOverride();
      GameMusic::inst().setMusic(*theme,GameMusic::mkTags(GameMusic::Std,GameMusic::Day));
      }
    return;
    }
  if(menu->music_theme=="SYS_MENU")
    GameMusic::inst().clearTrackOverride();
  if(auto theme = music[menu->music_theme])
    GameMusic::inst().setMusic(*theme,GameMusic::mkTags(GameMusic::Std,GameMusic::Day));
  }

GameMenu::Item *GameMenu::selectedItem() {
  if(curItem<zenkit::IMenu::item_count)
    return &hItems[curItem];
  return nullptr;
  }

GameMenu::Item* GameMenu::selectedNextItem(Item *it) {
  uint32_t cur=curItem+1;
  for(uint32_t i=0;i<zenkit::IMenu::item_count;++i)
    if(&hItems[i]==it) {
      cur=i+1;
      break;
      }

  for(int i=0;i<zenkit::IMenu::item_count;++i,cur++) {
    cur%=zenkit::IMenu::item_count;

    auto& it=hItems[cur].handle;
    if(isEnabled(it))
      return &hItems[cur];
    }
  return nullptr;
  }

GameMenu::Item* GameMenu::selectedContentItem(Item *it) {
  uint32_t cur=curItem+1;
  for(uint32_t i=0;i<zenkit::IMenu::item_count;++i)
    if(&hItems[i]==it) {
      cur=i+1;
      break;
      }

  for(int i=0;i<zenkit::IMenu::item_count;++i,cur++) {
    cur%=zenkit::IMenu::item_count;

    auto& it=hItems[cur].handle;
    if(isEnabled(it) && it->type==zenkit::MenuItemType::TEXT)
      return &hItems[cur];
    }
  return nullptr;
  }

void GameMenu::setSelection(int desired, int seek) {
  uint32_t cur=uint32_t(desired);
  for(int i=0; i<zenkit::IMenu::item_count; ++i,cur+=uint32_t(seek)) {
    cur%=zenkit::IMenu::item_count;

    auto& it=hItems[cur].handle;
    if(isSelectable(it) && isEnabled(it)){
      curItem=cur;
      for(size_t i=0;i<zenkit::IMenuItem::select_action_count;++i)
        if(it->on_sel_action[i]==int(zenkit::MenuItemSelectAction::EXECUTE_COMMANDS))
          execCommands(it->on_sel_action_s[i],false,KeyCodec::Idle);
      return;
      }
    }
  curItem=uint32_t(-1);
  }

void GameMenu::getText(const Item& it, std::vector<char> &out) {
  if(out.size()==0)
    out.resize(1);
  out[0]='\0';

  const auto& src = it.handle->text[0];
  if(it.handle->type==zenkit::MenuItemType::TEXT) {
    size_t size = src.size();
    out.resize(size+1);
    std::memcpy(out.data(),src.c_str(),size+1);
    return;
    }

  if(it.handle->type==zenkit::MenuItemType::CHOICEBOX) {
    strEnum(src,it.value,out);
    return;
    }
  }

float GameMenu::fontScale() const {
  return Gothic::interfaceScale(this)*touchK;
  }

/// Size of the menu as the original interface shows it
Tempest::Size GameMenu::originalSize() const {
  const float scale = Gothic::interfaceScale(this);
  const float fx    = 640.0f * scale;
  const float fy    = 480.0f * scale;
  const float wx    = float(owner.w());
  const float wy    = float(owner.h());
  if(menu->flags & zenkit::MenuFlag::DONT_SCALE_DIMENSION)
    return {int(float(menu->dim_x)*fx/scriptDiv),int(float(menu->dim_y)*fy/scriptDiv)};
  return {int(float(menu->dim_x)*wx/scriptDiv),int(float(menu->dim_y)*wy/scriptDiv)};
  }

const GthFont& GameMenu::getTextFont(const GameMenu::Item &it) {
  const float scale = fontScale();
  GthFont ret;
  if(!isEnabled(it.handle) || (it.handle!=nullptr && (it.handle->flags & zenkit::MenuItemFlag::DISABLED)))
    return Resources::font(it.handle->fontname, Resources::FontType::Disabled, scale);
  if(&it==selectedItem())
    return Resources::font(it.handle->fontname, Resources::FontType::Hi, scale);
  return Resources::font(it.handle->fontname, Resources::FontType::Normal, scale);
  }

bool GameMenu::isSelectable(const std::shared_ptr<zenkit::IMenuItem>& item) {
  return item != nullptr && (item->flags & zenkit::MenuItemFlag::SELECTABLE) && !isHidden(item);
  }

bool GameMenu::isHorSelectable(const std::shared_ptr<zenkit::IMenuItem>& item) {
  return item != nullptr && (item->flags & zenkit::MenuItemFlag::HOR_SELECTABLE) && !isHidden(item);
  }

bool GameMenu::isEnabled(const std::shared_ptr<zenkit::IMenuItem>& item) {
  if(item==nullptr)
    return false;
  if((item->flags & zenkit::MenuItemFlag::ONLY_INGAME) && !Gothic::inst().isInGameAndAlive())
    return false;
  if((item->flags & zenkit::MenuItemFlag::ONLY_OUTGAME) && Gothic::inst().isInGameAndAlive())
    return false;
  return true;
  }

bool GameMenu::isHidden(const std::shared_ptr<zenkit::IMenuItem>& item) {
  if(item==nullptr)
    return false;
  if(item->hide_if_option_set.empty())
    return false;

  auto opt = Gothic::inst().settingsGetI(item->hide_if_option_section_set,
                                         item->hide_if_option_set);
  return opt==item->hide_on_value;
  }

float GameMenu::sliderStep(const std::shared_ptr<zenkit::IMenuItem>& item) {
  if(item==nullptr || item->type!=zenkit::MenuItemType::SLIDER)
    return 0;
  float v = item->user_float[0];
  if(v==0.f)
    return 0.03f; // error?
  return 1.f/v;
  }

void GameMenu::exec(Item &p, int slideDx, KeyCodec::Action hint) {
  auto* it = &p;
  while(it!=nullptr) {
    if(it==&p)
      execSingle(*it,slideDx,hint); else
      execChgOption(*it,slideDx);
    if(it->handle->flags & zenkit::MenuItemFlag::EFFECTS) {
      auto next=selectedNextItem(it);
      if(next!=&p)
        it=next;
      } else {
      it=nullptr;
      }
    }

#ifdef OPENGOTHIC_TOUCH_UI
  if(embedded) {
    closeFlag = false;
    exitFlag  = false;
    return;
    }
#endif
  if(closeFlag)
    owner.closeAll();
  else if(exitFlag)
    owner.popMenu();
  }

void GameMenu::execSingle(Item &it, int slideDx, KeyCodec::Action hint) {
  auto& item          = it.handle;
  auto& onSelAction   = item->on_sel_action;
  auto& onSelAction_S = item->on_sel_action_s;
  auto& onEventAction = item->on_event_action;

  if(item->type==zenkit::MenuItemType::INPUT && slideDx==0) {
    ctrlInput = &it;
    if(item->on_chg_set_option.empty()) {
      SavNameDialog dlg{item->text[0]};
      if(it.savHdr.version==0)
        dlg.text = "";
      dlg.resize(owner.size());
      dlg.exec();
      ctrlInput = nullptr;
      if(!dlg.accepted)
        return;
      }
    else if(hint==KeyCodec::K_Del) {
      keyCodec.clear(item->on_chg_set_option_section, item->on_chg_set_option);
      updateItem(it);
      ctrlInput = nullptr;
      return; //HACK: there is a SEL_ACTION_BACK token in same item
      }
    else {
      KeyEditDialog dlg;
      dlg.resize(owner.size());
      dlg.exec();
      ctrlInput = nullptr;

      if(dlg.key==Event::K_ESCAPE && dlg.mkey==Event::ButtonNone)
        return;
      int32_t next = 0;
      if(dlg.key==Event::K_ESCAPE)
        next = KeyCodec::keyToCode(dlg.mkey); else
        next = KeyCodec::keyToCode(dlg.key);
      keyCodec.set(item->on_chg_set_option_section, item->on_chg_set_option, next);
      updateItem(it);
      return; //HACK: there is a SEL_ACTION_BACK token in same item
      }
    }

  for(size_t i=0; i<zenkit::IMenuItem::select_action_count; ++i) {
    auto action = zenkit::MenuItemSelectAction(onSelAction[i]);
    switch(action) {
      case zenkit::MenuItemSelectAction::UNKNOWN:
        break;
      case zenkit::MenuItemSelectAction::BACK:
        Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_ESC"));
        exitFlag = true;
        break;
      case zenkit::MenuItemSelectAction::START_MENU:
        // KmLib of CoM: the level "own" of the hardcore mode goes to the pages of its settings, the other ones start the game
        if(i==0 && it.name=="MENUITEM_HARDCORE_LEVEL_START") {
          const bool own = Gothic::settingsGetI("HARDCORE","Hardcore_Difficulty")==3;
          onSelAction_S[0] = onSelAction_S[own ? 1 : 2];
          }
        if(auto file = Credits::fileOfMenu(*vm,onSelAction_S[i]); !file.empty()) {
          Gothic::inst().onVideo(file);
          break;
          }
        if(vm->find_symbol_by_name(onSelAction_S[i]) != nullptr)
          owner.pushMenu(new GameMenu(owner,keyCodec,*vm,onSelAction_S[i],keyClose()));
        break;
      case zenkit::MenuItemSelectAction::START_ITEM:
        break;
      case zenkit::MenuItemSelectAction::CLOSE:
        Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx("MENU_ESC"));

        if(onSelAction_S[i]=="NEW_GAME") {
          Gothic::inst().onStartGame(Gothic::inst().defaultWorld());
          }
        else if(onSelAction_S[i]=="LEAVE_GAME") {
          Log::i("Exiting, by item action (`LEAVE_GAME`)");
          Tempest::SystemApi::exit();
          }
        else if(onSelAction_S[i]=="SAVEGAME_SAVE") {
          execSaveGame(it);
          }
        else if(onSelAction_S[i]=="SAVEGAME_LOAD"){
          if (!execLoadGame(it)){
            break;
          }
        }
        closeFlag = true;
        break;
      case zenkit::MenuItemSelectAction::CON_COMMANDS:
        // TODO: inline marvin commands
        break;
      case zenkit::MenuItemSelectAction::PLAY_SOUND:
        Gothic::inst().emitGlobalSound(Gothic::inst().loadSoundFx(onSelAction_S[i]));
        break;
      case zenkit::MenuItemSelectAction::EXECUTE_COMMANDS:
        execCommands(onSelAction_S[i],true,hint);
        break;
      }
    }

  if(onEventAction[int(zenkit::MenuItemSelectEvent::EXECUTE)]>0){
    auto* sym = vm->find_symbol_by_index(uint32_t(onEventAction[int(zenkit::MenuItemSelectEvent::EXECUTE)]));
    if (sym != nullptr)
      vm->call_function(sym);
    }

  execChgOption(it,slideDx);
  }

void GameMenu::execChgOption(Item &item, int slideDx) {
  auto& sec = item.handle->on_chg_set_option_section;
  auto& opt = item.handle->on_chg_set_option;
  if(sec.empty() || opt.empty())
    return;

  if(item.handle->type==zenkit::MenuItemType::SLIDER && slideDx!=0) {
    updateItem(item);
    float v = Gothic::settingsGetF(sec, opt);
    float s = sliderStep(item.handle);
    v  = std::max(0.f,std::min(v+float(slideDx)*s,1.f));
    Gothic::settingsSetF(sec, opt, v);
    }
  if(item.handle->type==zenkit::MenuItemType::CHOICEBOX) {
    updateItem(item);
    const int cnt = int(strEnumSize(item.handle->text[0]));
#if defined(__MOBILE_PLATFORM__)
    if(slideDx==0 && cnt>0)
      item.value = (item.value+1)%cnt; else
      item.value += slideDx;
#else
    if(slideDx==0 && cnt==2)
      slideDx = 1;
    item.value += slideDx;
#endif
    if(cnt>0)
      item.value = std::clamp(item.value,0,cnt-1);  else
      item.value = 0;
    Gothic::settingsSetI(sec, opt, item.value);
    }
  }

void GameMenu::execSaveGame(const GameMenu::Item& item) {
  const size_t id = saveSlotId(item);
  if(id==size_t(-1))
    return;

  const std::string fname = Gothic::inst().saveFileName(id);
  Gothic::inst().save(fname,item.handle->text[0]);
  }

bool GameMenu::execLoadGame(const GameMenu::Item &item) {
  if(auto* w = Gothic::inst().world(); w!=nullptr && w->script().dmaLoadDisabled())
    return false;
  const size_t id = saveSlotId(item);
  if(id==size_t(-1))
    return false;

  const std::string fname = Gothic::inst().saveFileName(id);
  if(!FileUtil::exists(TextCodec::toUtf16(fname.c_str())))
    return false;
  Gothic::inst().load(fname);
  return true;
  }

void GameMenu::execCommands(std::string str, bool isClick, KeyCodec::Action hint) {
  if(str.find("EFFECTS ")==0) {
    // menu log
    const char* arg0 = str.data()+std::strlen("EFFECTS ");
    for(uint32_t id=0; id<zenkit::IMenu::item_count; ++id) {
      auto& i = hItems[id];
      if(i.handle != nullptr && i.handle->type==zenkit::MenuItemType::LISTBOX) {
        i.visible = (i.name==arg0);
        if(i.visible && isClick) {
          const uint32_t prev = curItem;
          curItem = id;
          ListViewDialog dlg(*this,i);
          if(dlg.numQuests()==0) {
            curItem = prev;
            return;
            }
          dlg.resize(owner.size());
          dlg.exec();
          curItem = prev;
          }
        }
      }
    }

  if(!isClick)
    return;
  if(str.find("RUN ")==0) {
    const char* what = str.data()+4;
    while(*what==' ')
      ++what;
    for(auto& i:hItems)
      if(i.name==what)
        execSingle(i,0,hint);
    }
  if(str=="SETDEFAULT") {
    setDefaultKeys("KEYSDEFAULT0");
    }
  if(str=="SETALTERNATIVE") {
    setDefaultKeys("KEYSDEFAULT1");
    }
  }

void GameMenu::updateItem(GameMenu::Item &item) {
  auto& it   = item.handle;
  item.value = Gothic::settingsGetI(it->on_chg_set_option_section, it->on_chg_set_option);
  updateSavTitle(item);
  }

void GameMenu::updateSavTitle(GameMenu::Item& sel) {
  if(sel.handle->on_sel_action_s[0]!="SAVEGAME_LOAD" &&
     sel.handle->on_sel_action_s[1]!="SAVEGAME_SAVE")
    return;
  const size_t id = saveSlotId(sel);
  if(id==size_t(-1))
    return;

  const std::string fnameStr = Gothic::inst().saveFileName(id);
  const char*       fname    = fnameStr.c_str();

  if(!FileUtil::exists(TextCodec::toUtf16(fname))) {
    sel.handle->text[0] = "---";
    return;
    }

  SaveGameHeader hdr;
  try {
    RFile     fin(fname);
    Serialize reader(fin);
    reader.setEntry("header");
    reader.read(hdr);
    if(id!=0 || sel.handle->text[0].empty())
      sel.handle->text[0] = hdr.name;
    sel.savHdr = std::move(hdr);

    if(reader.setEntry("priview.png"))
      reader.read(sel.savPriview); // legacy
    else if(reader.setEntry("preview.png"))
      reader.read(sel.savPriview);
    else if(reader.setEntry("preview.jpg"))
      reader.read(sel.savPriview);
    }
  catch(std::bad_alloc&) {
    return;
    }
  catch(std::system_error& e) {
    Log::d(e.what());
    return;
    }
  catch(std::runtime_error&) {
    return;
    }
  }

void GameMenu::updateSavThumb(GameMenu::Item &sel) {
  if(sel.handle->on_sel_action_s[0]!="SAVEGAME_LOAD" &&
     sel.handle->on_sel_action_s[1]!="SAVEGAME_SAVE")
    return;

  if(!implUpdateSavThumb(sel)) {
    set("MENUITEM_LOADSAVE_THUMBPIC",static_cast<Texture2d*>(nullptr));
    set("MENUITEM_LOADSAVE_LEVELNAME_VALUE","");
    set("MENUITEM_LOADSAVE_DATETIME_VALUE", "");
    set("MENUITEM_LOADSAVE_GAMETIME_VALUE", "");
    set("MENUITEM_LOADSAVE_PLAYTIME_VALUE", "");
    }
  }

void GameMenu::updateVideo() {
  set("MENUITEM_VID_DEVICE_CHOICE",     Resources::renderer());
  set("MENUITEM_VID_RESOLUTION_CHOICE", "full|upscale(75%)|upscale(half)");
  }

void GameMenu::setDefaultKeys(std::string_view preset) {
  keyCodec.setDefaultKeys(preset);
  }

bool GameMenu::implUpdateSavThumb(GameMenu::Item& sel) {
  const size_t id = saveSlotId(sel);
  if(id==size_t(-1))
    return false;

  const std::string fnameStr = Gothic::inst().saveFileName(id);
  const char*       fname    = fnameStr.c_str();

  if(!FileUtil::exists(TextCodec::toUtf16(fname)))
    return false;

  const SaveGameHeader& hdr = sel.savHdr;
  char form[64]={};
  Resources::device().waitIdle();
  savThumb = Resources::loadTexturePm(sel.savPriview);

  set("MENUITEM_LOADSAVE_THUMBPIC",       &savThumb);
  set("MENUITEM_LOADSAVE_LEVELNAME_VALUE",hdr.world);

  std::snprintf(form,sizeof(form),"%d.%d.%d - %d:%02d",int(hdr.pcTime.tm_mday),int(hdr.pcTime.tm_mon+1),int(1900+hdr.pcTime.tm_year), int(hdr.pcTime.tm_hour),int(hdr.pcTime.tm_min));
  set("MENUITEM_LOADSAVE_DATETIME_VALUE", form);

  std::snprintf(form,sizeof(form),"%d - %d:%02d",int(hdr.wrldTime.day()),int(hdr.wrldTime.hour()),int(hdr.wrldTime.minute()));
  set("MENUITEM_LOADSAVE_GAMETIME_VALUE", form);

  auto mins = hdr.playTime/(60*1000);
  std::snprintf(form,sizeof(form),"%dh %dmin",int(mins/60),int(mins%60));
  set("MENUITEM_LOADSAVE_PLAYTIME_VALUE", form);
  return true;
  }

size_t GameMenu::saveSlotId(const GameMenu::Item &sel) {
  const char* prefix[2] = {"MENUITEM_LOAD_SLOT", "MENUITEM_SAVE_SLOT"};
  for(auto p:prefix) {
    if(sel.name.find(p)==0){
      size_t off=std::strlen(p);
      size_t id=0;
      for(size_t i=off;i<sel.name.size();++i){
        if('0'<=sel.name[i] && sel.name[i]<='9') {
          id=id*10+size_t(sel.name[i]-'0');
          } else {
          return size_t(-1);
          }
        }
      return id;
      }
    }
  return size_t(-1);
  }

std::string_view GameMenu::strEnum(std::string_view en, int id, std::vector<char> &out) {
  int num=0;

  size_t i=0;
  for(size_t r=0; r<en.size(); ++r)
    if(en[r]=='#'){
      i=r+1;
      break;
      }

  for(;i<en.size();++i){
    size_t b=i;
    for(size_t r=i; r<en.size(); ++r,++i)
      if(en[r]=='|')
        break;

    if(id==num) {
      size_t sz=i-b;
      out.resize(sz+1);
      std::memcpy(&out[0],&en[b],sz);
      out[sz]='\0';
      return out.data();
      }
    ++num;
    }

  for(size_t i=0; i<en.size(); ++i){
    if(en[i]=='#' || en[i]=='|'){
      out.resize(i+1);
      std::memcpy(&out[0],en.data(),i);
      out[i]='\0';
      return out.data();
      }
    }

  return "";
  }

size_t GameMenu::strEnumSize(std::string_view en) {
  if(en.empty())
    return 0;
  size_t cnt = 0;
  for(size_t i=0; i<en.size(); ++i) {
    if(en[i]=='#' || en[i]=='|') {
      cnt += en[i]=='|' ? 2 : 1;
      i++;
      for(;i<en.size();++i) {
        if(en[i]=='|')
          cnt++;
        }
      }
    }
  return cnt;
  }

void GameMenu::set(std::string_view item, const Texture2d *value) {
  for(auto& i:hItems)
    if(i.name==item) {
      i.img = value;
      return;
      }
  }

void GameMenu::set(std::string_view item, const uint32_t value) {
  set(item,string_frm(value));
  }

void GameMenu::set(std::string_view item, const int32_t value) {
  set(item,string_frm(value));
  }

void GameMenu::set(std::string_view item, const int32_t value, const int32_t max) {
  set(item,string_frm(value,"/",max));
  }

void GameMenu::set(std::string_view item, std::string_view value) {
  for(auto& i:hItems)
    if(i.name==item) {
      i.handle->text[0] = value;
      return;
      }
  }

void GameMenu::updateValues() {
  gtime time;
  if(auto w = Gothic::inst().world())
    time = w->time();

  set("MENU_ITEM_PLAYERGUILD","Debugger");
  set("MENU_ITEM_LEVEL","0");
  set("MENUITEM_AUDIO_PROVIDER_CHOICE", "OpenGothic|GothicKit (Experimental)");
  for(auto& i:hItems) {
    if(i.name=="MENU_ITEM_CONTENT_VIEWER") {
      i.visible=false;
      }
    if(i.name=="MENU_ITEM_DAY") {
      i.handle->text[0] = std::to_string(time.day());
      }
    if(i.name=="MENU_ITEM_TIME") {
      char form[64]={};
      std::snprintf(form,sizeof(form),"%d:%02d",int(time.hour()),int(time.minute()));
      i.handle->text[0] = form;
      }
    }

  if(auto s = selectedItem())
    updateSavThumb(*s);

  updateVideo();
  }

void GameMenu::setPlayer(const Npc &pl) {
  auto world = Gothic::inst().world();
  if(world==nullptr)
    return;

  auto& sc    = world->script();
  auto* gilds = sc.findSymbol("TXT_GUILDS");
  auto* tal   = sc.findSymbol("TXT_TALENTS");
  auto* talV  = sc.findSymbol("TXT_TALENTS_SKILLS");

  if(gilds==nullptr || tal==nullptr || talV==nullptr) {
    return;
    }

  set("MENU_ITEM_PLAYERGUILD", gilds->get_string(uint16_t(pl.guild())));

  set("MENU_ITEM_LEVEL",       pl.level());
  set("MENU_ITEM_EXP",         pl.experience());
  set("MENU_ITEM_LEVEL_NEXT",  pl.experienceNext());
  set("MENU_ITEM_LEARN",       pl.learningPoints());

  set("MENU_ITEM_ATTRIBUTE_1", pl.attribute(ATR_STRENGTH));
  set("MENU_ITEM_ATTRIBUTE_2", pl.attribute(ATR_DEXTERITY));
  set("MENU_ITEM_ATTRIBUTE_3", pl.attribute(ATR_MANA),      pl.attribute(ATR_MANAMAX));
  set("MENU_ITEM_ATTRIBUTE_4", pl.attribute(ATR_HITPOINTS), pl.attribute(ATR_HITPOINTSMAX));

  set("MENU_ITEM_ARMOR_11",    pl.protection(PROT_EDGE));
  set("MENU_ITEM_ARMOR_1",     pl.protection(PROT_BLUNT));
  set("MENU_ITEM_ARMOR_2",     pl.protection(PROT_POINT)); // not sure about it
  set("MENU_ITEM_ARMOR_3",     pl.protection(PROT_FIRE));
  set("MENU_ITEM_ARMOR_4",     pl.protection(PROT_MAGIC));

  const bool g2        = Gothic::inst().version().game==2;
  const int  talentMax = g2 ? TALENT_MAX_G2 : TALENT_MAX_G1;
  for(uint16_t i=0; i<talentMax; ++i) {
    auto& str = tal->get_string(i);
    if(str.empty())
      continue;

    const int sk  = pl.talentSkill(Talent(i));
    const int val = g2 ? pl.hitChance(Talent(i)) : pl.talentValue(Talent(i));

    set(string_frm("MENU_ITEM_TALENT_",i,"_TITLE"), str);
    set(string_frm("MENU_ITEM_TALENT_",i,"_SKILL"), strEnum(talV->get_string(i),sk,textBuf));
    set(string_frm("MENU_ITEM_TALENT_",i),          string_frm(val,"%"));
    }

  if(statusMenu) {
    // the mods of Ikarus and LeGo add to the status screen (CoM: the base values, the experience, the armor)
    sc.dmaStatusScreen(true);
    for(auto& t:sc.dmaTakeMenuTexts())
      set(t.first,t.second);
    }
  }
