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


// Smooth cubic coverage and its derivative in units of one source pixel.
struct Kernel {
  int base;
  std::array<float,4> weight, slope;

  explicit Kernel(float x) : base(int(std::floor(x))-1) {
    const float t = x-std::floor(x), s = 1.f-t;
    weight = {s*s*s/6.f, (4.f-6.f*t*t+3.f*t*t*t)/6.f,
              (1.f+3.f*t+3.f*t*t-3.f*t*t*t)/6.f, t*t*t/6.f};
    slope = {-s*s/2.f,-2.f*t+1.5f*t*t,0.5f+t-1.5f*t*t,t*t/2.f};
    // Mix in an interpolating cubic to retain narrow counters and serifs.
    const float t2 = t*t, t3 = t2*t;
    const std::array<float,4> interpolated = {
      -0.5f*t+t2-0.5f*t3,1.f-2.5f*t2+1.5f*t3,
      0.5f*t+2.f*t2-1.5f*t3,-0.5f*t2+0.5f*t3};
    const std::array<float,4> derivative = {
      -0.5f+2.f*t-1.5f*t2,-5.f*t+4.5f*t2,0.5f+4.f*t-4.5f*t2,-t+1.5f*t2};
    for(size_t i=0;i<4;++i) {
      weight[i] = 0.65f*weight[i]+0.35f*interpolated[i];
      slope[i]  = 0.65f*slope[i]+0.35f*derivative[i];
      }
    }
  };

inline float coverage(float value,float dx,float dy,float threshold,float scale) {
  // Estimate the distance to the contour in output pixels. Only a pixel-wide band is antialiased.
  const float gradient = std::max(0.01f,std::abs(dx)+std::abs(dy));
  return std::clamp(0.5f+(value-threshold)*scale/gradient,0.f,1.f);
  }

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
      float value = 0, dx = 0, dy = 0;
      for(size_t j=0;j<4;++j) {
        const auto* row = field.data()+(size_t(ky.base+2)+j)*stride+size_t(kx.base+2);
        float line = 0, slope = 0;
        for(size_t i=0;i<4;++i) {
          line  += row[i]*kx.weight[i];
          slope += row[i]*kx.slope[i];
          }
        value += line*ky.weight[j];
        dx    += slope*ky.weight[j];
        dy    += line*ky.slope[j];
        }
      // Only the face contributes opacity. Keep edge RGB constant for texture filtering.
      for(size_t c=0;c<3;++c)
        out[c] = uint8_t(std::lround(paper[c]));
      out[3] = uint8_t(std::lround(255.f*coverage(value,dx,dy,outlined ? 0.53f : 0.46f,float(scale))));
      out+=4;
      }
    }

  // Inset broad strokes on the reconstructed contour. Keep half coverage
  // on narrow ridges whose opposite edges would otherwise meet.
  const int radius = std::max(1,int(scale)/3);
  const int height = h*int(scale), pitch = int(width);
  auto* origin = static_cast<uint8_t*>(atlas.data())+4*(size_t(top)*scale*atlas.w()+size_t(left)*scale);
  std::vector<uint8_t> opacity(size_t(pitch)*size_t(height));
  for(int y=0;y<height;++y)
    for(int x=0;x<pitch;++x)
      opacity[size_t(y)*width+size_t(x)] = origin[4*(size_t(y)*atlas.w()+size_t(x))+3];
  auto sample = [&](int x,int y) -> int {
    if(x<0 || y<0 || x>=pitch || y>=height)
      return 0;
    return opacity[size_t(y)*width+size_t(x)];
    };
  for(int y=0;y<height;++y)
    for(int x=0;x<pitch;++x) {
      const int center = sample(x,y);
      const auto inset = [&](int dx,int dy) {
        const int a = sample(x-dx,y-dy), b = sample(x+dx,y+dy);
        return std::max(std::min(a,b),(center-std::max(a,b))/2);
        };
      origin[4*(size_t(y)*atlas.w()+size_t(x))+3] = uint8_t(std::min({center,inset(radius,0),inset(0,radius)}));
      }
  }

inline Tempest::Pixmap rasterize(const Tempest::Pixmap& source,const zenkit::Font& font,uint32_t limit) {
  const uint32_t scale = std::min(8u, std::min(4096u,limit)/std::max(source.w(),source.h()));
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
