#include "documentmenu.h"
#include <Tempest/Log>

#include "world/objects/interactive.h"
#include "world/objects/npc.h"
#include "utils/gthfont.h"
#include "utils/keycodec.h"
#include "gothic.h"

using namespace Tempest;

bool DocumentMenu::shown      = false;
bool DocumentMenu::closeAsked = false;

DocumentMenu::DocumentMenu(const KeyCodec& key)
  :keycodec(key) {
  setFocusPolicy(NoFocus);
  cursor = Resources::loadTexture("U.TGA");
  }

void DocumentMenu::show(const DocumentMenu::Show &doc) {
  if(doc.spriteMap) {
    auto texture = Resources::loadTexture(doc.img);
    if(!texture) {
      Log::e("Missing map texture: ",doc.img);
      return;
      }
    Log::i("Opening sprite map ",doc.img," (",texture->w()," x ",texture->h(),")");
    }
  document = doc;
  active   = true;
  shown    = true;
  closeAsked = false;
  update();
  }

void DocumentMenu::tick(uint64_t /*dt*/) {
  if(closeAsked)
    close();
  closeAsked = false;
  }

void DocumentMenu::closeSpriteMap() {
  if(document.spriteMap)
    close();
  }

void DocumentMenu::close() {
  if(!active)
    return;
  active=false;
  shown =false;

  if(auto pl = Gothic::inst().player())
    pl->setInteraction(nullptr);
  }

void DocumentMenu::keyDownEvent(KeyEvent &e) {
  if(!active){
    e.ignore();
    return;
    }

  if(e.key!=Event::K_ESCAPE && keycodec.tr(e)!=KeyCodec::Inventory){
    e.ignore();
    return;
    }
  close();
  }

void DocumentMenu::keyUpEvent(KeyEvent&) {
  }

void DocumentMenu::paintEvent(PaintEvent &e) {
  if(!active)
    return;

  if(document.spriteMap) {
    auto tex = Resources::loadTexture(document.img);
    if(!tex)
      return;
    const int size = std::min(w(),h());
    const int x = (w()-size)/2, y = (h()-size)/2;
    Painter p(e);
    p.setBrush(*tex);
    p.drawRect(x,y,size,size,0,0,tex->w(),tex->h());
    auto pl = Gothic::inst().player();
    if(document.showPlayer && pl && cursor) {
      const auto pos = pl->position();
      const auto& r = document.wbounds;
      const float u = std::clamp((pos.x-float(r.x))/float(r.w),0.f,1.f);
      const float v = std::clamp((pos.z-float(r.y))/float(r.h),0.f,1.f);
      p.translate(x+int(float(size)*(document.rotateMap ? 1.f-v : u)),
                  y+int(float(size)*(document.rotateMap ? u : v)));
      p.rotate(-pl->rotation()-90+(document.rotateMap ? 90 : 0));
      const int arrow = std::max(12,size/45);
      p.setBrush(*cursor);
      p.drawRect(-arrow/2,-arrow/2,arrow,arrow,0,0,cursor->w(),cursor->h());
      }
    return;
    }

  const float scale = Gothic::interfaceScale(this);
  float mw = 0, mh = 0;
  for(auto& i:document.pages){
    auto back = Resources::loadTexture((i.flg&F_Backgr) ? i.img : document.img);
    if(!back)
      continue;
    mw += float(back->w())*scale;
    mh = std::max(mh,float(back->h())*scale);
    }

  float k  = std::min(1.f,float(800.f+float(document.margins.xMargin()))*scale/std::max(mw,1.f));

  int   x  = (w()-int(k*mw))/2, y = (h()-int(mh))/2;
  auto  pl = Gothic::inst().player();

  Painter p(e);
  for(auto& i:document.pages) {
    const GthFont* fnt = nullptr;
    if(i.flg&F_Font)
      fnt = &Resources::font(i.font, Resources::FontType::Normal, scale); else
      fnt = &Resources::font(document.font, Resources::FontType::Normal, scale);
    if(fnt==nullptr)
      fnt = &Resources::font(scale);
    auto back = Resources::loadTexture((i.flg&F_Backgr) ? i.img : document.img);
    if(!back)
      continue;

    auto mgr = (i.flg&F_Margin) ? i.margins : document.margins;
    mgr.left   = int(float(mgr.left)  *scale);
    mgr.right  = int(float(mgr.right) *scale);
    mgr.top    = int(float(mgr.top)   *scale);
    mgr.bottom = int(float(mgr.bottom)*scale);

    const int w = int(k*scale*float(back->w()));
    const int h = int(  scale*float(back->h()));

    p.setBrush(*back);
    p.drawRect(x,y,w,h,
               0,0,back->w(),back->h());

    p.setBrush(Color(0.04f,0.04f,0.04f,1));

    fnt->drawText(p,x+mgr.left,
                  y+mgr.top+fnt->pixelSize(),
                  w - mgr.xMargin(),
                  h - mgr.yMargin(),
                  i.text, Tempest::AlignLeft);

    if(document.showPlayer && cursor!=nullptr && pl!=nullptr) {
      auto  pos = pl->position();
      float wx  = (pos.x-float(document.wbounds.x))/float(document.wbounds.w);
      float wy  = (pos.z-float(document.wbounds.y))/float(document.wbounds.h);

      p.setBrush(*cursor);
      int cx = x+int(wx*float(w));
      int cy = y+int(wy*float(h));

      p.pushState();
      p.translate(cx,cy);
      p.rotate(-pl->rotation()-90);
      p.drawRect(-cursor->w()/2,-cursor->h()/2, cursor->w(),cursor->h());
      p.popState();
      }
    x+=w;
    }
  }
