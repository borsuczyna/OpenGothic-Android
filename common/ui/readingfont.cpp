#include "readingfont.h"

#include "resources.h"
#include "gothic.h"
#include "scripting/modutil.h"

#include <algorithm>
#include <cmath>

using namespace Tempest;

ReadingFont::ReadingFont(float pixels,Color tint)
  :font(Resources::font(1.f).tinted(tint)),height(std::max(1,int(std::round(pixels)))) {
  font.setPixelSize(height);
  }

void ReadingFont::shrink() {
  height = std::max(1,height-std::max(1,height/10));
  font.setPixelSize(height);
  }

Size ReadingFont::textSize(int width,std::string_view text) const {
  return layout(nullptr,0,0,width,0,text,AlignLeft);
  }

void ReadingFont::drawText(Painter& p,int x,int baseline,int width,int maxHeight,
                           std::string_view text,AlignFlag align) const {
  layout(&p,x,baseline,width,maxHeight,text,align);
  }

Size ReadingFont::layout(Painter* p,int x,int y,int width,int maxHeight,
                         std::string_view text,AlignFlag align) const {
  // Most script strings already contain Gothic glyph indices. Mods may also supply UTF-8.
  std::string converted;
  if(Scripting::isMultibyteUtf8(text)) {
    converted = Scripting::utf8ToGame(text,Gothic::settingsGetI("MOBILE","uiLanguage")==2);
    text = converted;
    }
  auto rest = text;
  Size size;
  width = std::max(1,width);
  while(!rest.empty() && (maxHeight<=0 || size.h+height<=maxHeight)) {
    size_t end = 0, lastSpace = 0;
    int advance = 0, wordEnd = 0;
    while(end<rest.size() && rest[end]!='\n') {
      const auto ch = rest[end];
      const int next = advance+font.advance(uint8_t(ch));
      if(ch==' ' && end>0) {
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
      font.drawText(*p,x+dx,y+size.h,rest.substr(0,end));
      }
    size.w = std::max(size.w,advance);
    size.h += height;
    rest.remove_prefix(end);
    while(!rest.empty() && rest.front()==' ')
      rest.remove_prefix(1);
    if(!rest.empty() && rest.front()=='\n')
      rest.remove_prefix(1);
    }
  return size;
  }
