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
struct Mask { float silhouette = 0, ink = 0; };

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
      weight[i] = 0.25f*weight[i]+0.75f*interpolated[i];
      slope[i]  = 0.25f*slope[i]+0.75f*derivative[i];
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
  RGB paper = {}, shadow = {};
  int brightCount = 0, darkCount = 0;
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
      if(light(p)<=low) {
        for(size_t c=0;c<3;++c) shadow[c]+=p[c];
        ++darkCount;
        }
      }
  for(size_t c=0;c<3;++c) {
    paper[c] /= float(brightCount);
    shadow[c] /= float(darkCount);
    }

  // Transparent guard pixels keep adjacent letters independent.
  const size_t stride = size_t(w)+4;
  std::vector<Mask> field(stride*(size_t(h)+4));
  for(int y=0;y<h;++y)
    for(int x=0;x<w;++x) {
      const auto* p = pixel(x,y);
      const float alpha = float(p[3])/255.f;
      const float ink = outlined ? std::clamp(float(int(light(p))-low)/float(high-low),0.f,1.f) : 1.f;
      field[size_t(y+2)*stride+size_t(x+2)] = {alpha,alpha*ink};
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
      Mask v,dx,dy;
      for(size_t j=0;j<4;++j) {
        const auto* row = field.data()+(size_t(ky.base+2)+j)*stride+size_t(kx.base+2);
        Mask line,slope;
        for(size_t i=0;i<4;++i) {
          line.silhouette += row[i].silhouette*kx.weight[i];
          line.ink        += row[i].ink*kx.weight[i];
          slope.silhouette+= row[i].silhouette*kx.slope[i];
          slope.ink       += row[i].ink*kx.slope[i];
          }
        v.silhouette += line.silhouette*ky.weight[j]; v.ink += line.ink*ky.weight[j];
        dx.silhouette+= slope.silhouette*ky.weight[j]; dx.ink+= slope.ink*ky.weight[j];
        dy.silhouette+= line.silhouette*ky.slope[j]; dy.ink+= line.ink*ky.slope[j];
        }
      const float alpha = coverage(v.silhouette,dx.silhouette,dy.silhouette,0.46f,float(scale));
      const float face = outlined ? coverage(v.ink,dx.ink,dy.ink,0.62f,float(scale)) : 1.f;
      for(size_t c=0;c<3;++c)
        out[c] = uint8_t(std::lround(shadow[c]+face*(paper[c]-shadow[c])));
      // Keep the original dark rim subtle at large interface sizes.
      out[3] = uint8_t(std::lround(alpha*(0.30f+0.70f*face)*255.f));
      out+=4;
      }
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
