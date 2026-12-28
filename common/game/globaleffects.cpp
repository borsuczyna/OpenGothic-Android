#include "globaleffects.h"

#include <Tempest/Log>
#include <cmath>
#include <stdexcept>

#include "world/objects/globalfx.h"
#include "world/world.h"
#include "graphics/visualfx.h"
#include "game/serialize.h"
#include "world/objects/npc.h"

using namespace Tempest;

GlobalEffects::GlobalEffects(World& owner):owner(owner) {
  /*
  std::string argv[] = {"1000", "5", "5 5 5"};
  auto g = startEffect("earthquake.eqk", 0, argv, 3);
  auto h = g.h;
  g = GlobalFx();
  h->timeUntil = uint64_t(-1);
  */
  }

void GlobalEffects::tick(uint64_t dt) {
  tick(dt,timeEff);
  tick(dt,scrEff);
  tick(dt,morphEff);
  tick(dt,quakeEff);
  }

float GlobalEffects::modelTimeScale(const Npc& npc) const {
  float scale = 1.f;
  const auto now = owner.tickCount();
  for(const auto& effect:timeEff)
    if(effect->timeUntil>=now && effect->timeUntil!=0 && effect->origin.lock()==npc.handlePtr())
      scale = effect->modelScale; // the latest active effect owns the model's scale
  return scale;
  }

void GlobalEffects::save(Serialize& fout) const {
  fout.setEntry("worlds/",fout.worldName(),"/compat-time-effects");
  uint32_t count = 0;
  for(const auto& e:timeEff)
    if(e->timeUntil!=0 && e->timeUntil>=owner.tickCount())
      ++count;
  fout.write(uint8_t(1),count);
  for(const auto& e:timeEff) {
    if(e->timeUntil==0 || e->timeUntil<owner.tickCount())
      continue;
    const auto ref = e->origin.lock();
    const auto* npc = ref==nullptr ? nullptr : reinterpret_cast<const Npc*>(ref->user_ptr);
    fout.write(e->mul,e->div,e->timeUntil,e->timeStart,e->timeLen,e->timeWrldRem,e->modelScale,npc);
    }
  }

void GlobalEffects::load(Serialize& fin) {
  timeEff.clear();
  if(!fin.setEntry("worlds/",fin.worldName(),"/compat-time-effects"))
    return;
  uint8_t version = 0;
  fin.read(version);
  if(version!=1)
    return;
  uint32_t count = 0;
  fin.read(count);
  if(count>100000)
    throw std::runtime_error("Invalid saved time effect count");
  for(uint32_t i=0; i<count; ++i) {
    auto e = std::make_shared<SlowTime>();
    Npc* npc = nullptr;
    fin.read(e->mul,e->div,e->timeUntil,e->timeStart,e->timeLen,e->timeWrldRem,e->modelScale,npc);
    if(e->div==0 || e->mul>1000000 || !std::isfinite(e->modelScale) || e->modelScale<=0.f || e->modelScale>1000.f)
      throw std::runtime_error("Invalid saved time effect");
    if(npc!=nullptr)
      e->origin = npc->handlePtr();
    if(e->timeUntil!=0 && e->timeUntil>=owner.tickCount())
      timeEff.push_back(std::move(e));
    }
  }

template<class T>
void GlobalEffects::tick(uint64_t /*dt*/, std::vector<T>& eff) {
  uint64_t time = owner.tickCount();
  for(size_t i=0; i<eff.size(); ) {
    if(eff[i]->timeUntil<time) {
      eff.erase(eff.begin()+int(i));
      } else {
      ++i;
      }
    }
  }

void GlobalEffects::scaleTime(uint64_t& dt) {
  for(auto& pi:timeEff) {
    auto& i = *pi;
    dt            = dt*i.mul + i.timeWrldRem;
    i.timeWrldRem = dt%i.div;
    dt /=i.div;
    }
  }

static float generator(uint64_t dt, uint64_t period) {
  if(period<=0)
    return 0;
  float a0 = float((dt+period/2)%period)/float(period); //[0..1]
  a0 = a0*2.f-1.f;
  return a0;
  }

void GlobalEffects::morph(Tempest::Matrix4x4& proj) {
  for(auto& pi:morphEff) {
    auto& i = *pi;
    float x = i.amplitude*0.075f;
    float y = i.amplitude*0.075f;

    uint64_t time = owner.tickCount()-i.timeStart;
    // a0 = std::sin(float(2*a0*M_PI));

    float a0 = generator(time,5000);
    float a1 = generator(time,9000);
    a0 = std::sin(a0*float(M_PI));
    a1 = std::sin(a1*float(M_PI));

    proj.scale(1.f+a0*x,1.f-a0*y,1.f);
    proj.scale(1.f+a1*x,1.f+a1*y,1.f);
    }
  }

void GlobalEffects::shake(Vec3& origin) {
  for(auto& pi:quakeEff) {
    auto& i = *pi;
    if(i.local) {
      auto pl = owner.player();
      if(pl==nullptr || (pl->position()-i.pos).length()>i.radius)
        continue;
      }

    uint64_t time = owner.tickCount()-i.timeStart;
    if(i.tLast+uint64_t(10) >= time) {
      origin = i.last; // a new offset every 10 ms, the frames between keep it (it was 0: the camera jumped back)
      continue;
      }
    i.tLast = time;

    Vec3 off;
    off.x = float(std::rand()%1000)/1000.f;
    off.y = float(std::rand()%1000)/1000.f;
    off.z = float(std::rand()%1000)/1000.f;

    // more interesting curve
    float a = generator(time, i.timeLoop);
    a = std::sin(a*float(M_PI))*0.5f + 0.5f;
    a = a*0.75f+0.25f;

    i.last = i.off*(off*2.f - 1.f)*a;
    origin = i.last;
    }
  }

void GlobalEffects::scrBlend(Tempest::Painter& p, const Tempest::Rect& rect) {
  for(auto& pi:scrEff) {
    auto&    i  = *pi;
    auto     cl = i.cl;
    if(i.inout>0) {
      uint64_t now = owner.tickCount();
      float    a0  = std::min(1.f, (float(now-i.timeStart)/1000.f)/i.inout);
      float    a1  = std::min(1.f, (float(i.timeUntil-now)/1000.f)/i.inout);
      float    a   = std::min(a0,a1);
      cl.set(cl.r(),cl.g(),cl.b(),cl.a()*a);
      }
    if(i.frames.size()==0) {
      p.setBrush(Tempest::Brush(cl,Tempest::Painter::Alpha));
      } else {
      uint64_t dt = owner.tickCount()-i.timeStart;
      size_t   frame = size_t(i.fps*dt)/1000;
      frame%=i.frames.size();
      p.setBrush(Tempest::Brush(*i.frames[frame],Tempest::Color(1,1,1,cl.a()),Tempest::Painter::Alpha));
      }
    p.drawRect(rect.x,rect.y,rect.w,rect.h,0,0,p.brush().w(),p.brush().h());
    }
  }

GlobalFx GlobalEffects::startEffect(std::string_view what, uint64_t len, const std::string* argv, size_t argc) {
  auto     ret = create(what,argv,argc);
  auto&    eff = *ret.h;
  if(len==0)
    eff.timeUntil = uint64_t(-1); else
    eff.timeUntil = owner.tickCount()+len;
  eff.timeStart = owner.tickCount();
  eff.timeLen   = len==0 ? uint64_t(-1) : len;
  return ret;
  }

GlobalFx GlobalEffects::startQuake(const Vec3& pos, float radius, uint64_t len, const Vec3& amplitude) {
  Quake q;
  q.local     = true;
  q.pos       = pos;
  q.radius    = radius;
  q.off       = amplitude;
  // the curve of the strength: one wave over the whole earthquake, 5 seconds when it lasts until it is untriggered
  q.timeLoop  = len==0 ? 5000 : len;
  q.timeStart = owner.tickCount();
  q.timeLen   = len==0 ? uint64_t(-1) : len;
  q.timeUntil = len==0 ? uint64_t(-1) : owner.tickCount()+len;
  quakeEff.emplace_back(std::make_shared<Quake>(q));
  return GlobalFx(quakeEff.back());
  }

void GlobalEffects::stopEffect(const VisualFx& vfx) {
  auto& what = vfx.visName_S;
  if(what=="time.slw")
    timeEff.clear();
  if(what=="screenblend.scx")
    scrEff.clear();
  if(what=="morph.fov")
    morphEff.clear();
  if(what=="earthquake.eqk")
    quakeEff.clear();
  }

void GlobalEffects::stopEffect(const VisualFx& vfx, const Npc& npc) {
  if(vfx.visName_S!="time.slw" || timeEff.empty())
    return;
  // the effects are found by their scales: the active ones do not know the name of their definition
  auto       probe = addSlowTime(vfx.userString,zenkit::IEffectBase::user_string_count);
  const auto what  = timeEff.back();
  timeEff.pop_back();
  for(size_t i=timeEff.size(); i>0; --i) {
    auto& e = timeEff[i-1];
    if(e->origin.lock()==npc.handlePtr() && e->mul==what->mul && e->modelScale==what->modelScale) {
      timeEff.erase(timeEff.begin()+ptrdiff_t(i-1));
      return;
      }
    }
  }

GlobalFx GlobalEffects::create(std::string_view what, const std::string* argv, size_t argc) {
  if(what=="time.slw")
    return addSlowTime(argv,argc);
  if(what=="screenblend.scx")
    return addScreenBlend(argv,argc);
  if(what=="morph.fov")
    return addMorphFov(argv,argc);
  if(what=="earthquake.eqk")
    return addEarthQuake(argv,argc);
  return GlobalFx();
  }

GlobalFx GlobalEffects::addSlowTime(const std::string* argv, size_t argc) {
  double val[2] = {1,1};
  for(size_t i=0; i<argc && i<2; ++i) {
    try {
      val[i] = std::stof(argv[i]);
      }
    catch(...) {
      Log::e("invalid time.slw parameter [",i,"]: \"", argv[i], "\"");
      }
    }
  uint64_t v[2] = {};
  for(int i=0; i<2; ++i) {
    if(!std::isfinite(val[i]) || val[i]<=0.0 || val[i]>1000.0) {
      Log::e("invalid time.slw scale [",i,"]: ",val[i]);
      val[i] = 1.0;
      }
    v[i] = std::max<uint64_t>(uint64_t(val[i]*1000),1);
    }
  SlowTime s;
  s.mul = v[0];
  s.div = 1000;
  s.modelScale = float(val[1]/val[0]);
  if(!std::isfinite(s.modelScale) || s.modelScale<=0.f || s.modelScale>1000.f)
    s.modelScale = 1.f;
  timeEff.emplace_back(std::make_shared<SlowTime>(s));
  return GlobalFx(timeEff.back());
  }

GlobalFx GlobalEffects::addScreenBlend(const std::string* argv, size_t argc) {
  ScreenBlend sc;

  if(0<argc) try {
    sc.loop   = float(std::stof(argv[0]));
    }
  catch(...) {
    Log::e("invalid screenblend.scx parameter [0]: \"", argv[0], "\"");
    }

  if(1<argc) {
    sc.cl     = parseColor(argv[1]);
    }

  if(2<argc) try {
    sc.inout  = float(std::stof(argv[2]));
    }
  catch(...){
    Log::e("invalid screenblend.scx parameter [2]: \"", argv[2], "\"");
    }

  if(3<argc) {
    sc.frames = Resources::loadTextureAnim(argv[3]);
    }

  if(4<argc && !argv[4].empty()) try {
    sc.fps    = size_t(std::stoi(argv[4]));
    }
  catch(...) {
    Log::e("invalid screen-blend parameter [4]: \"", argv[4], "\"");
    }

  sc.timeLoop = uint64_t(sc.loop*1000.f);

  scrEff.emplace_back(std::make_shared<ScreenBlend>(sc));
  return GlobalFx(scrEff.back());
  }

GlobalFx GlobalEffects::addMorphFov(const std::string* argv, size_t argc) {
  double val[4] = {0,0,0,0};
  for(size_t i=0; i<argc && i<4; ++i) {
    val[i] = std::stof(argv[i]);
    }
  Morph m;
  m.amplitude = float(val[0]);
  m.speed     = float(val[1]);
  m.baseX     = float(val[2]);
  m.baseY     = float(val[3]);

  morphEff.emplace_back(std::make_shared<Morph>(m));
  return GlobalFx(morphEff.back());
  }

GlobalFx GlobalEffects::addEarthQuake(const std::string* argv, size_t argc) {
  // https://worldofplayers.ru/threads/39160/
  if(argc<3)
    return GlobalFx();

  Quake q;
  q.arg0 = std::stof(argv[0]);
  q.loop = std::stof(argv[1]);
  q.off  = parseVec3(argv[2]);

  q.timeLoop = uint64_t(q.loop * 1000.f);

  quakeEff.emplace_back(std::make_shared<Quake>(q));
  return GlobalFx(quakeEff.back());
  }

Tempest::Color GlobalEffects::parseColor(std::string_view sv) {
  auto  s    = std::string(sv);
  auto  str  = s.data();

  float v[4] = {};
  for(int i=0;i<4;++i) {
    char* next=nullptr;
    v[i] = std::strtof(str,&next)/255.f;
    if(str==next)
      if(i==1) {
        return Tempest::Color(v[0],v[0],v[0],1.f);
      if(i==2)
        return Tempest::Color(v[0],v[1],0.f,1.f);
      if(i==3)
        return Tempest::Color(v[0],v[1],v[2],1.f);
      }
    str = next;
    }
  return Tempest::Color(v[0],v[1],v[2],v[3]);
  }

Vec3 GlobalEffects::parseVec3(std::string_view sv) {
  auto  s    = std::string(sv);
  auto  str  = s.data();

  float v[3] = {};
  for(int i=0;i<3;++i) {
    char* next = nullptr;
    v[i] = std::strtof(str,&next);
    if(str==next)
      if(i==1) {
        return Tempest::Vec3(v[0],v[0],v[0]);
      if(i==2)
        return Tempest::Vec3(v[0],v[1],0.f);
      if(i==3)
        return Tempest::Vec3(v[0],v[1],v[2]);
      }
    str = next;
    }
  return Tempest::Vec3(v[0],v[1],v[2]);
  }

void GlobalEffects::Effect::stop() {
  timeUntil = 0;
  }
