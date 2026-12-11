#pragma once

#include <Tempest/Pixmap>
#include <zenkit/Font.hh>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <vector>

namespace FontArtwork {

using RGB = std::array<float,3>;


// Interpolating cubic keeps the source coverage at each texel center.
struct Kernel {
  int base;
  std::array<float,4> weight;

  explicit Kernel(float x) : base(int(std::floor(x))-1) {
    const float t = x-std::floor(x), t2 = t*t, t3 = t2*t;
    weight = {-0.5f*t+t2-0.5f*t3,1.f-2.5f*t2+1.5f*t3,
              0.5f*t+2.f*t2-1.5f*t3,-0.5f*t2+0.5f*t3};
    }
  };

inline void rasterGlyph(const Tempest::Pixmap& source,Tempest::Pixmap& atlas,
                        int left,int top,int w,int h,uint32_t scale) {
  const auto* src = static_cast<const uint8_t*>(source.data());
  auto pixel = [&](int x,int y) { return src+4*(size_t(top+y)*source.w()+size_t(left+x)); };
  auto light = [](const uint8_t* p) { return std::max({p[0],p[1],p[2]}); };

  // The original atlas stores both the colored face and its dark edging in RGB.
  std::vector<uint8_t> levels;
  for(int y=0;y<h;++y)
    for(int x=0;x<w;++x)
      if(pixel(x,y)[3]>=64)
        levels.push_back(light(pixel(x,y)));
  if(levels.empty())
    return;
  std::sort(levels.begin(),levels.end());
  const int low = levels[levels.size()/8], high = levels[(levels.size()-1)*7/8];
  RGB paper = {};
  int brightCount = 0;
  const bool outlined = high-low>48;
  for(int y=0;y<h;++y)
    for(int x=0;x<w;++x) {
      const auto* p = pixel(x,y);
      if(p[3]<64)
        continue;
      if(light(p)>=high) {
        for(size_t c=0;c<3;++c) paper[c]+=p[c];
        ++brightCount;
        }
      }
  for(float& channel:paper)
    channel /= float(brightCount);

  // Transparent guard pixels keep adjacent letters independent.
  const size_t stride = size_t(w)+4;
  std::vector<float> field(stride*(size_t(h)+4));
  for(int y=0;y<h;++y)
    for(int x=0;x<w;++x) {
      const auto* p = pixel(x,y);
      const float alpha = float(p[3])/255.f;
      const float ink = outlined ? std::clamp(float(int(light(p))-low)/float(high-low),0.f,1.f) : 1.f;
      field[size_t(y+2)*stride+size_t(x+2)] = alpha*ink;
      }

  const uint32_t width = uint32_t(w)*scale;
  std::vector<Kernel> across;
  across.reserve(width);
  for(uint32_t x=0;x<width;++x)
    across.emplace_back((float(x)+0.5f)/float(scale)-0.5f);
  for(uint32_t y=0;y<uint32_t(h)*scale;++y) {
    const Kernel ky((float(y)+0.5f)/float(scale)-0.5f);
    auto* out = static_cast<uint8_t*>(atlas.data())+4*(size_t(uint32_t(top)*scale+y)*atlas.w()+uint32_t(left)*scale);
    for(const Kernel& kx:across) {
      float value = 0;
      for(size_t j=0;j<4;++j) {
        const auto* row = field.data()+(size_t(ky.base+2)+j)*stride+size_t(kx.base+2);
        for(size_t i=0;i<4;++i)
          value += row[i]*kx.weight[i]*ky.weight[j];
        }
      // Normalize against the local stroke peak so faint serifs survive contrast enhancement.
      const size_t cell = size_t(ky.base+3)*stride+size_t(kx.base+3);
      const float peak = std::max({field[cell],field[cell+1],field[cell+stride],field[cell+stride+1]});
      // A steeper transition sharpens the edge. Keep its midpoint higher
      // on solid strokes so their visible width does not grow.
      const float threshold = std::clamp(0.77f*peak,0.18f,0.77f);
      const float gain = 1.25f*float(scale);
      const float edge = std::clamp((value-threshold)*gain+0.5f,0.f,1.f);
      const float opacity = std::min(edge,std::max(0.f,value)*gain);
      for(size_t c=0;c<3;++c)
        out[c] = uint8_t(std::lround(paper[c]));
      out[3] = uint8_t(std::lround(255.f*opacity));
      out+=4;
      }
    }


  }

inline Tempest::Pixmap rasterize(const Tempest::Pixmap& source,const zenkit::Font& font,uint32_t limit) {
  const uint32_t scale = std::min(10u, std::min(5120u,limit)/std::max(source.w(),source.h()));
  if(scale<2)
    return source;
  Tempest::Pixmap out(source.w()*scale,source.h()*scale,Tempest::TextureFormat::RGBA8);
  std::memset(out.data(),0,out.dataSize());
  for(const auto& g:font.glyphs) {
    auto bound = [](float uv,uint32_t extent) {
      return int(std::lround(std::clamp(uv,0.f,1.f)*float(extent)));
      };
    const int x = bound(g.uv[0].x,source.w()), y = bound(g.uv[0].y,source.h());
    const int w = bound(g.uv[1].x,source.w())-x, h = bound(g.uv[1].y,source.h())-y;
    if(g.width>0 && w>0 && h>0)
      rasterGlyph(source,out,x,y,w,h,scale);
    }
  return out;
  }

}
