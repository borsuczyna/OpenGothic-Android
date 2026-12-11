#include "readingfont.h"

#include <Tempest/Application>
#include <Tempest/TextCodec>
#include <algorithm>
#include <cmath>

#include "scripting/modutil.h"
#include "gothic.h"

using namespace Tempest;

ReadingFont::ReadingFont(float pixels,Color tint)
  :font(Application::defaultFont()),color(tint),height(std::max(1,int(std::round(pixels)))) {
  font.setPixelSize(float(height));
  }

void ReadingFont::shrink() {
  height = std::max(1,height-std::max(1,height/10));
  font.setPixelSize(float(height));
  }

Size ReadingFont::textSize(int width,std::string_view text) const {
  return layout(nullptr,0,0,width,0,text,AlignLeft);
  }

void ReadingFont::drawText(Painter& p,int x,int baseline,int width,int maxHeight,
                           std::string_view text,AlignFlag align) const {
  auto oldFont = p.font();
  auto oldBrush = p.brush();
  p.setFont(font);
  p.setBrush(Brush(color));
  layout(&p,x,baseline-height+font.metrics().ascent,width,maxHeight,text,align);
  p.setFont(oldFont);
  p.setBrush(oldBrush);
  }

Size ReadingFont::layout(Painter* p,int x,int y,int width,int maxHeight,
                         std::string_view text,AlignFlag align) const {
  const bool cyrillic = Gothic::settingsGetI("MOBILE","uiLanguage")==2;
  const auto decoded = TextCodec::toUtf16(Scripting::gameToUtf8(text,cyrillic));
  std::u16string_view rest(decoded);
  Size size;
  width = std::max(1,width);
  while(!rest.empty() && (maxHeight<=0 || size.h+height<=maxHeight)) {
    size_t end = 0, lastSpace = 0;
    int advance = 0, wordEnd = 0;
    while(end<rest.size() && rest[end]!=u'\n') {
      const auto ch = rest[end];
      const int next = advance+font.letterGeometry(ch).advance.x;
      if(ch==u' ' && end>0) {
        lastSpace = end;
        wordEnd = advance;
        }
      if(next>width && end>0) {
        if(lastSpace>0) {
          end = lastSpace;
          advance = wordEnd;
          }
        break;
        }
      advance = next;
      ++end;
      }
    if(p!=nullptr) {
      const int dx = (align & AlignHCenter) ? (width-advance)/2 : 0;
      p->drawText(x+dx,y+size.h,rest.substr(0,end));
      }
    size.w = std::max(size.w,advance);
    size.h += height;
    rest.remove_prefix(end);
    while(!rest.empty() && rest.front()==u' ')
      rest.remove_prefix(1);
    if(!rest.empty() && rest.front()==u'\n')
      rest.remove_prefix(1);
    }
  return size;
  }
