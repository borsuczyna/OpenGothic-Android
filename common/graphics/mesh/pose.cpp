#include "pose.h"

#include <Tempest/Log>

#include "utils/string_frm.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "game/serialize.h"
#include "skeleton.h"
#include "animmath.h"

#include <atomic>
#include <cmath>
#include <algorithm>
#include <stdexcept>

using namespace Tempest;

// the stamps of the skeletons (Pose::skeletonStamp): the skeletons are made in the workers at the same time
static std::atomic<uint64_t> nextSkeletonStamp{1};
static uint64_t newSkeletonStamp() { return nextSkeletonStamp.fetch_add(1,std::memory_order_relaxed); }

Pose::Pose() {
  lay.reserve(4);
  }

uint64_t Pose::modelTime(uint64_t worldTime) const {
  // nearly every model has its time as the world (no time.slw): asked many times a frame for every character
  if(modelClock.empty())
    return worldTime;
  auto it = std::upper_bound(modelClock.begin(),modelClock.end(),worldTime,
                            [](uint64_t time, const ClockSegment& s) { return time<s.world; });
  if(it==modelClock.begin())
    return worldTime;
  const auto& s = *--it;
  const double time = double(s.model)+double(worldTime-s.world)*double(s.scale);
  if(time>=double(UINT64_MAX))
    return UINT64_MAX;
  return uint64_t(time);
  }

uint64_t Pose::worldDuration(uint64_t duration) const {
  if(modelClock.empty() || modelClock.back().scale==1.f)
    return duration;
  const double time = std::ceil(double(duration)/double(modelClock.back().scale));
  return time>=double(UINT64_MAX) ? UINT64_MAX : uint64_t(time);
  }

void Pose::setTimeScale(float scale, uint64_t worldTime) {
  if(scale==1.f && modelClock.empty())
    return;   // the normal time, as every frame for every character
  if(!std::isfinite(scale) || scale<=0.f || scale>1000.f)
    return;
  const float previous = modelClock.empty() ? 1.f : modelClock.back().scale;
  if(previous==scale)
    return;
  if(!modelClock.empty() && worldTime<modelClock.back().world)
    return;
  const uint64_t now = modelTime(worldTime);
  modelClock.push_back({worldTime,now,scale});
  needToUpdate = true;
  }

void Pose::saveModelClock(Serialize& fout) const {
  fout.write(uint32_t(modelClock.size()));
  for(const auto& s:modelClock)
    fout.write(s.world,s.model,s.scale);
  }

void Pose::loadModelClock(Serialize& fin) {
  modelClock.clear();
  uint32_t count = 0;
  fin.read(count);
  if(count>100000)
    throw std::runtime_error("Invalid saved model clock size");
  for(uint32_t i=0; i<count; ++i) {
    ClockSegment s;
    fin.read(s.world,s.model,s.scale);
    if(!std::isfinite(s.scale) || s.scale<=0.f || s.scale>1000.f ||
       (!modelClock.empty() && s.world<modelClock.back().world))
      throw std::runtime_error("Invalid saved model clock segment");
    modelClock.push_back(s);
    }
  needToUpdate = true;
  }

uint8_t Pose::calcAniComb(const Vec3& dpos, float rotation) {
  float   l   = std::sqrt(dpos.x*dpos.x+dpos.z*dpos.z);

  float   dir = 180.f*std::atan2(dpos.z,dpos.x)/float(M_PI);
  float   aXZ = (rotation-dir);
  float   aY  = -std::atan2(dpos.y,l)*180.f/float(M_PI);

  uint8_t cx  = (aXZ<-30.f) ? 0 : (aXZ<=30.f ? 1 : 2);
  uint8_t cy  = (aY <-45.f) ? 0 : (aY <=45.f ? 1 : 2);

  // sides angle: +/- 30 height angle: +/- 45
  return uint8_t(1u+cy*3u+cx);
  }

uint8_t Pose::calcAniCombVert(const Vec3& dpos) {
  float   l  = std::sqrt(dpos.x*dpos.x+dpos.z*dpos.z);
  float   aY = 180.f*std::atan2(dpos.y,l)/float(M_PI);
  uint8_t cy = (aY <-25.f) ? 0 : (aY <=25.f ? 1 : 2);

  if(dpos.y<-50)
    cy = 0;
  if(dpos.y>50)
    cy = 2;

  // height angle: +/- 25
  return uint8_t(cy+1u);
  }

void Pose::save(Serialize &fout) {
  // the count is one byte: the layers past 255 (there are never so many) are not written, so the count is true
  const uint8_t sz=uint8_t(std::min<size_t>(lay.size(),255));
  fout.write(sz);
  for(size_t id=0; id<sz; ++id) {
    auto& i = lay[id];
    fout.write(i.seq->name,i.sAnim,i.bs,i.sBlend);
    }
  fout.write(lastUpdate);
  fout.write(combo.bits);
  fout.write(rotation ? rotation->name : "");
  fout.write(itemUseSt,itemUseDestSt);
  fout.write(headRotX,headRotY);

  for(auto& i:hasSamples)
    fout.write(uint8_t(i));
  for(auto& i:base)
    fout.write(i);
  for(auto& i:prev)
    fout.write(i);
  for(auto& i:tr)
    fout.write(i);
  }

void Pose::load(Serialize &fin, const AnimationSolver& solver) {
  // Everything is read first and taken at once at the end: a damaged entry throws, and the pose stays what it was (the caller goes on with it).
  std::string name;
  uint8_t     sz = 0;

  fin.read(sz);
  std::vector<Layer> layers(sz);
  for(auto& i:layers) {
    fin.read(name,i.sAnim,i.bs);
    if(fin.version()>43)
      fin.read(i.sBlend);
    i.seq = solver.solveFrm(name);
    }
  uint64_t   lastUpdateLd = 0;
  ComboState comboLd;
  fin.read(lastUpdateLd);
  fin.read(comboLd.bits);
  removeIf(layers,[](const Layer& l){
    return l.seq==nullptr;
    });
  // the saves made before the fix of processLayers have the same animation many times, also next to the one that the character
  // plays now in the same layer (he walks, with the copies of S_REPAIR_S1): one stays, and the copies are not the one
  auto copies = [&layers](const Animation::Sequence* seq) {
    return std::count_if(layers.begin(),layers.end(),[seq](const Layer& l){ return l.seq==seq; });
    };
  std::vector<Layer> single;
  for(auto& i:layers) {
    auto at = std::find_if(single.begin(),single.end(),[&i](const Layer& l){ return l.seq->layer==i.seq->layer; });
    if(at==single.end())
      single.push_back(i);
    else if(copies(i.seq)<copies(at->seq))
      *at = i;
    }
  layers = std::move(single);
  fin.read(name);
  const Animation::Sequence* rotationLd = nullptr;
  for(auto& i:layers) {
    if(i.seq->name==name)
      rotationLd = i.seq;
    }
  int32_t itemUseStLd = 0, itemUseDestStLd = 0;
  fin.read(itemUseStLd,itemUseDestStLd);
  float headRotXLd = 0, headRotYLd = 0;
  fin.read(headRotXLd,headRotYLd);

  auto hasSamplesLd = std::make_unique<SampleStatus[]>(Resources::MAX_NUM_SKELETAL_NODES);
  auto baseLd       = std::make_unique<zenkit::AnimationSample[]>(Resources::MAX_NUM_SKELETAL_NODES);
  auto prevLd       = std::make_unique<zenkit::AnimationSample[]>(Resources::MAX_NUM_SKELETAL_NODES);
  auto trLd         = std::make_unique<Tempest::Matrix4x4[]>(Resources::MAX_NUM_SKELETAL_NODES);
  for(size_t i=0; i<Resources::MAX_NUM_SKELETAL_NODES; ++i)
    fin.read(reinterpret_cast<uint8_t&>(hasSamplesLd[i]));
  for(size_t i=0; i<Resources::MAX_NUM_SKELETAL_NODES; ++i)
    fin.read(baseLd[i]);
  for(size_t i=0; i<Resources::MAX_NUM_SKELETAL_NODES; ++i)
    fin.read(prevLd[i]);
  for(size_t i=0; i<Resources::MAX_NUM_SKELETAL_NODES; ++i)
    fin.read(trLd[i]);

  // the whole entry is good
  modelClock.clear();
  lay           = std::move(layers);
  lastUpdate    = lastUpdateLd;
  lastEffects   = lastUpdateLd;
  combo         = comboLd;
  rotation      = rotationLd;
  itemUseSt     = itemUseStLd;
  itemUseDestSt = itemUseDestStLd;
  hasEvents = 0;
  isFlyCombined = 0;
  hasTransitions = 0;
  for(auto& i:lay)
    onAddLayer(i);
  headRotX = headRotXLd;
  headRotY = headRotYLd;
  needToUpdate = true;

  numBones = skeleton==nullptr ? 0 : skeleton->nodes.size();
  for(size_t i=0; i<Resources::MAX_NUM_SKELETAL_NODES; ++i) {
    hasSamples[i] = hasSamplesLd[i];
    base[i]       = baseLd[i];
    prev[i]       = prevLd[i];
    tr[i]         = trLd[i];
    }
  trStamp = newSkeletonStamp();
  }

void Pose::setFlags(Pose::Flags f) {
  flag         = f;
  needToUpdate = true;
  }

BodyState Pose::bodyState() const {
  uint32_t b = BS_NONE;
  for(auto& i:lay)
    b = std::max(b,uint32_t(i.bs&(BS_MAX | BS_FLAG_MASK)));
  return BodyState(b);
  }

bool Pose::hasState(BodyState s) const {
  for(auto& i:lay)
    if(i.bs==s)
      return true;
  return false;
  }

bool Pose::hasStateFlag(BodyState f) const {
  for(auto& i:lay)
    if((i.bs & (BS_FLAG_MASK | BS_MOD_MASK))==f)
      return true;
  return false;
  }

void Pose::setSkeleton(const Skeleton* sk) {
  if(skeleton==sk)
    return;
  skeleton = sk;
  for(auto& i:tr)
    i.identity();
  if(skeleton!=nullptr) {
    numBones = skeleton->tr.size();
    } else {
    numBones = 0;
    }
  for(auto& i:hasSamples)
    i = S_None;
  trY          = skeleton->rootTr.y;
  needToUpdate = true;
  if(lay.size()>0) //TODO
    Log::d("WARNING: ",__func__," animation adjustment is not implemented");
  lay.clear();

  if(skeleton!=nullptr)
    mkSkeleton(Matrix4x4::mkIdentity());
  }

bool Pose::startAnim(const AnimationSolver& solver, const Animation::Sequence *sq, uint8_t comb, BodyState bs,
                     StartHint hint, uint64_t tickCount) {
  return implStartAnim(solver,sq,comb,bs,hint,modelTime(tickCount));
  }

bool Pose::implStartAnim(const AnimationSolver& solver, const Animation::Sequence *sq, uint8_t comb, BodyState bs,
                         StartHint hint, uint64_t tickCount) {
  if(sq==nullptr)
    return false;
  // NOTE: zero stands for no-comb, other numbers are comb-index+1
  comb = std::min<uint8_t>(comb, uint8_t(sq->comb.size()));

  const bool force = (hint&Force);

  for(auto& i:lay)
    if(i.seq->layer==sq->layer) {
      const bool hasNext   = !i.seq->next.empty();
      const bool finished  = i.seq->isFinished(tickCount,i.sAnim,combo.len()) && !hasNext && (i.seq->animCls!=Animation::Loop);
      const bool interrupt = force || i.seq->canInterrupt(tickCount,i.sAnim,combo.len());
      if(i.seq==sq && i.comb==comb && !finished) {
        i.bs = bs;
        return true;
        }
      if(!interrupt && !finished)
        return false;
      if(i.bs==BS_ITEMINTERACT) {
        implStopItemStateAnim(solver,tickCount);
        return false;
        }
      //WA: Emulate behaviour of vanilla: lurker skips transition animations when entering the water
      const bool swimFix = (i.sAnim==tickCount && i.bs==BS_SWIM && bs==BS_SWIM);
      const Animation::Sequence* tr=nullptr;
      if(i.seq->shortName!=nullptr && sq->shortName!=nullptr && !swimFix) {
        string_frm tansition("T_",i.seq->shortName,"_2_",sq->shortName);
        tr = solver.solveFrm(tansition);
        }
      if(tr==nullptr && sq->shortName!=nullptr && i.bs==BS_STAND) {
        string_frm tansition("T_STAND_2_",sq->shortName);
        tr = solver.solveFrm(tansition);
        }
      if(tr==nullptr && i.seq->shortName!=nullptr && bs==BS_STAND) {
        string_frm tansition("T_",i.seq->shortName,"_2_STAND");
        tr = solver.solveFrm(tansition);
        bs = tr ? i.bs : bs;
        }
      onRemoveLayer(i);
      i.seq      = tr ? tr : sq;
      i.sAnim    = tickCount;
      i.sBlend   = 0;
      i.comb     = comb;
      i.bs       = bs;
      onAddLayer(i);
      return true;
      }
  addLayer(sq,bs,comb,tickCount);
  return true;
  }

void Pose::layerInfo(std::vector<LayerInfo>& out, uint64_t tickCount) const {
  tickCount = modelTime(tickCount);
  out.clear();
  for(auto& i:lay) {
    LayerInfo l;
    l.seq     = i.seq;
    l.elapsed = uint32_t(tickCount>i.sAnim ? std::min<uint64_t>(tickCount-i.sAnim,0xFFFFFFFFu) : 0);
    l.comb    = i.comb;
    l.bs      = i.bs;
    out.push_back(l);
    }
  }

void Pose::setLayers(const std::vector<LayerSet>& layers, uint64_t tolerance) {
  auto wanted = [&](const Layer& l) {
    for(auto& w:layers)
      if(w.seq==l.seq && w.comb==l.comb)
        return true;
    return false;
    };

  // what is not played any more is stopped
  size_t ret = 0;
  for(size_t i=0; i<lay.size(); ++i) {
    if(wanted(lay[i])) {
      if(ret!=i)
        lay[ret] = lay[i];
      ret++;
      } else {
      onRemoveLayer(lay[i]);
      }
    }
  lay.resize(ret);

  for(auto& w:layers) {
    if(w.seq==nullptr)
      continue;
    const uint64_t start = modelTime(w.start);
    bool found = false;
    for(auto& i:lay) {
      if(i.seq!=w.seq || i.comb!=w.comb)
        continue;
      found = true;
      i.bs  = w.bs;
      const uint64_t d = i.sAnim>start ? i.sAnim-start : start-i.sAnim;
      if(d>tolerance) {
        i.sAnim       = start;
        needToUpdate  = true;
        }
      break;
      }
    if(!found)
      addLayer(w.seq,w.bs,w.comb,start);
    }
  }

bool Pose::stopAnim(std::string_view name) {
  bool done=false;
  size_t ret=0;
  for(size_t i=0;i<lay.size();++i) {
    bool rm = (name.empty() || lay[i].seq->name==name);
    if(itemUseSt!=0 && lay[i].bs==BS_ITEMINTERACT)
      rm = false;

    if(!rm) {
      if(ret!=i)
        lay[ret] = lay[i];
      ret++;
      } else {
      onRemoveLayer(lay[i]);
      done=true;
      }
    }
  lay.resize(ret);
  return done;
  }

bool Pose::stopWalkAnim() {
  bool done=false;
  size_t ret=0;
  for(size_t i=0;i<lay.size();++i) {
    if(lay[i].bs!=BS_RUN && lay[i].bs!=BS_SPRINT && lay[i].bs!=BS_SNEAK && lay[i].bs!=BS_WALK) {
      if(ret!=i)
        lay[ret] = lay[i];
      ret++;
      } else {
      onRemoveLayer(lay[i]);
      done=true;
      }
    }
  lay.resize(ret);
  return done;
  }

void Pose::interrupt() {
  size_t ret=0;
  for(size_t i=0;i<lay.size();++i) {
    if(BS_FLAG_INTERRUPTABLE & lay[i].bs) {
      onRemoveLayer(lay[i]);
      } else {
      if(ret!=i)
        lay[ret] = lay[i];
      ret++;
      }
    }
  lay.resize(ret);
  }

void Pose::stopAllAnim() {
  for(auto& i:lay)
    onRemoveLayer(i);
  lay.clear();
  }

// An overlay was taken off. Its loop goes on until another animation of the same layer comes, and that is the usual way: S_RUN of the
// model replaces S_RUN of the overlay. When the overlay has the loop in another layer (HUMANS_MARVIN_SNEAK of CoM: S_RUN in the layer 25,
// the model: 1), nothing ever comes to that layer: the character walked, fought and cast in the pose of the overlay to the end of the game.
void Pose::stopOverlayAnim(const AnimationSolver& solver) {
  size_t ret = 0;
  for(size_t i=0; i<lay.size(); ++i) {
    const auto* sq = lay[i].seq;
    bool        rm = false;
    if(sq->animCls==Animation::Loop && !(itemUseSt!=0 && lay[i].bs==BS_ITEMINTERACT)) {
      const auto* now = solver.solveFrm(sq->name);
      rm = (now!=nullptr && now->owner!=sq->owner && now->layer!=sq->layer);
      }
    if(rm) {
      onRemoveLayer(lay[i]);
      needToUpdate = true;
      continue;
      }
    if(ret!=i)
      lay[ret] = lay[i];
    ret++;
    }
  lay.resize(ret);
  }

void Pose::processLayers(AnimationSolver& solver, uint64_t tickCount) {
  tickCount = modelTime(tickCount);
  if(hasTransitions==0)
    return;

  size_t ret    = 0;
  bool   doSort = false;
  for(size_t i=0; i<lay.size(); ++i) {
    auto& l = lay[i];
    if(l.seq->animCls==Animation::Transition && l.seq->isFinished(tickCount,l.sAnim,combo.len())) {
      auto next = solveNext(solver,l);
      if(next!=l.seq) {
        needToUpdate = true;
        onRemoveLayer(l);

        // The next animation can be of another layer, where one plays already (a random gesture over S_REPAIR_S1 leads to
        // S_REPAIR_S1): that one goes on, the finished one only ends, a layer has one animation. Every gesture left one more
        // copy: a crane worker of CoM had 111 of them, each computed in every frame, and he walked with them later
        bool plays = false;
        for(size_t r=0; r<lay.size() && next!=nullptr && next->layer!=l.seq->layer && !plays; ++r)
          plays = (r<ret || r>i) && lay[r].seq->layer==next->layer;

        if(next!=nullptr && !plays) {
          if(l.seq==rotation)
            rotation = next;
          doSort |= l.seq->layer!=next->layer;
          auto bs = (l.bs & BS_MAX);
          // WA for:
          // 1. for swampshark, "T_STUMBLEB" has next animationn: "S_FISTRUN"
          // 2. for some of jump-back animnations, also 'next' is not empty
          if(bs==BS_STUMBLE || bs==BS_PARADE)
            l.bs = BS_NONE;
          l.seq   = next;
          l.sAnim = tickCount;
          onAddLayer(l);
          if(ret!=i)
            lay[ret] = lay[i];
          ret++;
          }
        continue;
        }
      }
    if(ret!=i)
      lay[ret] = lay[i];
    ret++;
    }
  lay.resize(ret);

  if(doSort) {
    std::sort(lay.begin(),lay.end(),[](const Layer& a,const Layer& b){
      return a.seq->layer<b.seq->layer;
      });
    }
  }

bool Pose::update(uint64_t tickCount, bool force) {
  tickCount = modelTime(tickCount);
  if(lay.size()==0) {
    const bool ret = needToUpdate;
    if(needToUpdate || lastUpdate==0)
      mkSkeleton(pos);
    needToUpdate = false;
    lastUpdate   = tickCount;
    return ret;
    }

  bool needMkSkeleton = false;
  if(lastUpdate!=tickCount || force) {
    for(auto& i:lay) {
      const Animation::Sequence* seq = i.seq;
      if(0<i.comb && i.comb<=i.seq->comb.size()) {
        if(auto sx = i.seq->comb[size_t(i.comb-1)])
          seq = sx;
        }

      auto&        d         = *seq->data;
      const size_t numFrames = d.numFrames;
      if(numFrames==1 && !needToUpdate)
        continue; //mobsi

      needMkSkeleton |= updateFrame(*seq,i.bs,i.sBlend,lastUpdate,i.sAnim,tickCount);
      }
    lastUpdate   = tickCount;
    needToUpdate = needMkSkeleton;
    }

  if(needMkSkeleton || force) {
    mkSkeleton(pos);
    return true;
    }
  return false;
  }

bool Pose::updateFrame(const Animation::Sequence &s, BodyState bs, uint64_t sBlend,
                       uint64_t barrier, uint64_t sTime, uint64_t now) {
  auto&        d         = *s.data;
  const size_t idSize    = d.nodeIndex.size();
  const size_t numFrames = d.numFrames;
  if(numFrames==0 || idSize==0 || d.samples.size()%idSize!=0)
    return false; // error

  (void)barrier;
  now = now-sTime;

  float    fpsRate = d.fpsRate;
  uint64_t frame   = uint64_t(float(now)*fpsRate);
  uint64_t frameA  = frame/1000;
  uint64_t frameB  = frame/1000+1; //next

  float    a       = float(frame%1000)/1000.f;

  if(s.animCls==Animation::Loop) {
    frameA%=d.numFrames;
    frameB%=d.numFrames;
    } else {
    frameA = std::min<uint64_t>(frameA,d.numFrames-1);
    frameB = std::min<uint64_t>(frameB,d.numFrames-1);
    }

  if(s.reverse) {
    frameA = d.numFrames-1-frameA;
    frameB = d.numFrames-1-frameB;
    }

  auto* sampleA = &d.samples[size_t(frameA*idSize)];
  auto* sampleB = &d.samples[size_t(frameB*idSize)];

  const uint64_t blendMax = std::max(s.blendOut,s.blendIn);
  const uint64_t blend    = std::max<uint64_t>(0, now-sBlend);

  for(size_t i=0; i<idSize; ++i) {
    size_t idx = d.nodeIndex[i];
    if(idx>=numBones)
      continue;
    auto smp = mix(sampleA[i],sampleB[i],a);
    if(i==0) {
      if(bs==BS_CLIMB)
        smp.position.y = trY;
      else if(bs==BS_SWIM || bs==BS_DIVE)
        smp.position.y = trY;
      else if(bs==BS_JUMP) //else if(s.isFly())
        smp.position.y = trY;
      }

    switch(hasSamples[idx]) {
      case S_None:
        hasSamples[idx] = S_Old;
        base      [idx] = smp;
        break;
      case S_Old:
        hasSamples[idx] = S_Valid;
        prev      [idx] = base[idx];
        [[fallthrough]];
      case S_Valid:
        if(blend < blendMax) {
          float a2 = float(blend)/float(blendMax);
          assert(0.f<=a2 && a2<=1.f);
          base[idx] = mix(prev[idx],smp,a2);
          } else {
          prev[idx] = smp;
          base[idx] = smp;
          }
        break;
      }
    }
  return true;
  }

void Pose::mkSkeleton(const Tempest::Matrix4x4& mt) {
  if(skeleton==nullptr)
    return;
  Matrix4x4 m = mt;
  m.translate(mkBaseTranslation());
  if(skeleton->ordered)
    implMkSkeleton(m); else
    implMkSkeleton(m,size_t(-1));
  trStamp = newSkeletonStamp();
  }

void Pose::implMkSkeleton(const Matrix4x4 &mt) {
  if(skeleton==nullptr)
    return;
  auto& nodes      = skeleton->nodes;
  auto  BIP01_HEAD = skeleton->BIP01_HEAD;
  for(size_t i=0; i<nodes.size(); ++i) {
    size_t parent = nodes[i].parent;
    auto   mat    = hasSamples[i] ? mkMatrix(base[i]) : nodes[i].tr;

    if(parent<Resources::MAX_NUM_SKELETAL_NODES)
      tr[i] = tr[parent]*mat; else
      tr[i] = mt*mat;

    if(i==BIP01_HEAD && (headRotX!=0 || headRotY!=0)) {
      Matrix4x4& m = tr[i];
      m.rotateOY(headRotY);
      m.rotateOX(headRotX);
      }
    }
  }

void Pose::implMkSkeleton(const Tempest::Matrix4x4 &mt, size_t parent) {
  if(skeleton==nullptr)
    return;
  auto& nodes = skeleton->nodes;
  for(size_t i=0;i<nodes.size();++i){
    if(nodes[i].parent!=parent)
      continue;
    auto mat = hasSamples[i] ? mkMatrix(base[i]) : nodes[i].tr;
    tr[i] = mt*mat;
    implMkSkeleton(tr[i],i);
    }
  }

const Animation::Sequence* Pose::solveNext(const AnimationSolver &solver, const Layer& lay) {
  auto sq = lay.seq;

  if((lay.bs & BS_ITEMINTERACT)==BS_ITEMINTERACT && itemUseSt!=itemUseDestSt) {
    int sA = itemUseSt, sB = itemUseSt, nextState = 0;
    if(itemUseSt<itemUseDestSt) {
      sB++;
      nextState = itemUseSt+1;
      } else {
      sB--;
      nextState = itemUseSt-1;
      }
    char scheme[64]={};
    sq->schemeName(scheme);

    const Animation::Sequence* ret = nullptr;
    if(itemUseSt>itemUseDestSt) {
      string_frm T_ID_SX_2_STAND("T_",scheme,"_S",itemUseSt,"_2_STAND");
      ret = solver.solveFrm(T_ID_SX_2_STAND);
      }

    if(ret==nullptr) {
      string_frm T_ID_Sa_2_Sb("T_",scheme,"_S",sA,"_2_S",sB);
      ret = solver.solveFrm(T_ID_Sa_2_Sb);
      }

    if(ret==nullptr && itemUseDestSt>=0) {
      // the item has no such state (ZS_READ of CoM asks for the state 1 of a map that has only S0): the character stays in the state
      // that he has reached, with its own animation, not with the last frame of the way to it
      auto stay = solver.solveNext(*sq);
      return stay!=nullptr ? stay : sq;
      }
    itemUseSt = nextState;
    return ret;
    }

  if(sq==rotation)
    return sq;

  return solver.solveNext(*sq);
  }

void Pose::addLayer(const Animation::Sequence *seq, BodyState bs, uint8_t comb, uint64_t tickCount) {
  if(seq==nullptr)
    return;
  Layer l;
  l.seq   = seq;
  l.sAnim = tickCount;
  l.bs    = bs;
  l.comb  = comb;
  lay.push_back(l);
  onAddLayer(lay.back());
  std::sort(lay.begin(),lay.end(),[](const Layer& a,const Layer& b){
    return a.seq->layer<b.seq->layer;
    });
  }

void Pose::onAddLayer(const Pose::Layer& l) {
  if(hasLayerEvents(l))
    hasEvents++;
  if(l.seq->isFly())
    isFlyCombined++;
  if(l.seq->animCls==Animation::Transition)
    hasTransitions++;
  needToUpdate = true;
  }

void Pose::onRemoveLayer(const Pose::Layer &l) {
  if(l.seq==rotation)
    rotation=nullptr;
  if(hasLayerEvents(l))
    hasEvents--;
  if(l.seq->animCls==Animation::Transition)
    hasTransitions--;
  if(l.seq->isFly())
    isFlyCombined--;

  for(auto id:l.seq->data->nodeIndex)
    if(hasSamples[id]==S_Valid)
      hasSamples[id] = S_Old;

  for(auto& lx : lay) {
    if(&lx==&l)
      break;
    lx.sBlend = lastUpdate-lx.sAnim;
    }
  }

bool Pose::hasLayerEvents(const Pose::Layer& l) {
  if(l.seq==nullptr)
    return false;
  return
      l.seq->data->events.size()>0 ||
      l.seq->data->mmStartAni.size()>0 ||
      l.seq->data->gfx.size()>0;
  }

void Pose::processEffects(Npc* npc, Interactive* mob, MdlVisual& visual, World& world,
                          uint64_t tickCount, bool sound, bool particles) {
  const uint64_t now = modelTime(tickCount);
  // Off-screen skeletons may skip bone updates while their sound is still audible.
  for(const auto& layer:lay) {
    if(sound && (npc || mob))
      layer.seq->processSfx(lastEffects,layer.sAnim,now,npc,mob);
    if(particles)
      layer.seq->processPfx(lastEffects,layer.sAnim,now,visual,world);
    }
  lastEffects = now;
  }

bool Pose::processEvents(uint64_t &barrier, uint64_t now, Animation::EvCount &ev) const {
  if(hasEvents==0) {
    barrier=now;
    return false;
    }

  const uint64_t modelBarrier = modelTime(barrier), modelNow = modelTime(now);
  for(auto& i:lay)
    i.seq->processEvents(modelBarrier,i.sAnim,modelNow,ev);
  barrier=now;
  return hasEvents>0;
  }

void Pose::setObjectMatrix(const Tempest::Matrix4x4& obj, bool sync) {
  if(pos==obj)
    return;
  pos = obj;
  if(sync)
    mkSkeleton(pos); else
    needToUpdate = true;
  }

Tempest::Vec3 Pose::animMoveSpeed(uint64_t tickCount, uint64_t dt) const {
  const uint64_t end = modelTime(tickCount);
  const uint64_t begin = modelTime(tickCount>=dt ? tickCount-dt : 0);
  tickCount = end;
  dt = end-begin;
  for(size_t i=lay.size(); i>0; ) {
    --i;
    auto& lx = lay[i];
    if(!lx.seq->data->hasMoveTr)
      continue;
    return lx.seq->speed(tickCount-lx.sAnim,dt);
    }
  return Tempest::Vec3();
  }

bool Pose::isDefParWindow(uint64_t tickCount) const {
  tickCount = modelTime(tickCount);
  for(auto& i:lay)
    if(i.seq->isDefParWindow(tickCount-i.sAnim))
      return true;
  return false;
  }

bool Pose::isDefWindow(uint64_t tickCount) const {
  tickCount = modelTime(tickCount);
  for(auto& i:lay)
    if(i.seq->isDefWindow(tickCount-i.sAnim))
      return true;
  return false;
  }

bool Pose::isDefence(uint64_t tickCount) const {
  tickCount = modelTime(tickCount);
  for(auto& i:lay) {
    if(i.bs==BS_PARADE && i.seq->isDefWindow(tickCount-i.sAnim))
      return true;
    }
  return false;
  }

bool Pose::isJumpBack(uint64_t tickCount) const {
  tickCount = modelTime(tickCount);
  for(auto& i:lay) {
    if(i.bs==BS_PARADE && i.seq->data->defWindow.empty())
      return true;
    if(i.bs==BS_PARADE && i.seq->isDefWindow(tickCount-i.sAnim))
      return true;
    }
  return false;
  }

bool Pose::isJumpAnim() const {
  for(auto& i:lay) {
    if(i.bs!=BS_JUMP || i.seq->animCls!=Animation::Transition)
      continue;
    return true;
    }
  return false;
  }

bool Pose::isJumpStartAnim() const {
  for(auto& i:lay) {
    if(i.bs!=BS_JUMP || i.seq->animCls!=Animation::Transition)
      continue;
    // "T_JUMP_2_STAND", "T_JUMPUP_2_STAND": the part before "_2_" is a jump, the animation lands
    const std::string_view name = i.seq->name;
    const size_t           to   = name.find("_2_");
    if(to!=std::string_view::npos && name.substr(0,to).find("JUMP")!=std::string_view::npos)
      continue;
    return true;
    }
  return false;
  }

bool Pose::isFlyAnim() const {
  return isFlyCombined>0;
  }

bool Pose::isStanding() const {
  if(lay.size()!=1 || lay[0].seq->animCls==Animation::Transition)
    return false;
  auto& s = *lay[0].seq;
  if(s.isIdle())
    return true;
  // check common idle animations
  return s.name=="S_FISTRUN"  || s.name=="S_MAGRUN"  ||
         s.name=="S_1HRUN"    || s.name=="S_BOWRUN"  ||
         s.name=="S_2HRUN"    || s.name=="S_CBOWRUN" ||
         s.name=="S_RUN"      || s.name=="S_WALK"    ||
         s.name=="S_FISTWALK" || s.name=="S_MAGWALK" ||
         s.name=="S_1HWALK"   || s.name=="S_BOWWALK" ||
         s.name=="S_2HWALK"   || s.name=="S_CBOWWALK";
  }

bool Pose::isPrehit(uint64_t now) const {
  now = modelTime(now);
  for(auto& i:lay)
    if(i.seq->isPrehit(i.sAnim,now))
      return true;
  return false;
  }

bool Pose::isAttackAnim() const {
  for(auto& i:lay)
    if(i.seq->isAttackAnim())
      return true;
  return false;
  }

bool Pose::isIdle() const {
  for(auto& i:lay)
    if(!i.seq->isIdle())
      return false;
  return true;
  }

bool Pose::isInAnim(std::string_view sq) const {
  for(auto& i:lay)
    if(i.seq->name==sq)
      return true;
  return false;
  }

bool Pose::isInAnim(const Animation::Sequence *sq) const {
  for(auto& i:lay)
    if(i.seq==sq)
      return true;
  return false;
  }

bool Pose::hasAnim() const {
  return lay.size()>0;
  }

uint64_t Pose::animationTotalTime() const {
  uint64_t ret=0;
  for(auto& i:lay)
    ret = std::max(ret,uint64_t(i.seq->totalTime()));
  return worldDuration(ret);
  }

uint64_t Pose::atkTotalTime() const {
  uint16_t comboLen = combo.len();
  uint64_t ret=0;
  for(auto& i:lay)
    ret = std::max(ret,uint64_t(i.seq->atkTotalTime(comboLen)));
  return worldDuration(ret);
  }

const Animation::Sequence* Pose::continueCombo(const AnimationSolver &solver, const Animation::Sequence *sq,
                                               BodyState bs, uint64_t tickCount) {
  tickCount = modelTime(tickCount);
  if(sq==nullptr)
    return nullptr;

  Layer* prev = nullptr;
  for(auto& i:lay)
    if(i.seq->layer==sq->layer) {
      prev = &i;
      break;
      }

  if(prev==nullptr) {
    combo = ComboState();
    return nullptr;
    }

  auto&    d     = *prev->seq->data;
  uint64_t t     = tickCount-prev->sAnim;
  size_t   id    = combo.len()*2;

  if(0==d.defWindow.size() || 0==d.defHitEnd.size()) {
    if(!implStartAnim(solver,sq,prev->comb,bs,Pose::NoHint,tickCount))
      return nullptr;
    combo = ComboState();
    return sq;
    }

  if(sq->data->defHitEnd.size()==0) {
    // hit -> block
    implStartAnim(solver,sq,prev->comb,bs,Pose::Force,tickCount);
    combo = ComboState();
    return sq;
    }

  if(id+1>=d.defWindow.size()) {
    combo.setBreak();
    return nullptr;
    }

  if(!(d.defWindow[id+0]<t && t<=d.defWindow[id+1])) {
    if(prev->seq->name==sq->name && sq->data->defHitEnd.size()>0)
      combo.setBreak();
    return nullptr;
    }

  if(combo.isBreak())
    return nullptr;

  if(prev->seq->name!=sq->name) {
    implStartAnim(solver,sq,prev->comb,bs,Pose::Force,tickCount);
    combo = ComboState();
    return sq;
    }

  if(combo.len()<d.defHitEnd.size())
    prev->sAnim = tickCount - d.defHitEnd[combo.len()];
  combo.incLen();
  return prev->seq;
  }

uint16_t Pose::comboLength() const {
  return combo.len();
  }

const Tempest::Matrix4x4 Pose::rootNode() const {
  size_t id = 0;
  if(skeleton->rootNodes.size())
    id = skeleton->rootNodes[0];

  const auto& nodes = skeleton->nodes;
  if(id>=nodes.size())
    return Matrix4x4::mkIdentity();

  auto ret = hasSamples[id] ? mkMatrix(base[id]) : nodes[id].tr;
  return ret;
  }

const Matrix4x4 Pose::rootBone() const {
  size_t id = 0;
  if(skeleton->rootNodes.size())
    id = skeleton->rootNodes[0];
  return tr[id];
  }

const Tempest::Matrix4x4& Pose::bone(size_t id) const {
  return tr[id];
  }

size_t Pose::boneCount() const {
  return numBones;
  }

size_t Pose::findNode(std::string_view b) const {
  if(skeleton!=nullptr)
    return skeleton->findNode(b);
  return size_t(-1);
  }

void Pose::setHeadRotation(float dx, float dz) {
  headRotX = dx;
  headRotY = dz;
  }

Vec2 Pose::headRotation() const {
  return Vec2(headRotX,headRotY);
  }

void Pose::setAnimRotate(const AnimationSolver &solver, Npc &npc, WeaponState fightMode, AnimationSolver::TurnType turn, int dir) {
  const Animation::Sequence *sq = nullptr;
  if(dir==0) {
    if(rotation!=nullptr) {
      if(stopAnim(rotation->name))
        rotation = nullptr;
      }
    return;
    }
  if(bodyState()!=BS_STAND)
    return;

  enum AnimationSolver::Anim ani;
  if(turn==AnimationSolver::TurnType::Whirl) {
    ani = (dir<0)?AnimationSolver::Anim::WhirlL:AnimationSolver::Anim::WhirlR;
    } else {
    ani = (dir<0)?AnimationSolver::Anim::RotL:AnimationSolver::Anim::RotR;
    }

  sq = solver.solveAnim(ani,fightMode,npc.walkMode(),*this);
  if(rotation!=nullptr) {
    if(sq!=nullptr && rotation->name==sq->name)
      return;
    if(!stopAnim(rotation->name))
      return;
    }
  if(sq==nullptr)
    return;
  if(startAnim(solver,sq,0,BS_FLAG_FREEHANDS,Pose::NoHint,npc.world().tickCount())) {
    rotation = sq;
    return;
    }
  }

const Animation::Sequence* Pose::setAnimItem(const AnimationSolver &solver, Npc &npc, std::string_view scheme, int state) {
  string_frm T_ID_STAND_2_S0("T_",scheme,"_STAND_2_S0");
  const Animation::Sequence *sq = solver.solveFrm(T_ID_STAND_2_S0);
  if(startAnim(solver,sq,0,BS_ITEMINTERACT,Pose::NoHint,npc.world().tickCount())) {
    itemUseSt     = 0;
    itemUseDestSt = state;
    return sq;
    }
  return nullptr;
  }

bool Pose::stopItemStateAnim(const AnimationSolver& solver, uint64_t tickCount) {
  return implStopItemStateAnim(solver,modelTime(tickCount));
  }

bool Pose::implStopItemStateAnim(const AnimationSolver& solver, uint64_t tickCount) {
  itemUseDestSt = -1;
  for(size_t k=0; k<lay.size(); ) {
    auto& i = lay[k];
    if(i.bs!=BS_ITEMINTERACT) {
      ++k;
      continue;
      }
    auto next = itemUseSt>=0 ? solveNext(solver,i) : nullptr;
    if(next!=nullptr) {
      onRemoveLayer(i);
      i.seq   = next;
      i.sAnim = tickCount;
      onAddLayer(i);
      ++k;
      continue;
      }
    // There is no animation that leaves the state (T_<scheme>_S0_2_STAND is not in the script of the model, the mods have their own
    // items): the character must not stay in it for ever, he would not be able to walk.
    onRemoveLayer(i);
    lay.erase(lay.begin()+std::ptrdiff_t(k));
    itemUseSt = -1;
    }
  return true;
  }

const Matrix4x4* Pose::transform() const {
  return tr;
  }

Vec3 Pose::mkBaseTranslation() {
  if(numBones==0)
    return Vec3();

  auto  b0 = rootNode();

  float dx = b0.at(3,0);
  float dy = 0;
  float dz = b0.at(3,2);

  if((flag&NoTranslation)==NoTranslation) {
    dy = b0.at(3,1);
    // dy = b0.at(3,1) - translateY();
    }

  return Vec3(-dx,-dy,-dz);
  }

template<class T, class F>
void Pose::removeIf(T &t, F f) {
  size_t ret=0;
  for(size_t i=0;i<t.size();++i) {
    if( !f(t[i]) ) {
      if(ret!=i)
        t[ret] = t[i];
      ret++;
      }
    }
  t.resize(ret);
  }
