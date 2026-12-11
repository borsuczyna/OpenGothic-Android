#pragma once

#include <Tempest/Pixmap>
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace TextureQuality {

// Catmull-Rom interpolation in premultiplied alpha keeps the color of thin glyph edges.
inline Tempest::Pixmap upscaleArtwork(const Tempest::Pixmap& source, bool tile) {
  const uint32_t w = source.w(), h = source.h();
  const uint32_t factor = std::min(4u,2048u/std::max({1u,w,h}));
  if(factor<2 || w==0 || h==0)
    return source;
  using Pixel = std::array<float,4>;
  struct Kernel { int first; std::array<float,4> weights; };
  std::array<Kernel,4> phases;
  for(uint32_t phase=0;phase<factor;++phase) {
    const float x = (float(phase)+0.5f)/float(factor)-0.5f;
    const int first = int(std::floor(x));
    const float t = x-float(first), t2 = t*t, t3 = t2*t;
    phases[phase] = {first-1,{-0.5f*t+t2-0.5f*t3, 1.f-2.5f*t2+1.5f*t3,
                              0.5f*t+2.f*t2-1.5f*t3, -0.5f*t2+0.5f*t3}};
    }
  auto index = [tile](int i,uint32_t extent) {
    const int n = int(extent);
    return uint32_t(tile ? (i%n+n)%n : std::clamp(i,0,n-1));
    };
  const auto* src = static_cast<const uint8_t*>(source.data());
  const uint32_t outW = w*factor;
  std::vector<Pixel> rows(size_t(outW)*h);
  for(uint32_t y=0;y<h;++y) {
    for(uint32_t x=0;x<outW;++x) {
      auto& dst = rows[size_t(y)*outW+x];
      const auto& k = phases[x%factor];
      for(size_t j=0;j<4;++j) {
        const auto* p = src+4*(size_t(y)*w+index(int(x/factor)+k.first+int(j),w));
        const float alpha = float(p[3])*k.weights[j];
        for(size_t c=0;c<3;++c)
          dst[c] += float(p[c])*alpha;
        dst[3] += alpha;
        }
      }
    }
  Tempest::Pixmap out(outW,h*factor,Tempest::TextureFormat::RGBA8);
  auto* dst = static_cast<uint8_t*>(out.data());
  for(uint32_t y=0;y<h*factor;++y) {
    const auto& k = phases[y%factor];
    const Pixel* taps[4];
    for(size_t j=0;j<4;++j)
      taps[j] = rows.data()+size_t(index(int(y/factor)+k.first+int(j),h))*outW;
    for(uint32_t x=0;x<outW;++x,dst+=4) {
      Pixel color = {};
      for(size_t j=0;j<4;++j)
        for(size_t c=0;c<4;++c)
          color[c] += taps[j][x][c]*k.weights[j];
      for(size_t c=0;c<3;++c)
        dst[c] = color[3]>0.5f ? uint8_t(std::clamp(color[c]/color[3]+0.5f,0.f,255.f)) : 0;
      dst[3] = uint8_t(std::clamp(color[3]+0.5f,0.f,255.f));
      }
    }
  return out;
  }

}
