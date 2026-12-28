#include "worldobjects.h"

#include "game/serialize.h"
#include "world/objects/itemtorchburning.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/objects/interactive.h"
#include "world/objects/vob.h"
#include "world/collisionzone.h"
#include "world/triggers/cscamera.h"
#include "world/triggers/pfxcontroller.h"
#include "world/triggers/triggerworldstart.h"
#include "world/triggers/abstracttrigger.h"
#include "world.h"
#include "utils/workers.h"
#include "utils/dbgpainter.h"
#include "utils/fileext.h"
#include "gothic.h"

#include <Tempest/Painter>
#include <Tempest/Application>
#include <Tempest/Log>

using namespace Tempest;

int32_t WorldObjects::MobStates::stateByTime(gtime t) const {
  t = t.timeInDay();
  for(size_t i=routines.size(); i>0; ) {
    --i;
    if(routines[i].time<=t) {
      return routines[i].state;
      }
    }
  if(routines.size()>0)
    return routines.back().state;
  return 0;
  }

void WorldObjects::MobStates::save(Serialize& fout) {
  fout.write(curState,scheme);
  fout.write(uint32_t(routines.size()));
  for(auto& i:routines) {
    fout.write(i.time,i.state);
    }
  }

void WorldObjects::MobStates::load(Serialize& fin) {
  fin.read(curState,scheme);
  uint32_t sz=0;
  fin.read(sz);
  routines.resize(sz);
  for(auto& i:routines) {
    fin.read(i.time,i.state);
    }
  }

WorldObjects::SearchOpt::SearchOpt(float rangeMin, float rangeMax, float azi, TargetCollect collectAlgo, TargetType collectType, WorldObjects::SearchFlg flags)
  :rangeMin(rangeMin),rangeMax(rangeMax),azi(azi),collectAlgo(collectAlgo),collectType(collectType),flags(flags) {
  }

WorldObjects::WorldObjects(World& owner):owner(owner){
  npcNear.reserve(512);
  }

WorldObjects::~WorldObjects() {
  }

void WorldObjects::load(Serialize &fin) {
  {
  uint16_t v = 0;
  fin.requireEntry("worlds/",fin.worldName(),"/version");
  fin.read(v);
  if(v<Serialize::Version::MinVersion || v>Serialize::Version::Current)
    throw SaveGameError("the world '"+std::string(fin.worldName())+"' of the save-game has an unsupported version: "+std::to_string(v));
  fin.setVersion(v);
  }
  itemArr.clear();
  items.clear();

  uint32_t sz = fin.directorySize("worlds/",fin.worldName(),"/npc/");
  npcArr.resize(sz);
  for(size_t i=0; i<sz; ++i)
    npcArr[i] = std::make_unique<Npc>(owner,size_t(-1),"");
  for(size_t i=0; i<npcArr.size(); ++i) {
    npcArr[i]->load(fin,i,"/npc/");
    }

  if(fin.version()>50) {
    sz = fin.directorySize("worlds/",fin.worldName(),"/npc_invalid/");
    npcInvalid.resize(sz);
    for(size_t i=0; i<npcInvalid.size(); ++i)
      npcInvalid[i] = std::make_unique<Npc>(owner,size_t(-1),"");
    for(size_t i=0; i<npcInvalid.size(); ++i)
      npcInvalid[i]->load(fin,i,"/npc_invalid/");
    }

  fin.requireEntry("worlds/",fin.worldName(),"/items");
  fin.read(sz);
  for(size_t i=0; i<sz; ++i) {
    auto it = std::make_unique<Item>(owner,fin,Item::T_World);
    itemArr.emplace_back(std::move(it));
    items.add(itemArr.back().get());
    }

  for(auto& i:rootVobs)
    i->loadVobTree(fin);

  fin.requireEntry("worlds/",fin.worldName(),"/triggerEvents");
  fin.read(sz);
  triggerEvents.resize(sz);
  for(auto& i:triggerEvents)
    i.load(fin);

  fin.requireEntry("worlds/",fin.worldName(),"/routines");
  fin.read(sz);
  routines.resize(sz);
  for(auto& i:routines)
    i.load(fin);

  // Optional, independently versioned entry: older saves have no objects
  // inserted by Wld_InsertObject. Keep these out of the ZEN vob ID table.
  scriptObjects.clear();
  if(fin.setEntry("worlds/",fin.worldName(),"/scriptObjects")) {
    uint32_t version = 0;
    fin.read(version);
    if(version==1) {
      fin.read(sz);
      for(uint32_t i=0; i<sz; ++i) {
        std::string visual;
        Tempest::Matrix4x4 transform;
        fin.read(visual,transform);
        addScriptObject(visual,transform);
        }
      }
    }

  for(auto& i:interactiveObj)
    i->postValidate();
  for(auto& i:npcArr)
    i->postValidate();
  }

void WorldObjects::save(Serialize &fout) {
  fout.setEntry("worlds/",fout.worldName(),"/version");
  fout.write(Serialize::Version::Current);

  for(size_t i=0; i<npcArr.size(); ++i)
    npcArr[i]->save(fout,i,"/npc/");
  for(size_t i=0; i<npcInvalid.size(); ++i)
    npcInvalid[i]->save(fout,i,"/npc_invalid/");

  fout.setEntry("worlds/",fout.worldName(),"/items");
  fout.write(uint32_t(itemArr.size()));
  for(auto& i:itemArr)
    i->save(fout);

  fout.setEntry("worlds/",fout.worldName(),"/mobsi");
  for(auto& i:rootVobs)
    i->saveVobTree(fout);

  fout.setEntry("worlds/",fout.worldName(),"/triggerEvents");
  fout.write(uint32_t(triggerEvents.size()));
  for(auto& i:triggerEvents)
    i.save(fout);

  fout.setEntry("worlds/",fout.worldName(),"/routines");
  fout.write(uint32_t(routines.size()));
  for(auto& i:routines)
    i.save(fout);

  fout.setEntry("worlds/",fout.worldName(),"/scriptObjects");
  fout.write(uint32_t(1),uint32_t(scriptObjects.size()));
  for(auto& i:scriptObjects)
    fout.write(i.visual,i.object->transform());
  }

void WorldObjects::tick(uint64_t dt, uint64_t dtPlayer) {
  auto passive=std::move(sndPerc);
  sndPerc.clear();

  bool needSort = false;
  for(size_t i=1; i<npcArr.size(); ++i) {
    auto& a = npcArr[i-1];
    auto& b = npcArr[i-0];
    if(a->handle().id>b->handle().id) {
      needSort = true;
      break;
      }
    }

  if(needSort) {
    std::sort(npcArr.begin(),npcArr.end(),[](std::unique_ptr<Npc>& a, std::unique_ptr<Npc>& b){
      return a->handle().id<b->handle().id;
      });
    }

  auto       camera  = Gothic::inst().camera();
  const bool freeCam = (camera!=nullptr && camera->isFree());
  const auto pl      = owner.player();
  for(size_t i=0; i<npcArr.size(); ++i) {
    auto& npc = *npcArr[i];
    uint64_t d = (pl==&npc ? dtPlayer : dt);
    if(freeCam && pl==&npc)
      continue;
    npc.tick(d);
    }

  for(auto& i:routines) {
    auto s = i.stateByTime(owner.time());
    if(s!=i.curState) {
      setMobState(i.scheme,s);
      i.curState = s;
      }
    }

  collisionZn.erase(std::remove_if(collisionZn.begin(), collisionZn.end(), [](CollisionZone* b){
    return b==nullptr;
    }), collisionZn.end());

  for(CollisionZone* z:collisionZn)
    z->tick(dt);

  for(auto& i:interactiveObj)
    i->tick(dt);

  for(auto i:triggersTk)
    i->tick(dt);

  tickTriggers(dt);

  bullets.remove_if([](Bullet& b){
    return b.isFinished();
    });

  for(size_t i=0; i<effects.size();) {
    if(effects[i].timeUntil<owner.tickCount()) {
      effects[i].eff.setActive(false);
      effects[i] = std::move(effects.back());
      effects.pop_back();
      } else {
      effects[i].eff.tick(dt);
      ++i;
      }
    }

  npcNear.clear();
  //const int   PERC_DIST_INTERMEDIAT = 1000;
  const float nearDist              = 3000*3000;
  const float farDist               = 6000*6000;

  auto cpos  = camera!=nullptr ? camera->originLwc() : Vec3();
  auto plPos = pl!=nullptr ? pl->position() : cpos;

  // the players of the other games are in the world too: the characters near them are alive
  std::vector<Npc*> remote;
  for(auto& i:npcArr)
    if(i->isRemotePlayer())
      remote.push_back(i.get());

  for(auto& i:npcArr) {
    float dist = (i->position()-plPos).quadLength();
    for(auto* r:remote)
      dist = std::min(dist,(i->position()-r->position()).quadLength());
    if(dist<nearDist){
      npcNear.push_back(i.get());
      // not the cached player: the control of a spell hands the player over in the middle of the tick of the npcs
      if(!i->isPlayer())
        i->setProcessPolicy(NpcProcessPolicy::AiNormal);
      } else
    if(dist<farDist) {
      i->setProcessPolicy(NpcProcessPolicy::AiFar);
      } else {
      i->setProcessPolicy(NpcProcessPolicy::AiFar2);
      }
    // debug
    // if(i.get()!=pl)
    //   i->setProcessPolicy(NpcProcessPolicy::AiFar2);
    }
  tickNear(dt);

  if(pl==nullptr)
    return;

  for(auto& ptr:npcNear) {
    Npc& i = *ptr;
    if(i.isPlayer() || i.isDead() || i.isPuppet())
      continue;
    // Pedro after his treason waits at TOT, in the rock of the caves of the ritual forest: he noticed the hero through the stone and talked from it
    if(i.isAtDeadPoint()) {
      static uint64_t lastLog = 0;
      if(owner.tickCount()>=lastLog+10000) {
        lastLog = owner.tickCount();
        Log::d("[",i.displayName().data(),"] is parked at the dead point, the player is not noticed");
        }
      continue;
      }

    const uint64_t percNextTime = i.percNextTime();
    if(percNextTime<=owner.tickCount()) {
      i.perceptionProcess(*pl);
      // the others notice the players of the other games like the player of this one
      for(auto* r:remote) {
        if(r==&i || r->isDead() || (i.position()-r->position()).quadLength()>=nearDist)
          continue;
        i.perceptionProcess(*r);
        }
      }

    if(i.processPolicy()==NpcProcessPolicy::AiNormal) {
      for(auto& r:passive)
        passivePerceptionProcess(r, *ptr, *pl);
      }
    }
  }

uint32_t WorldObjects::npcId(const Npc *ptr) const {
  if(ptr==nullptr)
    return uint32_t(-1);
  for(size_t i=0;i<npcArr.size();++i)
    if(npcArr[i].get()==ptr)
      return uint32_t(i);
  return uint32_t(-1);
  }

uint32_t WorldObjects::itmId(const void *ptr) const {
  for(size_t i=0;i<itemArr.size();++i)
    if(&itemArr[i]->handle()==ptr)
      return uint32_t(i);
  return uint32_t(-1);
  }

uint32_t WorldObjects::mobsiId(const void* ptr) const {
  uint32_t ret=0;
  for(auto& i:interactiveObj) {
    if(i==ptr)
      return ret;
    ++ret;
    }
  return uint32_t(-1);
  }

Npc* WorldObjects::addNpc(size_t npcInstance, std::string_view at) {
  Npc* npc = new Npc(owner,npcInstance,at);
  if(auto pos = npc->currentTaPoint()) {
    // the point of the script also when somebody already stands there: the vanilla looks for a free place right beside it. The next free
    // way-point can be 8 meters away: packs of monsters appeared apart from each other and walked back to their place
    npc->setPosition  (pos->position() );
    npc->setDirection (pos->direction());
    npc->attachToPoint(pos);
    npc->updateTransform();
    owner.script().invokeRefreshAtInsert(*npc);
    npcArr.emplace_back(npc);
    } else {
    const auto* sym = owner.script().findSymbol(npcInstance);
    Log::e("addNpc: ", npcInstance, " (", (sym!=nullptr ? sym->name() : "nullptr" ), ") has invalid spawnpoint (", at, ")");
    auto& point = owner.deadPoint();
    npc->attachToPoint(nullptr);
    npc->setPosition(point.position());
    npc->updateTransform();
    npcInvalid.emplace_back(npc);
    }

  return npc;
  }

Npc* WorldObjects::addNpc(size_t npcInstance, const Vec3& pos) {
  auto point = owner.findWayPoint(pos);
  if(point==nullptr) {
    point = owner.findFreePoint(pos, "");
    }

  auto pstr  = point==nullptr ? "" : point->name; // vanilla assign some point to all npc's
  Npc* npc   = new Npc(owner,npcInstance,pstr);
  npc->setPosition  (pos.x,pos.y,pos.z);
  npc->updateTransform();
  owner.script().invokeRefreshAtInsert(*npc);

  npcArr.emplace_back(npc);
  return npc;
  }

Npc* WorldObjects::insertPlayer(std::unique_ptr<Npc> &&npc, std::string_view at) {
  auto pos = owner.findPoint(at);
  if(pos==nullptr) {
    Log::e("insertPlayer: invalid waypoint, using fallback");
    // freemine.zen
    pos = &owner.startPoint();
    }

  if(pos->isLocked()) {
    auto p = owner.findNextPoint(*pos);
    if(p)
      pos=p;
    }
  npc->setPosition  (pos->groundPos  );
  npc->setDirection (pos->direction());
  npc->attachToPoint(pos);
  npc->updateTransform();
  npcArr.emplace_back(std::move(npc));
  return npcArr.back().get();
  }

std::unique_ptr<Npc> WorldObjects::takeNpc(const Npc* ptr) {
  for(size_t i=0; i<npcArr.size(); ++i){
    auto& npc=*npcArr[i];
    if(&npc==ptr){
      auto ret=std::move(npcArr[i]);
      npcArr.erase(npcArr.begin() + int32_t(i));
      return ret;
      }
    }
  return nullptr;
  }

Npc* WorldObjects::addNpcRemote(size_t npcInstance, const Vec3& pos, uint32_t uid, bool puppet) {
  auto point = owner.findWayPoint(pos);
  if(point==nullptr)
    point = owner.findFreePoint(pos, "");
  auto pstr = point==nullptr ? "" : point->name;

  // the number of the constructor is not used: the number is the one of the other game, or one of the mods
  setUidMods(true);
  Npc* npc = new Npc(owner,npcInstance,pstr);
  setUidMods(false);
  if(uid!=0) {
    npc->setUid(uid);
    if(uid<0x80000000u && uid>=npcUidCounter)
      npcUidCounter = uid+1;
    }
  if(puppet)
    npc->setPuppet(true);
  npc->setPosition(pos.x,pos.y,pos.z);
  npc->updateTransform();
  // the script of insert starts the routine of the character, a puppet is driven from outside
  if(!puppet)
    owner.script().invokeRefreshAtInsert(*npc);

  npcArr.emplace_back(npc);
  return npc;
  }

std::vector<WorldObjects::ShotRecord> WorldObjects::takeShots() {
  shotLogging = true;
  std::vector<ShotRecord> ret;
  ret.swap(shotLog);
  return ret;
  }

void WorldObjects::setLastShotOrigin(uint32_t uid) {
  if(!shotLog.empty() && shotLog.back().origin==0)
    shotLog.back().origin = uid;
  }

Bullet* WorldObjects::shootRemote(const Item& itm, const Vec3& pos, const Vec3& vel) {
  if(itm.isSpellOrRune())
    return nullptr;   // spells have scripts, they are made only where they are cast
  const float l = vel.length();
  if(l<=0.f)
    return nullptr;
  shotReplay = true;
  auto& b = shootBullet(itm,pos,vel,0,l);
  shotReplay = false;
  return &b;
  }

void WorldObjects::forEachTrigger(const std::function<void(AbstractTrigger&)>& f) {
  for(auto* i:triggers)
    if(i!=nullptr)
      f(*i);
  }

Npc* WorldObjects::npcByUid(uint32_t uid) {
  auto h = npcUidHint.find(uid);
  if(h!=npcUidHint.end() && h->second<npcArr.size() && npcArr[h->second]->uid()==uid)
    return npcArr[h->second].get();

  for(size_t i=0; i<npcArr.size(); ++i) {
    if(npcArr[i]->uid()!=uid)
      continue;
    npcUidHint[uid] = i;
    return npcArr[i].get();
    }
  return nullptr;
  }

void WorldObjects::removeNpc(Npc& npc) {
  auto ptr = takeNpc(&npc);
  if(ptr==nullptr)
    return;
  auto& point = owner.deadPoint();
  npc.attachToPoint(nullptr);
  npc.setPosition(point.position());
  npc.updateTransform();
  npcRemoved.emplace_back(std::move(ptr));
  }

void WorldObjects::tickNear(uint64_t /*dt*/) {
  for(Npc* i:npcNear) {
    // the box of the character once for all the zones (it was made again for every zone, every frame); a callback of a zone
    // can move the character, the box is made again after it
    Tempest::Vec3 center, halfSize;
    CollisionZone::box(*i,center,halfSize);
    // note collisionZn might be changed by callbacks - need to be careful
    for(size_t r=0; r<collisionZn.size(); ++r) {
      CollisionZone* z = collisionZn[r];
      if(z!=nullptr && z->checkBox(center,halfSize)) {
        z->onIntersect(*i);
        CollisionZone::box(*i,center,halfSize);
        }
      }
    }
  }

void WorldObjects::triggerEvent(const TriggerEvent &e) {
  triggerEvents.push_back(e);
  }

void WorldObjects::tickTriggers(uint64_t /*dt*/) {
  execDelayedEvents();

  auto evt = std::move(triggerEvents);
  triggerEvents.clear();

  for(auto& e:evt)
    owner.execTriggerEvent(e);
  }

void WorldObjects::execDelayedEvents() {
  auto def = std::move(triggersDef);
  triggersDef.clear();
  for(auto i:def) {
    i->processDelayedEvents();
    if(i->hasDelayedEvents())
      triggersDef.push_back(i);
    }
  }

bool WorldObjects::execTriggerEvent(const TriggerEvent& e) {
  bool emitted=false;

  for(auto& i:triggers) {
    auto& t = *i;
    if(t.name()!=e.target)
      continue; // NOTE: trigger name is not unique - more then one trigger can be activated
    t.processEvent(e);
    emitted = true;
    }

  return emitted;
  }

void WorldObjects::updateAnimation(uint64_t dt) {
  static bool doAnim=true;
  if(!doAnim)
    return;
  if(dt==0)
    return;
  // The LOD of the animation: the skeleton of a character far away or out of the view is made less often (the bones and their
  // upload to the GPU were the most of the animation and ~8% of the main thread in a city of CoM: every character, every frame).
  // The events, the sounds, the effects and the moves go on every frame; a character that comes into the view is made at once
  // (its time is over); the player, a fight, a drawn weapon and a moving character: every frame.
  const auto* camera = Gothic::inst().camera();
  const bool  lodOn  = camera!=nullptr && !camera->isFree();
  const auto  vp     = lodOn ? camera->viewProj() : Tempest::Matrix4x4::mkIdentity();
  const auto  cpos   = lodOn ? camera->originLwc() : Tempest::Vec3();
  Workers::parallelTasks(npcArr,[dt,lodOn,&vp,cpos](std::unique_ptr<Npc>& i){
    uint64_t lod = 0;
    if(lodOn && i->allowsAnimationLod()) {
      const auto  p  = i->position();
      const float d2 = (p-cpos).quadLength();
      if(d2>8.f*100.f*8.f*100.f) {
        Tempest::Vec4 v(p.x,p.y+100.f,p.z,1.f);
        vp.project(v);
        // in the view, with a margin for the size of the character and the turn of the camera
        const float m       = v.w*1.3f+300.f;
        const bool  visible = v.w>-300.f && std::abs(v.x)<=m && std::abs(v.y)<=m;
        if(!visible)
          lod = 500;
        else if(d2>60.f*100.f*60.f*100.f)
          lod = 100;
        else if(d2>25.f*100.f*25.f*100.f)
          lod = 50;
        }
      }
    i->updateAnimation(dt,false,lod);
    });
  interactiveObj.parallelFor([dt](Interactive& i){
    i.updateAnimation(dt);
    });
  }

bool WorldObjects::isTargeted(Npc& dst) {
  std::atomic_flag flg = ATOMIC_FLAG_INIT;
  Workers::parallelFor(npcArr,[&dst,&flg](std::unique_ptr<Npc>& i) {
    if(isTargetedBy(*i,dst))
      flg.test_and_set();
    });
  return flg.test_and_set();
  }

bool WorldObjects::isTargetedBy(Npc& npc, Npc& dst) {
  if(npc.target()!=&dst)
    return false;
  if(npc.processPolicy()!=NpcProcessPolicy::AiNormal || npc.weaponState()==WeaponState::NoWeapon)
    return false;
  if(!npc.isAttack())
    return false;
  return true;
  }

Npc *WorldObjects::findHero() {
  for(auto& i:npcArr){
    if(i->processPolicy()==NpcProcessPolicy::Player)
      return i.get();
    }
  return nullptr;
  }

Npc *WorldObjects::findNpcByInstance(size_t instance, size_t n) {
  for(auto& i:npcArr) {
    if(i->handle().symbol_index()==instance) {
      if(n==0)
        return i.get();
      --n;
      }
    }
  return nullptr;
  }

Item* WorldObjects::findItemByInstance(size_t instance, size_t n) {
  for(auto& i:itemArr) {
    if(i->handle().symbol_index()==instance) {
      if(n==0)
        return i.get();
      --n;
      }
    }
  return nullptr;
  }

void WorldObjects::detectNpcNear(const std::function<void(Npc&)>& f) {
  for(auto& i:npcNear)
    f(*i);
  }

void WorldObjects::detectNpc(const float x, const float y, const float z,
                             const float r, const std::function<void(Npc&)>& f) {
  float maxDist=r*r;
  for(auto& i:npcArr) {
    auto qDist = (i->position()-Vec3(x,y,z)).quadLength();
    if(qDist<maxDist)
      f(*i);
    }
  }

void WorldObjects::detectItem(const float x, const float y, const float z,
                              const float r, const std::function<void(Item&)>& f) {
  float maxDist=r*r;
  for(auto& i:itemArr) {
    auto qDist = (i->position()-Vec3(x,y,z)).quadLength();
    if(qDist<maxDist)
      f(*i);
    }
  }

void WorldObjects::addTrigger(AbstractTrigger* tg) {
  triggers.emplace_back(tg);
  }

void WorldObjects::enableDefTrigger(AbstractTrigger& t) {
  for(auto& i:triggersDef)
    if(i==&t)
      return;
  triggersDef.push_back(&t);
  }

void WorldObjects::dropTriggerEvents() {
  triggerEvents.clear();
  }

bool WorldObjects::triggerOnStart(bool firstTime) {
  bool ret = false;
  TriggerEvent evt("","",firstTime ? TriggerEvent::T_StartupFirstTime : TriggerEvent::T_Startup);
  for(auto& i:triggers) {
    if(auto ts = dynamic_cast<TriggerWorldStart*>(i)) {
      ts->processEvent(evt);
      ret = true;
      }
    }
  return ret;
  }

void WorldObjects::enableTicks(AbstractTrigger& t) {
  for(auto& i:triggersTk)
    if(i==&t)
      return;
  triggersTk.push_back(&t);
  }

void WorldObjects::disableTicks(AbstractTrigger& t) {
  for(auto& i:triggersTk)
    if(i==&t) {
      i = triggersTk.back();
      triggersTk.pop_back();
      return;
      }
  }

void WorldObjects::setCurrentCs(CsCamera* cs) {
  currentCsCamera = cs;
  }

CsCamera* WorldObjects::currentCs() const {
  return currentCsCamera;
  }

void WorldObjects::enableCollizionZone(CollisionZone& z) {
  collisionZn.push_back(&z);
  }

void WorldObjects::disableCollizionZone(CollisionZone& z) {
  for(auto& i:collisionZn)
    if(i==&z) {
      i = nullptr;
      return;
      }
  }

void WorldObjects::runEffect(Effect&& ex) {
  ex.setBullet(nullptr,owner);

  EffectState e;
  e.eff       = std::move(ex);
  e.timeUntil = owner.tickCount()+e.eff.effectPrefferedTime();
  effects.push_back(std::move(e));
  }

void WorldObjects::stopEffect(const VisualFx& vfx) {
  for(auto& i:npcArr)
    i->stopEffect(vfx);
  }

Item* WorldObjects::addItem(const zenkit::VItem& vob) {
  size_t inst = owner.script().findSymbolIndex(vob.instance);
  Item*  it   = addItem(inst,"");
  if(it==nullptr)
    return nullptr;
  auto m = Tempest::Matrix4x4(vob.rotation.columns[0].x, vob.rotation.columns[1].x, vob.rotation.columns[2].x, vob.position.x,
                              vob.rotation.columns[0].y, vob.rotation.columns[1].y, vob.rotation.columns[2].y, vob.position.y,
                              vob.rotation.columns[0].z, vob.rotation.columns[1].z, vob.rotation.columns[2].z, vob.position.z,
                              0, 0, 0, 1);
  it->setObjMatrix(m);
  return it;
  }

std::unique_ptr<Item> WorldObjects::takeItem(Item &it) {
  for(auto& i:itemArr)
    if(i.get()==&it){
      auto ret=std::move(i);
      i = std::move(itemArr.back());
      itemArr.pop_back();
      items.del(ret.get());
      ret->setPhysicsDisable();
      onItemRemoved(*ret);
      return ret;
      }
  return nullptr;
  }

void WorldObjects::removeItem(Item &it) {
  if(auto ptr=takeItem(it)){
    (void)ptr;
    }
  }

size_t WorldObjects::hasItems(std::string_view tag, size_t itemCls) {
  for(auto& i:interactiveObj)
    if(i->tag()==tag) {
      return i->inventory().itemCount(itemCls);
      }
  return 0;
  }

void WorldObjects::onItemRemoved(const Item& itm) {
  for(auto& i:npcArr)
    i->onWldItemRemoved(itm);
  owner.script().onWldItemRemoved(itm);
  }

Bullet& WorldObjects::shootBullet(const Item& itmId, const Vec3& pos, const Vec3& dir, float tgRange, float speed) {
  bullets.emplace_back(owner,itmId,pos);
  auto& b = bullets.back();

  const float rgnBias = 0.f;
  const float l = dir.length();
  if(shotLogging && !shotReplay && !itmId.isSpellOrRune()) {
    ShotRecord s;
    s.item  = itmId.clsId();
    s.pos   = pos;
    s.vel   = dir*speed/l;
    s.range = tgRange;
    if(shotLog.size()>=256)
      shotLog.erase(shotLog.begin());
    shotLog.push_back(s);
    }
  b.setDirection(dir*speed/l);
  b.setTargetRange(tgRange + rgnBias);
  return b;
  }

Item *WorldObjects::addItem(size_t itemInstance, std::string_view at) {
  Item* item = nullptr;
  Tempest::Vec3 pos;
  Tempest::Vec3 dir;
  const WayPoint* waypoint = owner.findPoint(at);

  if(waypoint != nullptr) {
    pos = waypoint->position();
    dir = waypoint->direction();
    }

  item = addItem(itemInstance, pos, dir);
  return item;
  }

Item* WorldObjects::addItem(size_t itemInstance, const Tempest::Vec3& pos) {
  return addItem(itemInstance, pos, {0,0,0});
  }

Item* WorldObjects::addItem(size_t itemInstance, const Tempest::Vec3& pos, const Tempest::Vec3& dir) {
  if(itemInstance==size_t(-1))
    return nullptr;

  std::unique_ptr<Item> ptr{new Item(owner,itemInstance,Item::T_World)};
  auto* it=ptr.get();
  itemArr.emplace_back(std::move(ptr));
  items.add(itemArr.back().get());

  it->setPosition (pos.x, pos.y, pos.z);
  it->setDirection(dir.x, dir.y, dir.z);

  return it;
  }

Item* WorldObjects::addItemDyn(size_t itemInstance, const Tempest::Matrix4x4& pos, size_t ownerNpc) {
  //size_t ItLsTorchburned  = owner.script().findSymbolIndex("ItLsTorchburned");
  size_t ItLsTorchburning = owner.script().findSymbolIndex("ItLsTorchburning");

  if(itemInstance==size_t(-1))
    return nullptr;

  std::unique_ptr<Item> ptr;
  if(itemInstance==ItLsTorchburning)
    ptr.reset(new ItemTorchBurning(owner,itemInstance,Item::T_WorldDyn)); else
    ptr.reset(new Item(owner,itemInstance,Item::T_WorldDyn));

  auto* it=ptr.get();
  it->handle().owner = ownerNpc==size_t(-1) ? 0 : int32_t(ownerNpc);
  itemArr.emplace_back(std::move(ptr));
  items.add(itemArr.back().get());

  it->setObjMatrix(pos);

  return it;
  }

void WorldObjects::addInteractive(Interactive* obj) {
  interactiveObj.add(obj);
  }

void WorldObjects::addStatic(StaticObj* obj) {
  objStatic.push_back(obj);
  }

void WorldObjects::applyVisualFilter() {
  for(auto& i:rootVobs)
    i->applyVisualFilter();
  }

void WorldObjects::visitVisuals(const std::function<void(std::string_view,bool)>& f) const {
  for(auto& i:rootVobs)
    i->visitVisuals(f);
  }

void WorldObjects::addRoot(const std::shared_ptr<zenkit::VirtualObject>& vob, bool startup) {
  auto p = Vob::load(nullptr,owner,*vob,(startup ? Vob::Startup : Vob::None) | Vob::Static);
  if(p==nullptr)
    return;
  rootVobs.emplace_back(std::move(p));
  }

Vob* WorldObjects::addScriptObject(std::string_view visual, const Tempest::Matrix4x4& transform) {
  auto type = zenkit::VisualType::UNKNOWN;
  if(FileExt::hasExt(visual,"3DS") || FileExt::hasExt(visual,"MRM"))
    type = zenkit::VisualType::MULTI_RESOLUTION_MESH;
  else if(FileExt::hasExt(visual,"MDS") || FileExt::hasExt(visual,"MDL") || FileExt::hasExt(visual,"ASC"))
    type = zenkit::VisualType::MODEL;
  else if(FileExt::hasExt(visual,"MMS"))
    type = zenkit::VisualType::MORPH_MESH;
  else if(FileExt::hasExt(visual,"PFX"))
    type = zenkit::VisualType::PARTICLE_EFFECT;
  if(type==zenkit::VisualType::UNKNOWN) {
    Tempest::Log::e("Wld_InsertObject: unsupported visual: ",visual);
    return nullptr;
    }

  zenkit::VirtualObject data;
  data.type = zenkit::VirtualObjectType::zCVob;
  data.show_visual = true;
  data.visual = std::make_shared<zenkit::VisualMesh>();
  data.visual->name = visual;
  data.visual->type = type;
  data.position = {transform.at(3,0),transform.at(3,1),transform.at(3,2)};
  for(size_t c=0; c<3; ++c)
    data.rotation.columns[c] = {transform.at(int(c),0),transform.at(int(c),1),transform.at(int(c),2)};
  auto object = Vob::load(nullptr,owner,data,Vob::None);
  if(object==nullptr)
    return nullptr;
  auto* result = object.get();
  scriptObjects.push_back({std::string(visual),std::move(object)});
  return result;
  }

void WorldObjects::invalidateVobIndex() {
  items.invalidate();
  interactiveObj.invalidate();
  }

Interactive* WorldObjects::validateInteractive(Interactive *def) {
  return interactiveObj.hasObject(def) ? def : nullptr;
  }

Npc *WorldObjects::validateNpc(Npc *def) {
  if(def==nullptr)
    return nullptr;
  for(auto& i:npcArr)
    if(i.get()==def)
      return def;
  return nullptr;
  }

Item *WorldObjects::validateItem(Item *def) {
  return items.hasObject(def) ? def : nullptr;
  }

bool WorldObjects::testFocusNpc(const Npc &pl, Npc* def, const SearchOpt& opt) {
  if(def && testObj(*def,pl,opt))
    return true;
  return false;
  }

Interactive* WorldObjects::findInteractive(const Npc &pl, Interactive* def, const SearchOpt& opt) {
  def = validateInteractive(def);
  if(def && testObj(*def,pl,opt))
    return def;
  if(owner.view()==nullptr)
    return nullptr;
  if(!bool(opt.collectType&(TARGET_TYPE_ALL|TARGET_TYPE_MOB)))
    return nullptr;

  Interactive* ret  = nullptr;
  float        rlen = opt.rangeMax*opt.rangeMax;
  interactiveObj.find(pl.position(),opt.rangeMax,[&](Interactive& n){
    float nlen = rlen;
    if(testObj(n,pl,opt,nlen)){
      rlen = nlen;
      ret  = &n;
      }
    return false;
    });
  return ret;
  }

Npc* WorldObjects::findNpcNear(const Npc& pl, Npc* def, const SearchOpt& opt) {
  def = validateNpc(def);
  if(def) {
    auto xopt  = opt;
    xopt.flags = SearchFlg(xopt.flags | SearchFlg::NoAngle | SearchFlg::NoRay);
    if(def && testObj(*def,pl,xopt))
      return def;
    }
  auto r = findObj(npcNear,pl,opt);
  if(r!=nullptr && (!Gothic::options().hideFocus || !r->isDead() ||
                     r->inventory().iterator(Inventory::T_Ransack).isValid()))
    return r;
  return nullptr;
  }

Item *WorldObjects::findItem(const Npc &pl, Item *def, const SearchOpt& opt) {
  def = validateItem(def);
  if(def && testObj(*def,pl,opt))
    return def;
  if(owner.view()==nullptr)
    return nullptr;
  if(!bool(opt.collectType&(TARGET_TYPE_ALL|TARGET_TYPE_ITEMS)))
    return nullptr;

  Item* ret  = nullptr;
  float rlen = opt.rangeMax*opt.rangeMax;
  items.find(pl.position(),opt.rangeMax,[&](Item& n){
    float nlen = rlen;
    if(testObj(n,pl,opt,nlen)){
      rlen = nlen;
      ret  = &n;
      }
    return false;
    });
  return ret;
  }

void WorldObjects::marchInteractives(DbgPainter &p) const {
  static bool ddraw=false;
  if(!ddraw)
    return;
  for(auto& i:interactiveObj) {
    auto m = p.mvp;
    m.mul(i->transform());

    float x=0,y=0,z=0;
    m.project(x,y,z);

    if(z<0.f || z>1.f)
      continue;

    x = (0.5f*x+0.5f)*float(p.w);
    y = (0.5f*y+0.5f)*float(p.h);

    p.setBrush(Tempest::Color(1,1,1,1));
    p.painter.drawRect(int(x),int(y),1,1);

    i->marchInteractives(p);
    }
  }

void WorldObjects::marchCsCameras(DbgPainter& p) const {
  for(auto& i:triggers)
    if(auto c = dynamic_cast<CsCamera*>(i)) {
      c->debugDraw(p);
      }
  }

void WorldObjects::drawVobBoxNpcNear(DbgPainter& p) const {
  for(auto& i:npcNear)
    i->drawVobBox(p);

  auto camera = Gothic::inst().camera();
  const float nearDist = 3000*3000;
  for(auto& i:interactiveObj) {
    auto bbox = i->bBox();
    auto pos  = (bbox[0]+bbox[1])*0.5f;
    if((pos-camera->originLwc()).quadLength() > nearDist)
      continue;
    i->drawVobBox(p);
    }

  for(auto& i:items) {
    auto pos = i->midPosition();
    if((pos-camera->originLwc()).quadLength() > nearDist)
      continue;
    i->drawVobBox(p);
    }

  for(auto& i:collisionZn) {
    if(i==nullptr)
      continue;
    auto pos = i->position();
    if((pos-camera->originLwc()).quadLength() > nearDist)
      continue;
    i->drawVobBox(p);
    }
  }

Interactive *WorldObjects::availableMob(const Npc &pl, std::string_view dest) {
  const float  dist = MOBSI_SEARCH_DISTANCE;
  Interactive* ret  = nullptr;

  if(auto i = pl.interactive()){
    if(i->checkMobName(dest))
      return i;
    }

  // as oCNpc::FindMobInter: only an object that reaches into a box of 5 meters to each side, with a free line of sight to its middle. Without
  // it he took the bed or the bookstand of the next room and walked against the wall for ever
  const auto pos  = pl.centerPosition();
  auto       sees = [&](const Interactive& i) {
    if(pl.isPlayer())
      return true;
    const auto* box  = i.bBox();
    auto        half = (box[1]-box[0])*0.5f;
    auto        d    = (box[1]+box[0])*0.5f-pos;
    if((d+pos-i.position()).length()>half.length()+100.f) { // moved by a script: the box is the one of the world file
      half = Tempest::Vec3();
      d    = i.displayPosition()-pos;
      }
    if(std::abs(d.x)>dist*0.5f+half.x || std::abs(d.y)>dist*0.5f+half.y || std::abs(d.z)>dist*0.5f+half.z)
      return false;
    const auto hit = owner.physic()->ray(pos,pos+d*0.95f);
    return !hit.hasCol || hit.vob==&i;
    };

  float curDist=dist*dist;
  interactiveObj.find(pl.position(),dist,[&](Interactive& i){
    if(i.isAvailable() && i.checkMobName(dest)) {
      float d = pl.qDistTo(i);
      if(d<curDist && sees(i)){
        ret    = &i;
        curDist = d;
        }
      }
    return false;
    });

  if(ret==nullptr)
    return nullptr;
  return ret;
  }

void WorldObjects::setMobRoutine(gtime time, std::string_view scheme, int32_t state) {
  MobRoutine r;
  r.time  = time;
  r.state = state;

  for(auto& i:routines) {
    if(i.scheme==scheme) {
      i.routines.push_back(r);
      std::sort(i.routines.begin(),i.routines.end(),[](const MobRoutine& l, const MobRoutine& r){
        return l.time<r.time;
        });
      return;
      }
    }
  MobStates st;
  st.scheme = scheme;
  st.routines.push_back(r);
  routines.emplace_back(std::move(st));
  }

void WorldObjects::sendPassivePerc(Npc &self, Npc &other, Npc* victim, Item* itm, int32_t perc) {
  PerceptionMsg m;
  m.what   = perc;
  m.pos    = self.position();
  m.self   = &self;
  m.other  = &other;
  m.victim = victim;
  if(itm!=nullptr)
    m.item   = itm->handle().symbol_index();
  sndPerc.push_back(m);
  }

void WorldObjects::sendImmediatePerc(Npc& self, Npc& other, Npc& victim, Item* itm, int32_t perc) {
  const auto pl = owner.player();
  if(pl==nullptr)
    return;

  PerceptionMsg r;
  r.what   = perc;
  r.pos    = self.position();
  r.self   = &self;
  r.other  = &other;
  r.victim = &victim;
  if(itm!=nullptr)
    r.item   = itm->handle().symbol_index();

  for(auto& ptr:npcNear) {
    passivePerceptionProcess(r, *ptr, *pl);
    }
  }

void WorldObjects::passivePerceptionProcess(PerceptionMsg& msg, Npc& npc, Npc& pl) {
  if(npc.isPlayer() || npc.isDown())
    return;

  if(npc.processPolicy()!=NpcProcessPolicy::AiNormal)
    return;

  if(msg.self==&npc)
    return;

  const float distance = npc.qDistTo(msg.pos);
  const float range    = float(owner.script().percRanges().at(PercType(msg.what), npc.handle().senses_range));

  if(distance > range*range)
    return;

  if(msg.other==nullptr)
    return;

  //NOTE: in vanilla "passive perceptions" are ignoring INpc::senses
  if((msg.what==PERC_ASSESSENTERROOM || msg.what==PERC_ASSESSQUIETSOUND) &&
     ((SensesBit(npc.handle().senses) & SensesBit::SENSE_HEAR)==SensesBit::SENSE_NONE)) {
    //return;
    }

  if(msg.item!=size_t(-1) && msg.other!=nullptr)
    owner.script().setInstanceItem(*msg.other,msg.item);
  npc.perceptionProcess(*msg.other,msg.victim,distance,PercType(msg.what));
  }

void WorldObjects::resetPositionToTA(bool timeSet) {
  for(auto& r:routines)
    r.curState = 0;

  for(auto& i:npcInvalid)
    if(i->handlePtr().use_count()>1)
      npcArr.push_back(std::move(i)); else
      npcRemoved.push_back(std::move(i));
  npcInvalid.clear();

  for(auto& i : npcArr) {
    i->attachToPoint(nullptr);
    }

  for(size_t i=0;i<npcArr.size();) {
    auto& n = *npcArr[i];
    if(n.resetPositionToTA(timeSet)){
      ++i;
      } else {
      npcInvalid.emplace_back(std::move(npcArr[i]));
      npcArr.erase(npcArr.begin()+int(i));

      auto& point = owner.deadPoint();
      auto& npc   = *npcInvalid.back();
      npc.attachToPoint(nullptr);
      npc.setPosition(point.position());
      npc.updateTransform();
      }
    }
  for(auto& i:routines) {
    auto s = i.stateByTime(owner.time());
    i.curState = s;
    }
  for(auto& i:interactiveObj) {
    int32_t state = -1;
    for(auto& r:routines) {
      if(i->schemeName()==r.scheme)
        state = r.curState;
      }
    i->resetPositionToTA(state);
    }
  }

void WorldObjects::setMobState(std::string_view scheme, int32_t st) {
  for(auto& i:rootVobs)
    i->setMobState(scheme,st);
  }

template<class T>
static T& deref(std::unique_ptr<T>& x){ return *x; }

template<class T>
static T& deref(T* x){ return *x; }

template<class T>
static T& deref(T& x){ return x; }

template<class T>
static bool checkFlag(T&,WorldObjects::SearchFlg){ return true; }

static bool checkFlag(Npc& n,WorldObjects::SearchFlg f){
  if(n.handle().no_focus)
    return false;
  if(bool(f&WorldObjects::NoDeath) && n.isDead())
    return false;
  if(bool(f&WorldObjects::NoUnconscious) && n.isUnconscious())
    return false;
  return true;
  }

static bool checkFlag(Interactive& i,WorldObjects::SearchFlg f){
  if(bool(f&WorldObjects::FcOverride) && !i.overrideFocus())
    return false;
  return true;
  }

/// CoM: the scripts keep a character out of the focus of the player (the companions when he has a weapon in the hand)
template<class T>
static bool canFocus(T&, const Npc&, World&) { return true; }

static bool canFocus(Npc& n, const Npc& pl, World& w) {
  return w.script().dmaCanFocusNpc(n,pl.weaponState()!=WeaponState::NoWeapon);
  }

template<class T>
static bool checkTargetType(T&, TargetType, World&) { return true; }

static bool checkTargetType(Npc& n, TargetType t, World&) {
  return n.isTargetableBySpell(t);
  }

static bool checkTargetType(Interactive& mob, TargetType t, World& world) {
  return bool(t&TARGET_TYPE_ALL) || world.script().dmaSpellTarget(mob,t);
  }

template<class T>
static bool canSee(const Npc&,const T&){ return true; }

// How far one can aim is up to the focus of the weapon or the spell (C_FOCUS.NPC_RANGE2), testObj checks that. The senses do not limit it:
// the hero of Archolos has a senses_range of 10 metres only, he could not aim at anybody further away with a bow or a spell
static const float focusExtRange = 100000.f;

static bool canSee(const Npc& pl, const Npc& n){
  return pl.canSeeNpc(n,true,focusExtRange);
  }

static bool canSee(const Npc& pl, const Interactive& n){
  return n.canSeeNpc(pl,true);
  }

static bool canSee(const Npc& pl, const Item& n){
  return pl.canSeeItem(n,true,focusExtRange);
  }

template<class T>
auto WorldObjects::findObj(T &src,const Npc &pl, const SearchOpt& opt) -> typename std::remove_reference<decltype(src[0])>::type {
  typename std::remove_reference<decltype(src[0])>::type ret=nullptr;
  float rlen = opt.rangeMax*opt.rangeMax;
  if(owner.view()==nullptr)
    return nullptr;

  if(opt.collectAlgo==TARGET_COLLECT_NONE || opt.collectAlgo==TARGET_COLLECT_CASTER)
    return nullptr;

  for(auto& n:src){
    float nlen = rlen;
    if(testObj(n,pl,opt,nlen)){
      rlen = nlen;
      ret = n;
      }
    }
  return ret;
  }

template<class T>
bool WorldObjects::testObj(T &src, const Npc &pl, const WorldObjects::SearchOpt &opt) {
  float rlen = opt.rangeMax*opt.rangeMax;
  return testObj(src,pl,opt,rlen);
  }

template<class T>
bool WorldObjects::testObj(T &src, const Npc &pl, const WorldObjects::SearchOpt &opt,float& rlen){
  const float qmax  = opt.rangeMax*opt.rangeMax;
  const float qmin  = opt.rangeMin*opt.rangeMin;
  const float plAng = pl.rotationRad();
  const float ang   = float(std::cos(double(opt.azi)*M_PI/180.0));

  auto& npc=deref(src);
  if(reinterpret_cast<void*>(&npc)==reinterpret_cast<const void*>(&pl))
    return false;

  if(!checkFlag(npc,opt.flags))
    return false;
  if(!checkTargetType(npc,opt.collectType,owner))
    return false;

  float l = pl.qDistTo(npc);
  if(l>qmax || l<qmin)
    return false;

  auto pos   = npc.position();
  auto dpos  = pos - pl.position();
  auto angle = std::atan2(dpos.z,dpos.x);

  if(std::cos(plAng-angle)<ang && !bool(opt.flags&SearchFlg::NoAngle))
    return false;
  if(!canFocus(npc,pl,owner))
    return false;

  l = std::sqrt(l);
  if(l<rlen && (bool(opt.flags&SearchFlg::NoRay) || canSee(pl,npc))){
    rlen=l;
    return true;
    }
  return false;
  }
