#include "credits.h"

#include <Tempest/Log>

#include <zenkit/DaedalusVm.hh>
#include <zenkit/addon/daedalus.hh>

#include <algorithm>
#include <cctype>
#include <cstdlib>

#include "gamemusic.h"
#include "gothic.h"
#include "game/definitions/musicdefinitions.h"
#include "resources.h"
#include "scripting/modutil.h"
#include "utils/gthfont.h"

using namespace Tempest;

static constexpr uint64_t CardTime     = 5000;   // a slide that stands
static constexpr uint64_t TimeOfScreen = 11000;  // the text goes from the bottom of the screen to its top

static std::string upper(std::string_view s) {
  std::string r(s);
  for(auto& c:r)
    c = char(std::toupper(static_cast<unsigned char>(c)));
  return r;
  }

bool Credits::isCreditsFile(std::string_view name) {
  return upper(name).ends_with(".STXT");
  }

std::string Credits::fileOfMenu(zenkit::DaedalusVm& vm, std::string_view menu) {
  auto* sym = vm.find_symbol_by_name(menu);
  if(sym==nullptr || sym->type()!=zenkit::DaedalusDataType::INSTANCE)
    return "";
  const auto m = vm.init_instance<zenkit::IMenu>(sym);
  if(m==nullptr || !isCreditsFile(m->back_world))
    return "";
  return m->back_world;
  }

Credits::Credits(std::string_view text) {
  parse(text);
  }

void Credits::parse(std::string_view src) {
  struct State {
    std::string font;
    Color       color   = Color(1.f);
    AlignFlag   align   = AlignHCenter;
    int         columns = 1;
    };
  State              st;
  std::vector<State> stk;
  int                column = 0;
  if(Resources::hasFile("FONT_CREDITS_DEFAULT.FNT"))
    st.font = "FONT_CREDITS_DEFAULT.TGA";

  auto add = [&](Kind kind, std::string_view text, int value) {
    Entry e;
    e.kind    = kind;
    e.text    = text;
    e.font    = st.font;
    e.color   = st.color;
    e.align   = st.align;
    e.columns = st.columns;
    e.value   = value;
    if(kind==Text && st.columns>1) {
      e.column = column;
      column   = (column+1)%st.columns;
      } else {
      column = 0;
      }
    entries.push_back(std::move(e));
    };

  if(src.starts_with("\xEF\xBB\xBF"))
    src.remove_prefix(3);
  bool blank = true;     // the empty lines at the start do not count
  while(!src.empty()) {
    const size_t      nl   = src.find('\n');
    std::string_view  line = src.substr(0,nl);
    src.remove_prefix(nl==std::string_view::npos ? src.size() : nl+1);
    if(!line.empty() && line.back()=='\r')
      line.remove_suffix(1);
    if(line.starts_with("/*"))
      continue;

    std::string text;
    bool        tags  = false;
    // the font and the color of a line are the ones of its text: they are often closed in the same line
    State       lineSt = st;
    for(size_t i=0; i<line.size(); ) {
      if(line[i]!='[') {
        if(text.empty())
          lineSt = st;
        text += line[i++];
        continue;
        }
      const size_t end = line.find(']',i);
      if(end==std::string_view::npos) {
        text += line[i++];
        continue;
        }
      const auto tag = line.substr(i+1,end-i-1);
      i    = end+1;
      tags = true;
      if(tag.ends_with('\\')) {
        const auto name = upper(tag.substr(0,tag.size()-1));
        if(name=="CARD") {
          if(!text.empty()) {
            std::swap(lineSt,st);
            add(Text,Scripting::utf8ToGame(text),0);
            std::swap(lineSt,st);
            text.clear();
            }
          add(CardEnd,"",0);
          }
        else if(!stk.empty() && name!="MUSIC") {
          st = stk.back();
          stk.pop_back();
          }
        continue;
        }
      const size_t eq    = tag.find('=');
      const auto   name  = upper(tag.substr(0,eq));
      const auto   value = eq==std::string_view::npos ? std::string() : std::string(tag.substr(eq+1));
      if(name=="FORMAT" || name=="FONT" || name=="COLOR" || name=="COLUMNS") {
        stk.push_back(st);
        if(name=="FORMAT")
          st.align = upper(value)=="LEFT" ? AlignLeft : (upper(value)=="RIGHT" ? AlignRight : AlignHCenter);
        if(name=="FONT")
          st.font = value;
        if(name=="COLUMNS") {
          st.columns = std::clamp(std::atoi(value.c_str()),1,6);
          column     = 0;
          }
        if(name=="COLOR") {
          const auto c = uint32_t(std::strtoul(value.c_str(),nullptr,16));
          st.color = Color(float((c>>16)&0xFF)/255.f,float((c>>8)&0xFF)/255.f,float(c&0xFF)/255.f,float((c>>24)&0xFF)/255.f);
          }
        }
      else if(name=="CARD")
        add(CardBegin,"",std::atoi(value.c_str()));
      else if(name=="IMAGE")
        add(Image,value,0);
      else if(name=="BACKGROUND")
        add(Background,value,0);
      else if(name=="MUSIC")
        add(Music,value,0);
      else if(name=="TRACK")
        add(Track,value,0);
      else if(name=="SPACE") {
        if(upper(value)=="PAGE")
          add(Page,"",0); else
          add(Space,"",std::atoi(value.c_str()));
        }
      }
    const bool empty = text.find_first_not_of(" \t")==std::string::npos;
    if(empty && (tags || blank))
      continue;
    blank = false;
    std::swap(lineSt,st);
    add(Text,Scripting::utf8ToGame(empty ? std::string() : text),0);
    std::swap(lineSt,st);
    }

  // the cards stand, what is between them moves
  Slide cur;
  auto flush = [&](size_t end) {
    cur.end = end;
    if(cur.end>cur.begin)
      slides.push_back(cur);
    };
  for(size_t i=0; i<entries.size(); ++i) {
    if(entries[i].kind==CardBegin) {
      flush(i);
      cur       = Slide();
      cur.begin = i+1;
      cur.card  = entries[i].value;
      }
    if(entries[i].kind==CardEnd) {
      flush(i);
      cur       = Slide();
      cur.begin = i+1;
      }
    }
  flush(entries.size());
  }

float Credits::scaleOf(int h) const {
  return std::max(0.5f,float(h)/720.f);
  }

int Credits::heightOf(const Entry& e, int w, int h) const {
  const float scale = scaleOf(h);
  switch(e.kind) {
    case Text: {
      auto& fnt = e.font.empty() ? Resources::font(scale) : Resources::font(e.font,Resources::FontType::Normal,scale);
      if(e.text.empty())
        return fnt.pixelSize();
      return std::max(fnt.pixelSize(),fnt.textSize(w/e.columns,e.text).h);
      }
    case Image:
      if(auto* t = Resources::loadUpscaledTexture(e.text,false))
        return int(float(t->h())*std::min(float(h)/720.f,float(w)*0.9f/float(std::max(1,t->w()))));
      return 0;
    case Space:
      return e.value*h/8192;
    case Page:
      return h;
    default:
      return 0;
    }
  }

void Credits::layout(int w, int h) {
  if(lw==w && lh==h)
    return;
  lw = w;
  lh = h;
  const int cw = w*8/10;
  for(auto& s:slides) {
    s.height = 0;
    int  row   = 0;
    bool shown = false;    // empty lines between two cards are not a slide
    for(size_t i=s.begin; i<s.end; ++i)
      shown |= entries[i].kind==Image || entries[i].kind==Page || (entries[i].kind==Text && !entries[i].text.empty());
    if(!shown) {
      s.time = 0;
      continue;
      }
    for(size_t i=s.begin; i<s.end; ++i) {
      auto&     e  = entries[i];
      const int eh = heightOf(e,cw,h);
      if(e.kind==Text && e.columns>1) {
        // a row of columns
        if(e.column==0) {
          s.height += row;
          row = 0;
          }
        row = std::max(row,eh);
        continue;
        }
      s.height += row+eh;
      row = 0;
      }
    s.height += row;
    if(s.card>=0)
      s.time = s.height>0 ? CardTime : 0; else
      s.time = s.height>0 ? uint64_t(s.height+h)*TimeOfScreen/uint64_t(std::max(1,h)) : 0;
    }
  }

void Credits::start(size_t id) {
  for(size_t i=slides[id].begin; i<slides[id].end; ++i) {
    auto& e = entries[i];
    if(e.kind==Background && slides[id].height==0)
      background = e.text;
    if(e.kind==Music) {
      if(auto* theme = Gothic::musicDef()[e.text])
        GameMusic::inst().setMusic(*theme,GameMusic::mkTags(GameMusic::Std,GameMusic::Day)); else
        Log::d("credits: no music theme ",e.text);
      }
    if(e.kind==Track)
      Gothic::inst().emitGlobalSound(e.text);
    }
  }

void Credits::paint(Painter& p, int w, int h, uint64_t time) {
  layout(w,h);

  size_t id = 0;
  while(id<slides.size() && time>=slides[id].time) {
    time -= slides[id].time;
    ++id;
    }
  for(; started<=id && started<slides.size(); ++started)
    start(started);

  p.setBrush(Color(0,0,0,1));
  p.drawRect(0,0,w,h);
  if(id>=slides.size()) {
    finished = true;
    return;
    }

  auto&     s  = slides[id];
  const int cw = w*8/10;
  const int x0 = (w-cw)/2;
  int       y  = s.card>=0 ? s.card*h/8192 : h-int(time*uint64_t(h)/TimeOfScreen);
  if(s.card>=0 && y+s.height>h)
    y = std::max(0,h-s.height);

  // a background begins when its place of the text comes to the bottom of the screen
  int at = y;
  int row = 0;
  for(size_t i=s.begin; i<s.end; ++i) {
    auto& e = entries[i];
    if(e.kind==Background && at<=h)
      background = e.text;
    if(e.kind==Text && e.columns>1) {
      if(e.column==0) {
        at += row;
        row = 0;
        }
      row = std::max(row,heightOf(e,cw,h));
      continue;
      }
    at += row+heightOf(e,cw,h);
    row = 0;
    if(at>h)
      break;
    }
  if(!background.empty() && upper(background)!="CLEAR") {
    if(auto* t = Resources::loadTexture(background)) {
      const float k  = std::max(float(w)/float(std::max(1,t->w())),float(h)/float(std::max(1,t->h())));
      const int   bw = int(float(t->w())*k), bh = int(float(t->h())*k);
      p.setBrush(Brush(*t,Painter::NoBlend));
      p.drawRect((w-bw)/2,(h-bh)/2,bw,bh,0,0,t->w(),t->h());
      p.setBrush(Color(0.f,0.f,0.f,0.55f));   // the text can be read on any picture
      p.drawRect(0,0,w,h);
      }
    }

  const float scale = scaleOf(h);
  row = 0;
  for(size_t i=s.begin; i<s.end && float(y)<float(h)+scale*64.f; ++i) {
    auto&     e  = entries[i];
    const int eh = heightOf(e,cw,h);
    if(e.kind==Text && e.columns>1) {
      if(e.column==0) {
        y  += row;
        row = 0;
        }
      row = std::max(row,eh);
      }
    if(y+eh>0) {
      if(e.kind==Text && !e.text.empty()) {
        auto&     fnt = e.font.empty() ? Resources::font(scale) : Resources::font(e.font,Resources::FontType::Normal,scale);
        const int tw  = cw/e.columns;
        const int tx  = x0+tw*e.column;
        fnt.tinted(Color(0.f,0.f,0.f,0.85f)).drawText(p,tx+1,y+fnt.pixelSize()+1,tw,0,e.text,e.align);
        fnt.tinted(e.color).drawText(p,tx,y+fnt.pixelSize(),tw,0,e.text,e.align);
        }
      if(e.kind==Image)
        if(auto* t = Resources::loadUpscaledTexture(e.text,false)) {
          const int iw = int(float(t->w())*float(eh)/float(std::max(1,t->h())));
          p.setBrush(Brush(*t,Painter::Alpha));
          p.drawRect((w-iw)/2,y,iw,eh,0,0,t->w(),t->h());
          }
      }
    if(!(e.kind==Text && e.columns>1)) {
      y  += row+eh;
      row = 0;
      }
    }
  }
