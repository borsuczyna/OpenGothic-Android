#pragma once

#include <Tempest/Painter>

/// Screen-resolution type for the touch journal and spoken dialogue.
class ReadingFont {
  public:
    explicit ReadingFont(float pixels, Tempest::Color tint = Tempest::Color(1.f));
    int pixelSize() const { return height; }
    void shrink();
    Tempest::Size textSize(int width, std::string_view text) const;
    void drawText(Tempest::Painter& p,int x,int baseline,int width,int maxHeight,
                  std::string_view text,Tempest::AlignFlag align) const;
  private:
    Tempest::Size layout(Tempest::Painter* p,int x,int y,int width,int maxHeight,
                         std::string_view text,Tempest::AlignFlag align) const;
    Tempest::Font font;
    Tempest::Color color;
    int height;
  };
