#include "world.h"
#include "world/objects/vob.h"

#include <functional>
#include <stdexcept>
#include <future>
#include <cctype>
#include <cmath>

#include <Tempest/Log>
#include <Tempest/Painter>

#include "graphics/mesh/submesh/packedmesh.h"
#include "graphics/visualfx.h"
#include "world/objects/globalfx.h"
#include "world/rainfx.h"
#include "world/objects/npc.h"
#include "world/objects/item.h"
#include "world/objects/interactive.h"
#include "world/triggers/abstracttrigger.h"
#include "world/triggers/cscamera.h"
#include "game/globaleffects.h"
#include "game/serialize.h"
#include "utils/string_frm.h"
#include "gothic.h"
#include "camera.h"
#include "world/aiqueue.h"
#include "focus.h"
#include "resources.h"

const char* materialTag(ItemMaterial src) {
  switch(src) {
    case ItemMaterial::MAT_WOOD:
      return "WO";
    case ItemMaterial::MAT_STONE:
      return "ST";
    case ItemMaterial::MAT_METAL:
      return "ME";
    case ItemMaterial::MAT_LEATHER:
      return "LE";
    case ItemMaterial::MAT_CLAY:
      return "CL";
    case ItemMaterial::MAT_GLAS:
      return "GL";
    case ItemMaterial::MAT_COUNT:
      return "UD";
    }
  return "UD";
  }

const char* materialTag(zenkit::MaterialGroup src) {
  switch(src) {
    case zenkit::MaterialGroup::UNDEFINED:
    case zenkit::MaterialGroup::NONE:
      return "UD";
    case zenkit::MaterialGroup::METAL:
      return "ME";
    case zenkit::MaterialGroup::STONE:
      return "ST";
    case zenkit::MaterialGroup::WOOD:
      return "WO";
    case zenkit::MaterialGroup::EARTH:
      return "EA";
    case zenkit::MaterialGroup::WATER:
      return "WA";
    case zenkit::MaterialGroup::SNOW:
      return "SA"; // sand?
    }
  return "UD";
  }

World::World(GameSession& game, std::string_view file, bool startup, std::function<void(int)> loadProgress)
  :wname(std::move(file)), game(game), wsound(game,*this), wobj(*this) {
  const auto* entry = Resources::findFile(wname);

  if(entry == nullptr) {
    // without the world there is nothing to play: the loader reports it (a world without a way net crashed in createPlayer)
    Tempest::Log::e("unable to open Zen-file: \"",wname,"\"");
    throw std::runtime_error("the world '" + wname + "' is not in the files of the game: they are damaged or incomplete, install the game again");
    }

  try {
    auto          buf = entry->open_read();
    zenkit::World world;
    world.load(buf.get(), version().game == 1 ? zenkit::GameVersion::GOTHIC_1
                                              : zenkit::GameVersion::GOTHIC_2);

    loadProgress(20);
    auto& worldMesh = world.world_mesh;

    auto wdynamicFut = std::async(std::launch::async, [&]() {
      Workers::setThreadName("Loading: BVH thread");
      return std::unique_ptr<DynamicWorld>(new DynamicWorld(this,worldMesh));
      });
    auto wviewFut = std::async(std::launch::async, [&]() {
      Workers::setThreadName("Loading: PackedMesh thread");
      PackedMesh vmesh(worldMesh,PackedMesh::PK_VisualLnd);
      return std::unique_ptr<WorldView>(new WorldView(vmesh, wname));
      });

    loadProgress(30);

    {
      bsp.nodes             = std::move(world.world_bsp_tree.nodes);
      bsp.sectors           = std::move(world.world_bsp_tree.sectors);
      bsp.leaf_node_indices = std::move(world.world_bsp_tree.leaf_node_indices);
      bsp.sectorsData.resize(bsp.sectors.size());
      world.world_bsp_tree  = zenkit::BspTree();
    }
    loadProgress(50);

    wview = wviewFut.get();
    loadProgress(60);

    wdynamic = wdynamicFut.get();
    world.world_mesh = zenkit::Mesh();
    loadProgress(70);

    globFx.reset(new GlobalEffects(*this));
    wmatrix.reset(new WayMatrix(*this, *world.way_net));
    for(auto& vob:world.world_vobs)
      wobj.addRoot(vob,startup);

    wmatrix->buildIndex();
    loadProgress(100);
    }
  catch(const std::bad_alloc&) {
    Tempest::Log::e("unable to load landscape mesh");
    throw;
    }
  catch(const std::exception& e) {
    // the name of the world goes to the error screen: a file of a mod that does not parse says nothing without it
    Tempest::Log::e("unable to load landscape mesh of \"",wname,"\": ",e.what());
    throw std::runtime_error("the world '" + wname + "' could not be read: " + e.what());
    }
  catch(...) {
    Tempest::Log::e("unable to load landscape mesh");
    throw;
    }
  }

World::~World() {
  }

void World::createPlayer(std::string_view cls) {
  size_t id = script().findSymbolIndex(cls);
  if(id==size_t(-1))
    return;
  std::string_view waypoint = wmatrix->startPoint().name;
  auto             npc      = std::make_unique<Npc>(*this, id, waypoint, NpcProcessPolicy::Player);
  npcPlayer = wobj.insertPlayer(std::move(npc), waypoint);
  game.script()->setInstanceNPC("HERO",*npcPlayer);
  }

void World::insertPlayer(std::unique_ptr<Npc> &&npc, std::string_view waypoint) {
  if(npc==nullptr)
    return;
  npcPlayer = wobj.insertPlayer(std::move(npc),waypoint);
  game.script()->setInstanceNPC("HERO",*npcPlayer);
  }

void World::setPlayer(Npc* npc) {
  if(npc==nullptr)
    return;
  npcPlayer->setProcessPolicy(NpcProcessPolicy::AiNormal);
  if(!npcPlayer->isDead()) {
    npcPlayer->resumeAiRoutine();
    }
  
  npc->setProcessPolicy(NpcProcessPolicy::Player);
  npc->clearState(true);
  npc->clearAiQueue();

  for(size_t i=0;i<PERC_Count;++i)
    npc->setPerceptionDisable(PercType(i));
  
  npcPlayer = npc;
  }

void World::startControl(Npc& hero, Npc& target) {
  if(controlHero!=nullptr || &hero!=npcPlayer || &hero==&target || target.isDead())
    return;
  Tempest::Log::i("[control] ",hero.displayName()," takes the control of ",target.displayName());

  // the hero stays where it is, in the state ZS_PC_CONTROLLING that the script of the spell has queued
  controlHero   = &hero;
  controlHeroHp = hero.attribute(ATR_HITPOINTS);
  hero.setProcessPolicy(NpcProcessPolicy::AiNormal);

  // the player moves only an npc without a state: ZS_CONTROLLED is put aside, and ends with ZS_CONTROLLED_END
  target.setProcessPolicy(NpcProcessPolicy::Player);
  target.suspendState();
  target.clearAiQueue();
  for(size_t i=0;i<PERC_Count;++i)
    target.setPerceptionDisable(PercType(i));
  npcPlayer = &target;

  if(auto c = Gothic::inst().camera())
    c->reset();
  }

void World::stopControl() {
  if(controlHero==nullptr)
    return;
  Npc& hero   = *controlHero;
  Npc& target = *npcPlayer;
  controlHero = nullptr;
  controlWarning.reset();
  Tempest::Log::i("[control] ",hero.displayName()," gets back from ",target.displayName());

  target.setProcessPolicy(NpcProcessPolicy::AiNormal);
  hero  .setProcessPolicy(NpcProcessPolicy::Player);
  npcPlayer = &hero;

  // the hero leaves ZS_PC_CONTROLLING without the script: the script would continue the routine of the player
  hero.clearAiQueue();
  hero.clearState(true);
  hero.aiPush(AiQueue::aiStandup());

  // the target finishes ZS_CONTROLLED with ZS_CONTROLLED_END
  if(!target.isDead())
    target.finishSuspendedState();

  // a scroll is used up by the cast: the hero does not stay in the magic mode with the effect of the spell in the hand
  if(hero.weaponState()==WeaponState::Mage) {
    bool hasSpell = false;
    for(uint8_t i=0;i<8;++i)
      if(hero.inventory().currentSpell(i)!=nullptr)
        hasSpell = true;
    if(!hasSpell)
      hero.aiPush(AiQueue::aiRemoveWeapon());
    }

  if(auto c = Gothic::inst().camera())
    c->reset();
  }

void World::tickControl() {
  if(controlHero==nullptr)
    return;
  Npc& hero   = *controlHero;
  Npc& target = *npcPlayer;

  // the end of the control: the death of the target (or of the hero), damage of the hero, the distance
  if(target.isDead() || hero.isDead()) {
    stopControl();
    return;
    }
  if(hero.attribute(ATR_HITPOINTS)<controlHeroHp) {
    Tempest::Log::i("[control] ",hero.displayName()," is hit, the control ends");
    stopControl();
    return;
    }
  controlHeroHp = hero.attribute(ATR_HITPOINTS);

  // from the scripts of the original: the green blinking of the screen (CONTROL_LEAVERANGEFX) from 3500, the end of the control from 4000
  const float WarnRange = 3500.f;
  const float EndRange  = 4000.f;
  const float dist      = (hero.position()-target.position()).length();
  if(dist>=EndRange) {
    Tempest::Log::i("[control] ",target.displayName()," is ",dist," away from ",hero.displayName(),", the control ends");
    stopControl();
    return;
    }
  if(dist>=WarnRange) {
    if(controlWarning==nullptr) {
      if(const VisualFx* vfx = Gothic::inst().loadVisualFx("CONTROL_LEAVERANGEFX")) {
        controlWarning.reset(new GlobalFx(addGlobalEffect(vfx->visName_S,0,vfx->userString,zenkit::IEffectBase::user_string_count)));
        Tempest::Log::i("[control] ",target.displayName()," is ",dist," away from ",hero.displayName(),", the warning");
        }
      }
    } else {
    controlWarning.reset();
    }
  }

void World::postInit() {
  // NOTE: level inspector override player stats globaly
  // lvlInspector.reset(new Npc(*this,script().getSymbolIndex("PC_Levelinspektor"),""));

  // game.script()->inserNpc("Snapper",wmatrix->startPoint().name);
  }

void World::load(Serialize &fin) {
  fin.setContext(this);
  fin.requireEntry("worlds/",wname,"/world");

  uint32_t sz=0;
  fin.read(sz);
  std::string tag;
  for(size_t i=0;i<sz;++i) {
    int32_t guild=GIL_NONE;
    fin.read(tag,guild);
    if(auto p = portalAt(tag))
      p->guild = guild;
    }

  wobj.load(fin);
  npcPlayer = wobj.findHero();
  globFx->load(fin);
  wsound.load(fin);

  // Optional: the older saves have not the weather of the scripts
  order = SkyOrder();
  if(fin.setEntry("worlds/",wname,"/weather")) {
    uint32_t version = 0;
    fin.read(version);
    if(version==1) {
      uint64_t from = 0, to = 0;
      fin.read(order.rain,from,to,order.lightning,order.darkSky);
      order.from   = int64_t(from);
      order.to     = int64_t(to);
      order.atOnce = order.rain && order.from<=time().toInt() && time().toInt()<order.to; // the rain was falling when the game was saved
      }
    }
  }

void World::save(Serialize &fout) {
  fout.setContext(this);
  fout.setEntry("worlds/",wname,"/world");

  fout.write(uint32_t(bsp.sectorsData.size()));
  for(size_t i=0;i<bsp.sectorsData.size();++i) {
    fout.write(bsp.sectors[i].name,bsp.sectorsData[i].guild);
    }

  wobj.save(fout);
  globFx->save(fout);
  wsound.save(fout);

  if(order.rain || order.lightning || order.darkSky) {
    fout.setEntry("worlds/",wname,"/weather");
    fout.write(uint32_t(1),order.rain,uint64_t(order.from),uint64_t(order.to),order.lightning,order.darkSky);
    }
  }

uint32_t World::npcId(const Npc *ptr) const {
  return wobj.npcId(ptr);
  }

Npc *World::npcById(uint32_t id) {
  if(id<wobj.npcCount())
    return &wobj.npc(id);
  return nullptr;
  }

Npc* World::npcByUid(uint32_t uid) {
  return wobj.npcByUid(uid);
  }

uint32_t World::nextNpcUid() {
  return wobj.nextNpcUid();
  }

void World::forEachPoint(const std::function<void(const WayPoint&)>& f) const {
  if(wmatrix!=nullptr)
    wmatrix->forEachPoint(f);
  }

Npc* World::addNpcRemote(size_t npcInstance, const Tempest::Vec3& pos, uint32_t uid, bool puppet) {
  return wobj.addNpcRemote(npcInstance,pos,uid,puppet);
  }

void World::setNpcUidMods(bool on) {
  wobj.setUidMods(on);
  }

uint32_t World::npcCount() const {
  return uint32_t(wobj.npcCount());
  }

uint32_t World::mobsiId(const Interactive* ptr) const {
  return wobj.mobsiId(ptr);
  }

Interactive* World::mobsiById(uint32_t id) {
  if(id<wobj.mobsiCount())
    return &wobj.mobsi(id);
  return nullptr;
  }

uint32_t World::itmId(const void *ptr) const {
  return wobj.itmId(ptr);
  }

Item *World::itmById(uint32_t id) {
  if(id<wobj.itmCount())
    return &wobj.itm(id);
  return nullptr;
  }

void World::runEffect(Effect&& e) {
  wobj.runEffect(std::move(e));
  }

void World::stopEffect(const VisualFx& root) {
  auto* vfx = &root;
  while(vfx!=nullptr) {
    globFx->stopEffect(*vfx);
    vfx = vfx->emFXCreate;
    }
  wobj.stopEffect(root);
  }

GlobalFx World::addGlobalEffect(std::string_view what, uint64_t len, const std::string* argv, size_t argc) {
  return globFx->startEffect(what,len,argv,argc);
  }

MeshObjects::Mesh World::addView(std::string_view visual) const {
  return addView(visual,0,0,0);
  }

MeshObjects::Mesh World::addView(std::string_view visual, int32_t headTex, int32_t teetTex, int32_t bodyColor) const {
  return view()->addView(visual,headTex,teetTex,bodyColor);
  }

MeshObjects::Mesh World::addView(const zenkit::IItem& itm) {
  return view()->addView(itm.visual,itm.material,0,itm.material);
  }

MeshObjects::Mesh World::addView(const ProtoMesh* visual) {
  return view()->addView(visual);
  }

MeshObjects::Mesh World::addAtachView(const ProtoMesh::Attach& visual, const int32_t version) {
  return view()->addAtachView(visual,version);
  }

MeshObjects::Mesh World::addStaticView(const ProtoMesh* visual, bool staticDraw) {
  return view()->addStaticView(visual,staticDraw);
  }

MeshObjects::Mesh World::addStaticView(std::string_view visual) {
  return view()->addStaticView(visual);
  }

MeshObjects::Mesh World::addDecalView(const zenkit::VisualDecal& decal) {
  return view()->addDecalView(decal);
  }

LightGroup::Light World::addLight(const zenkit::VLight& vob) {
  return view()->addLight(vob, tickCount());
  }

LightGroup::Light World::addLight(std::string_view preset) {
  return view()->addLight(preset, tickCount());
  }

void World::updateAnimation(uint64_t dt) {
  wobj.updateAnimation(dt);
  }

void World::resetPositionToTA() {
  wobj.resetPositionToTA();
  }

std::unique_ptr<Npc> World::takeHero() {
  return wobj.takeNpc(npcPlayer);
  }

Item* World::findItemByInstance(size_t instance, size_t n) {
  return wobj.findItemByInstance(instance,n);
  }

Npc *World::findNpcByInstance(size_t instance, size_t n) {
  return wobj.findNpcByInstance(instance,n);
  }

std::string_view World::roomAt(const Tempest::Vec3& p) {
  if(bsp.nodes.empty())
    return "";

  const auto* node=&bsp.nodes[0];

  while(true) {
    const auto v    = node->plane;
    float        sgn  = v.x*p.x + v.y*p.y + v.z*p.z - v.w;
    uint32_t     next = (sgn>0) ? uint32_t(node->front_index) : uint32_t(node->back_index);
    if(next>=bsp.nodes.size())
      break;

    node = &bsp.nodes[next];
    }

  if(node->bbox.min.x <= p.x && p.x <node->bbox.max.x &&
     node->bbox.min.y <= p.y && p.y <node->bbox.max.y &&
     node->bbox.min.z <= p.z && p.z <node->bbox.max.z) {
    return roomAt(*node);
    }

  return "";
  }

std::string_view World::roomAt(const zenkit::BspNode& node) {
  const std::string* ret=nullptr;
  size_t       count=0;
  auto         id = &node-bsp.nodes.data();(void)id;

  for(auto& i:bsp.sectors) {
    for(auto r:i.node_indices)
      if(r<bsp.leaf_node_indices.size()){
        size_t idx = bsp.leaf_node_indices[r];
        if(idx>=bsp.nodes.size())
          continue;
        if(&bsp.nodes[idx]==&node) {
          ret = &i.name;
          count++;
          }
        }
    }
  if(count==1) {
    // TODO: portals
    return *ret;
    }
  static std::string empty;
  return empty;
  }

World::BspSector* World::portalAt(std::string_view tag) {
  if(tag.empty())
    return nullptr;

  for(size_t i=0;i<bsp.sectors.size();++i)
    if(bsp.sectors[i].name==tag)
      return &bsp.sectorsData[i];
  return nullptr;
  }

void World::scaleTime(uint64_t& dt) {
  globFx->scaleTime(dt);
  }

void World::tick(uint64_t dt) {
  static bool doTicks=true;
  if(!doTicks)
    return;
  wobj.tick(dt,dt);
  wdynamic->tick(dt);
  tickControl();
  if(auto pl = player())
    wsound.tick(*pl);
  globFx->tick(dt);
  if(wview!=nullptr) {
    if(rain==nullptr)
      rain.reset(new RainFx(*this));
    rain->tick(dt);
    wview->setOvercast(rain->overcast());
    wview->setLightning(rain->lightning());
    wview->setWetness(rain->wetness(), rain->rainFall(), rain->wetMode());
    wview->setCover(rain->cover());
    }
  }

bool World::isRaining() const {
  return rain!=nullptr && rain->isRaining();
  }

void World::forceRain(int mode) {
  if(rain==nullptr && wview!=nullptr)
    rain.reset(new RainFx(*this));
  if(rain!=nullptr)
    rain->force(mode);
  }

void World::orderRain(float weight, float days) {
  const int64_t now = time().toInt();
  const double  len = std::clamp(double(days),0.0,10000.0)*24.0*60.0*60.0*1000.0;
  order.rain   = true;
  order.from   = now;
  order.to     = now + int64_t(len);
  order.atOnce = len>0 && weight>=1.f;
  }

void World::orderSky(bool darkSky, bool lightning) {
  order.darkSky   = darkSky;
  order.lightning = lightning;
  }

bool World::takeRainAtOnce() {
  const bool ret = order.atOnce;
  order.atOnce = false;
  return ret;
  }

uint64_t World::tickCount() const {
  return game.tickCount();
  }

void World::setDayTime(int32_t h, int32_t min) {
  gtime now     = game.time();
  auto  day     = now.day();
  gtime dayTime = now.timeInDay();
  gtime next    = gtime(h,min);

  if(dayTime<=next){
    game.setTime(gtime(day,h,min));
    } else {
    game.setTime(gtime(day+1,h,min));
    }
  wobj.resetPositionToTA(true);
  }

gtime World::time() const {
  return game.time();
  }

Focus World::validateFocus(const Focus &def) {
  Focus ret = def;
  ret.npc         = wobj.validateNpc(ret.npc);
  ret.interactive = wobj.validateInteractive(ret.interactive);
  ret.item        = wobj.validateItem(ret.item);

  return ret;
  }

Focus World::findFocus(const Npc &pl, const Focus& def) {
  auto  opt      = WorldObjects::NoFlg;
  auto  collAlgo = TARGET_COLLECT_FOCUS;
  auto  collType = TARGET_TYPE_ALL;
  auto& policy   = searchPolicy(pl,collAlgo,collType,opt);

  WorldObjects::SearchOpt optNpc {policy.npc_range1,  policy.npc_range2,  policy.npc_azi,  collAlgo, collType, opt};
  WorldObjects::SearchOpt optMob {policy.mob_range1,  policy.mob_range2,  policy.mob_azi,  collAlgo};
  if(bool(collType&TARGET_TYPE_MOB))
    optMob.collectType = collType;
  WorldObjects::SearchOpt optItm {policy.item_range1, policy.item_range2, policy.item_azi, collAlgo, collType};

  if(pl.weaponState()==WeaponState::NoWeapon) {
    // used only for dialogs it seems
    optNpc.rangeMax = std::max(optNpc.rangeMax, policy.npc_longrange);
    }

  auto n     = policy.npc_prio <0 ? nullptr : wobj.findNpcNear    (pl,def.npc,        optNpc);
  auto it    = policy.item_prio<0 ? nullptr : wobj.findItem       (pl,def.item,       optItm);
  auto inter = policy.mob_prio <0 ? nullptr : wobj.findInteractive(pl,def.interactive,optMob);
  auto ws = pl.weaponState();
  if(ws==WeaponState::Bow || ws==WeaponState::CBow) {
    // a target that can be seen goes first: the ones under the ground (QM301 of CoM, they come up one after another) must not hide it
    optMob.flags = WorldObjects::FcOverride;
    inter = wobj.findInteractive(pl,def.interactive,optMob);
    if(inter==nullptr) {
      optMob.flags = WorldObjects::SearchFlg(WorldObjects::FcOverride | WorldObjects::NoRay);
      inter = wobj.findInteractive(pl,def.interactive,optMob);
      }
    }

  if(policy.npc_prio>=policy.item_prio &&
     policy.npc_prio>=policy.mob_prio) {
    if(n)
      return Focus(*n);
    if(policy.item_prio>=policy.mob_prio && it)
      return Focus(*it);
    return inter ? Focus(*inter) : Focus();
    }

  if(policy.mob_prio>=policy.item_prio &&
     policy.mob_prio>=policy.npc_prio) {
    if(inter)
      return Focus(*inter);
    if(policy.npc_prio>=policy.item_prio && n)
      return Focus(*n);
    return it ? Focus(*it) : Focus();
    }

  if(policy.item_prio>=policy.mob_prio &&
     policy.item_prio>=policy.npc_prio) {
    if(it)
      return Focus(*it);
    if(policy.npc_prio>=policy.mob_prio && n)
      return Focus(*n);
    return inter ? Focus(*inter) : Focus();
    }

  return Focus();
  }

Focus World::findFocus(const Focus &def) {
  if(npcPlayer==nullptr || npcPlayer->interactive()!=nullptr)
    return Focus();
  return findFocus(*npcPlayer,def);
  }

bool World::testFocusNpc(Npc* def) {
  auto  opt      = WorldObjects::NoFlg;
  auto  collAlgo = TARGET_COLLECT_FOCUS;
  auto  collType = TARGET_TYPE_ALL;
  auto& policy   = searchPolicy(*npcPlayer,collAlgo,collType,opt);

  WorldObjects::SearchOpt optNpc{policy.npc_range1, policy.npc_range2, policy.npc_azi, collAlgo, collType, opt};
  return wobj.testFocusNpc(*npcPlayer,def,optNpc);
  }

Interactive *World::availableMob(const Npc &pl, std::string_view name) {
  return wobj.availableMob(pl,name);
  }

Interactive* World::findInteractive(const Npc& pl) {
  WorldObjects::SearchOpt optMvMob;
  optMvMob.rangeMax = 100;
  optMvMob.flags    = WorldObjects::SearchFlg::NoAngle;

  return wobj.findInteractive(pl,nullptr,optMvMob);
  }

void World::triggerEvent(const TriggerEvent &e) {
  wobj.triggerEvent(e);
  }

void World::execTriggerEvent(const TriggerEvent& e) {
  if(e.timeBarrier > this->tickCount()) {
    triggerEvent(std::move(e));
    return;
    }

  bool emitted = wobj.execTriggerEvent(e);
  if(!emitted) {
    emitted = wsound.execTriggerEvent(e);
    }

  if(!emitted) {
    if(e.target=="EVT_LEFT_ROOM_01_TRAP_MOVER_FOR_DMG_MASTER" ||
       e.target=="EVT_LEFT_UP_01_TOGGLE_TRIGGER_01" ||
       e.target=="EVT_RIGHT_ROOM_01_SPAWN_ROT_02_SOUND" ||
       e.target=="NULL")
      return; // known problem on dragonisland.zen, skip for now
    Tempest::Log::d("unable to process trigger: \"",e.target,"\"");
    }
  }

void World::enableDefTrigger(AbstractTrigger& t) {
  wobj.enableDefTrigger(t);
  }

void World::enableTicks(AbstractTrigger& t) {
  wobj.enableTicks(t);
  }

void World::disableTicks(AbstractTrigger& t) {
  wobj.disableTicks(t);
  }

void World::setCurrentCs(CsCamera* cs) {
  wobj.setCurrentCs(cs);
  }

CsCamera* World::currentCs() const {
  return wobj.currentCs();
  }

bool World::isCutsceneLock() const {
  // CoM replaces the check of the global cutscene in oCAIHuman::Moving with ISINCAMERA: the player does not move while a camera
  // of a cutscene runs, whatever the vob of the camera says
  if(script().dmaInCamera())
    return true;
  // CoM: while the commands of a scene hold the hero (he walks to a way point, plays an animation) the player does nothing
  if(npcPlayer!=nullptr && script().hasDma() && npcPlayer->isScriptDriven())
    return true;
  if(auto cs = wobj.currentCs())
    return !cs->isPlayerMovable();
  // CoM: the final boards of the end of the game
  return script().dmaInFinalBoards();
  }

void World::enableCollizionZone(CollisionZone& z) {
  wobj.enableCollizionZone(z);
  }

void World::disableCollizionZone(CollisionZone& z) {
  wobj.disableCollizionZone(z);
  }

void World::triggerChangeWorld(std::string_view world, std::string_view wayPoint) {
  game.changeWorld(world,wayPoint);
  }

void World::setMobRoutine(gtime time, std::string_view scheme, int32_t state) {
  wobj.setMobRoutine(time,scheme,state);
  }

void World::marchInteractives(DbgPainter &p) const {
  wobj.marchInteractives(p);
  }

void World::marchPoints(DbgPainter& p) const {
  wmatrix->marchPoints(p);
  }

void World::marchCsCameras(DbgPainter& p) const {
  wobj.marchCsCameras(p);
  }

void World::drawVobBoxNpcNear(DbgPainter& p) const {
  wobj.drawVobBoxNpcNear(p);
  }

AiOuputPipe *World::openDlgOuput(Npc &player, Npc &npc) {
  return game.openDlgOuput(player,npc);
  }

void World::aiOutputSound(Npc &player, std::string_view msg) {
  wsound.aiOutput(player.position(),msg);
  }

bool World::isInDialog() const {
  return game.isInDialog();
  }

bool World::isTargeted(Npc& npc) {
  return wobj.isTargeted(npc);
  }

Npc *World::addNpc(std::string_view name, std::string_view at) {
  size_t id = script().findSymbolIndex(name);
  if(id==size_t(-1))
    return nullptr;
  return wobj.addNpc(id,at);
  }

Npc *World::addNpc(size_t npcInstance, std::string_view at) {
  return wobj.addNpc(npcInstance,at);
  }

Npc* World::addNpc(size_t npcInstance, const Tempest::Vec3& at) {
  return wobj.addNpc(npcInstance,at);
  }

void World::removeNpc(Npc& npc) {
  return wobj.removeNpc(npc);
  }

Item *World::addItem(size_t itemInstance, std::string_view at) {
  return wobj.addItem(itemInstance,at);
  }

Vob* World::addObject(std::string_view visual, std::string_view at) {
  const auto* point = findPoint(at,false);
  if(point==nullptr) {
    Tempest::Log::e("Wld_InsertObject: spawn point not found: ",at);
    return nullptr;
    }
  Tempest::Matrix4x4 transform;
  transform.identity();
  transform.translate(point->position());
  const auto dir = point->direction();
  transform.rotateOY(float(std::atan2(dir.x,dir.z)*180.0/M_PI));
  return wobj.addScriptObject(visual,transform);
  }

Item* World::addItem(const zenkit::VItem& vob) {
  return wobj.addItem(vob);
  }

Item* World::addItem(size_t itemInstance, const Tempest::Vec3& pos) {
  return wobj.addItem(itemInstance, pos);
  }

Item* World::addItemDyn(size_t itemInstance, const Tempest::Matrix4x4& pos, size_t owner) {
  return wobj.addItemDyn(itemInstance, pos, owner);
  }

std::unique_ptr<Item> World::takeItem(Item &it) {
  return wobj.takeItem(it);
  }

void World::removeItem(Item& it) {
  wobj.removeItem(it);
  }

size_t World::hasItems(std::string_view tag, size_t itemCls) {
  return wobj.hasItems(tag,itemCls);
  }

Bullet& World::shootSpell(const Item &itm, const Npc &npc, const Npc *target) {
  Tempest::Vec3   dir     = {1.f,0.f,0.f};
  auto            pos     = npc.collosionCenter();
  const VisualFx* vfx     = script().spellVfx(itm.spellId());
  float           tgRange = vfx==nullptr ? 0 : vfx->emTrjTargetRange;

  if(target!=nullptr) {
    auto tgPos = target->collosionCenter();
    if(vfx!=nullptr && !vfx->emTrjOriginNode.empty()) {
      pos = npc.mapBone(vfx->emTrjOriginNode);
      }
    if(vfx!=nullptr && !vfx->emTrjTargetNode.empty()) {
      tgPos = target->mapBone(vfx->emTrjTargetNode);
      }
    dir = tgPos-pos;
    } else {
    float a = npc.rotationRad();
    dir.x = std::cos(a);
    dir.z = std::sin(a);
    pos  = npc.mapWeaponBone();
    }

  // the ice lance of the original flies faster than the other projectile spells
  float speed = DynamicWorld::spellSpeed;
  std::string tag(script().spellTag(itm.spellId()));
  for(auto& c:tag)
    c = char(std::toupper(static_cast<unsigned char>(c)));
  if(tag=="ICELANCE")
    speed *= 1.4f;
  Tempest::Log::i("[spell] shoot id=",itm.spellId()," tag=",tag," speed=",speed);

  auto& b = wobj.shootBullet(itm, pos, dir, tgRange, speed);
  b.setTarget(target);
  b.setAim(target);
  return b;
  }

Bullet& World::shootBullet(const Item &itm, const Npc &npc, const Npc *target, const Interactive* inter) {
  Tempest::Vec3 dir = {1.f,0.f,0.f};
  auto          pos = npc.mapWeaponBone();

  if(target!=nullptr) {
    dir = target->collosionCenter() - pos;

    float lxz   = std::sqrt(dir.x*dir.x+0*0+dir.z*dir.z);
    float speed = DynamicWorld::bulletSpeed;
    float t     = lxz/speed;

    dir/=t;
    dir.y += 0.5f*DynamicWorld::gravity*t;
    } else
  if(inter!=nullptr) {
    auto  tgPos = inter->position();
    dir = tgPos-pos;

    float lxz   = std::sqrt(dir.x*dir.x+0*0+dir.z*dir.z);
    float speed = DynamicWorld::bulletSpeed;
    float t     = lxz/speed;

    dir/=t;
    dir.y += 0.5f*DynamicWorld::gravity*t;
    } else {
    float a = npc.rotationRad();
    dir.x = std::cos(a);
    dir.z = std::sin(a);
    }

  auto& b = wobj.shootBullet(itm, pos, dir, 0, DynamicWorld::bulletSpeed);
  wobj.setLastShotOrigin(npc.isPlayer() ? 0xFFFFFFFEu : npc.uid());
  b.setTarget(target);
  b.setAim(target);
  return b;
  }

void World::sendPassivePerc(Npc &self, Npc &other, int32_t perc) {
  wobj.sendPassivePerc(self,other,nullptr,nullptr,perc);
  }

void World::sendPassivePerc(Npc& self, Npc& other, Npc& victim, int32_t perc) {
  wobj.sendPassivePerc(self,other,&victim,nullptr,perc);
  }

void World::sendPassivePerc(Npc& self, Npc& other, Npc& victim, Item& item, int32_t perc) {
  wobj.sendPassivePerc(self,other,&victim,&item,perc);
  }

void World::sendPassivePerc(Npc &self, Npc &other, Item& item, int32_t perc) {
  wobj.sendPassivePerc(self,other,nullptr,&item,perc);
  }

void World::sendImmediatePerc(Npc& self, Npc& other, Npc& victim, int32_t perc) {
  wobj.sendImmediatePerc(self,other,victim,nullptr,perc);
  }

void World::sendImmediatePerc(Npc& self, Npc& other, Npc& victim, Item& item, int32_t perc) {
  wobj.sendImmediatePerc(self,other,victim,&item,perc);
  }

Sound World::addWeaponHitEffect(Npc& src, const Bullet* srcArrow, Npc& reciver) {
  auto p0 = src.centerPosition();
  auto p1 = reciver.centerPosition();

  Tempest::Matrix4x4 pos;
  pos.identity();
  pos.translate((p0+p1)*0.5f);

  const char* armor = "FL";
  if(auto a = reciver.currentArmor()) {
    auto m = ItemMaterial(a->handle().material);
    // NOTE: in vanilla only those sfx are defined for armor
    if(m==ItemMaterial::MAT_METAL || m==ItemMaterial::MAT_WOOD)
      armor = materialTag(m);
    }

  if(srcArrow!=nullptr && !srcArrow->isSpell()) {
    auto m = ItemMaterial(srcArrow->itemMaterial());
    return addHitEffect(materialTag(m),armor,"IAM",pos);
    }

  if(auto w = src.inventory().activeWeapon()) {
    auto m = ItemMaterial(w->handle().material);
    return addHitEffect(materialTag(m),armor,"IAM",pos);
    }

  if(src.isMonster())
    return addHitEffect("JA",armor,"MAM",pos); else
    return addHitEffect("FI",armor,"MAM",pos);
  }

Sound World::addLandHitEffect(ItemMaterial src, zenkit::MaterialGroup reciver, const Tempest::Matrix4x4& pos) {
  // IHI - item hits item
  // IHL - Item hits Level
  return addHitEffect(materialTag(src),materialTag(reciver),"IHL",pos);
  }

Sound World::addWeaponBlkEffect(ItemMaterial src, ItemMaterial reciver, const Tempest::Matrix4x4& pos) {
  // IAI - item attacks item
  return addHitEffect(materialTag(src),materialTag(reciver),"IAI",pos);
  }

Sound World::addHitEffect(std::string_view src, std::string_view dst, std::string_view scheme, const Tempest::Matrix4x4& pos) {
  Tempest::Vec3 pos3;
  pos.project(pos3);

  string_frm sound("CS_",scheme,'_',src,'_',dst);
  auto ret = Sound(*this,::Sound::T_Regular,sound,pos3,2500.f,false);

  string_frm buf("CPFX_",scheme,'_',src,'_',dst);
  if(Gothic::inst().loadParticleFx(buf,true)==nullptr) {
    if(dst=="ME")
      buf = string_frm("CPFX_",scheme,"_METAL");
    else if(dst=="WO")
      buf = string_frm("CPFX_",scheme,"_WOOD");
    else if(dst=="ST")
      buf = string_frm("CPFX_",scheme,"_STONE");
    else
      return ret;
    }
  if(Gothic::inst().loadParticleFx(buf,true)==nullptr)
    return ret;

  Effect e(PfxEmitter(*this,buf),"");
  e.setObjMatrix(pos);
  e.setActive(true);
  runEffect(std::move(e));
  return ret;
  }

bool World::isInSfxRange(const Tempest::Vec3& pos) const {
  return wsound.isInListenerRange(pos,WorldSound::talkRange);
  }

bool World::isInPfxRange(const Tempest::Vec3& p) const {
  return wview->isInPfxRange(p);
  }

void World::addDlgSound(std::string_view s, const Tempest::Vec3& pos, float range, uint64_t& timeLen) {
  auto sfx = wsound.addDlgSound(s,pos,range,timeLen);
  sfx.play();
  }

void World::addTrigger(AbstractTrigger* trigger) {
  wobj.addTrigger(trigger);
  }

void World::addInteractive(Interactive* inter) {
  wobj.addInteractive(inter);
  }

void World::addStartPoint(const Tempest::Vec3& pos, const Tempest::Vec3& dir, std::string_view name) {
  wmatrix->addStartPoint(pos,dir,name);
  }

void World::addFreePoint(const Tempest::Vec3& pos, const Tempest::Vec3& dir, std::string_view name) {
  wmatrix->addFreePoint(pos,dir,name);
  }

void World::addSound(const zenkit::VirtualObject& vob) {
  if(vob.type==zenkit::VirtualObjectType::zCVobSound || vob.type==zenkit::VirtualObjectType::zCVobSoundDaytime) {
    wsound.addSound(reinterpret_cast<const zenkit::VSound&>(vob));
    }
  else if(vob.type==zenkit::VirtualObjectType::oCZoneMusic) {
    wsound.addZone(reinterpret_cast<const zenkit::VZoneMusic&>(vob));
    }
  else if(vob.type==zenkit::VirtualObjectType::oCZoneMusicDefault) {
    wsound.setDefaultZone(reinterpret_cast<const zenkit::VZoneMusicDefault&>(vob));
    }
  }

static std::string upperName(std::string_view name) {
  std::string ret(name);
  for(char& c:ret)
    c = char(std::toupper(static_cast<unsigned char>(c)));
  return ret;
  }

void World::registerVob(std::string_view name, Vob* vob) {
  if(!name.empty() && vob!=nullptr)
    vobNames.emplace(upperName(name),vob);
  }

void World::unregisterVob(std::string_view name, Vob* vob) {
  if(name.empty())
    return;
  auto range = vobNames.equal_range(upperName(name));
  for(auto i=range.first; i!=range.second; ++i)
    if(i->second==vob) {
      vobNames.erase(i);
      return;
      }
  }

size_t World::setVobVisual(std::string_view name, bool show, bool collide) {
  size_t count = 0;
  auto   range = vobNames.equal_range(upperName(name));
  for(auto i=range.first; i!=range.second; ++i) {
    i->second->setVobVisual(show,collide);
    ++count;
    }
  return count;
  }

bool World::startVobMorphAnim(std::string_view name, std::string_view anim) {
  auto range = vobNames.equal_range(upperName(name));
  if(range.first==range.second)
    return false;
  range.first->second->startMorphAnim(upperName(anim));
  return true;
  }

Interactive* World::mobsiByName(std::string_view name) const {
  auto range = vobNames.equal_range(upperName(name));
  for(auto i=range.first; i!=range.second; ++i)
    if(auto* mob = dynamic_cast<Interactive*>(i->second))
      return mob;
  return nullptr;
  }

void World::setVobPosition(std::string_view name, const Tempest::Vec3& pos) {
  auto range = vobNames.equal_range(upperName(name));
  for(auto i=range.first; i!=range.second; ++i) {
    auto m = i->second->transform();
    m.set(3,0,pos.x);
    m.set(3,1,pos.y);
    m.set(3,2,pos.z);
    i->second->setGlobalTransform(m);
    }
  }

/// The focus name of all the mobs of the vob name (the name of the vob, not of the focus)
size_t World::setMobFocusName(std::string_view name, std::string_view focusSymbol) {
  size_t count = 0;
  auto   range = vobNames.equal_range(upperName(name));
  for(auto i=range.first; i!=range.second; ++i) {
    if(auto* mob = dynamic_cast<Interactive*>(i->second)) {
      mob->setFocusName(focusSymbol);
      ++count;
      }
    }
  return count;
  }

bool World::vobPosition(std::string_view name, Tempest::Vec3& pos) const {
  auto range = vobNames.equal_range(upperName(name));
  if(range.first==range.second)
    return false;
  pos = range.first->second->position();
  return true;
  }

void World::invalidateVobIndex() {
  wobj.invalidateVobIndex();
  }

const zenkit::IFocus& World::searchPolicy(const Npc& pl, TargetCollect& collAlgo, TargetType& collType, WorldObjects::SearchFlg& opt) const {
  opt      = WorldObjects::NoFlg;
  collAlgo = TARGET_COLLECT_FOCUS;
  collType = TARGET_TYPE_ALL;

  switch(pl.weaponState()) {
    case WeaponState::Fist:
    case WeaponState::W1H:
    case WeaponState::W2H:
      opt = WorldObjects::NoDeath;
      return game.script()->focusMelee();
    case WeaponState::Bow:
    case WeaponState::CBow:
      opt = WorldObjects::SearchFlg(WorldObjects::NoDeath | WorldObjects::NoUnconscious);
      return game.script()->focusRange();
    case WeaponState::Mage:{
      if(auto weapon = pl.inventory().activeWeapon()) {
        int32_t id  = weapon->spellId();
        auto&   spl = script().spellDesc(id);
        // mods of Ikarus change the focus of the magic for some spells (CoM: the lock picking)
        script().dmaSpellFocus(const_cast<Npc&>(pl),id);
        collAlgo = TargetCollect(spl.target_collect_algo);
        collType = TargetType(spl.target_collect_type);
        }
      opt = WorldObjects::SearchFlg(WorldObjects::NoDeath | WorldObjects::NoUnconscious);
      return game.script()->focusMage();
      }
    case WeaponState::NoWeapon:
      return game.script()->focusNorm();
    }
  return game.script()->focusNorm();
  }

void World::triggerOnStart(bool firstTime) {
  wobj.triggerOnStart(firstTime);
  }

const WayPoint *World::findPoint(std::string_view name, bool inexact) const {
  return wmatrix->findPoint(name,inexact);
  }

const WayPoint* World::findWayPoint(std::string_view name) const {
  return wmatrix->findWayPoint(name);
  }

const WayPoint* World::findWayPoint(const Tempest::Vec3& pos) const {
  return wmatrix->findWayPoint(pos,[](const WayPoint&){ return true; });
  }

const WayPoint* World::findWayPoint(const Tempest::Vec3& pos, const std::function<bool(const WayPoint&)>& f) const {
  return wmatrix->findWayPoint(pos,f);
  }

const WayPoint* World::findWayPoint(const Tempest::Vec3& pos, std::string_view name) const {
  return wmatrix->findWayPoint(pos,[name](const WayPoint& wp) -> bool {
    if(wp.isLocked())
      return false;
    if(!wp.checkName(name,false))
      return false;
    return true;
    });
  }

const WayPoint* World::findFreePoint(const Npc &npc, std::string_view name) const {
  if(auto p = npc.currentWayPoint()){
    if(p->isFreePoint() && p->checkName(name)) {
      return p;
      }
    }

  const auto pos = npc.centerPosition();
  return wmatrix->findFreePoint(pos,name,[&npc](const WayPoint& wp) -> bool {
    if(wp.isLocked())
      return false;
    if(!npc.canRayHitPoint(Tempest::Vec3(wp.pos.x,wp.pos.y+10,wp.pos.z)))
      return false;
    return true;
    });
  }

const WayPoint* World::findFreePoint(const Tempest::Vec3& pos, std::string_view name) const {
  return wmatrix->findFreePoint(pos,name,[](const WayPoint& wp) -> bool {
    if(wp.isLocked())
      return false;
    return true;
    });
  }

const WayPoint* World::findNextFreePoint(const Npc &npc, std::string_view name) const {
  auto pos = npc.centerPosition();
  auto cur = npc.currentWayPoint();
  if(cur!=nullptr && !cur->checkName(name)) {
    cur = nullptr;
    }
  auto filter = [&](const WayPoint& wp) {
    if(wp.isLocked() || &wp==cur)
      return false;
    if(!npc.canRayHitPoint(Tempest::Vec3(wp.pos.x,wp.pos.y+10,wp.pos.z)))
      return false;
    return true;
    };
  auto wp  = wmatrix->findFreePoint(pos, name, filter);
  return wp;
  }

const WayPoint* World::findNextWayPoint(const Npc &npc) const {
  auto pos     = npc.centerPosition();
  auto nearest = npc.currentWayPoint();
  if(nearest==nullptr || nearest->isFreePoint()) {
    nearest = findWayPoint(pos);
    }
  auto filter  = [&](const WayPoint& wp) {
    if(!npc.canRayHitPoint(Tempest::Vec3(wp.pos.x,wp.pos.y+10,wp.pos.z)))
      return false;
    return nearest != &wp;
    };
  return nearest ? findWayPoint(pos, filter) : nullptr;
  }

const WayPoint *World::findNextPoint(const WayPoint &pos) const {
  return wmatrix->findNextPoint(pos.position());
  }

const WayPoint& World::startPoint() const {
  return wmatrix->startPoint();
  }

const WayPoint& World::deadPoint() const {
  return wmatrix->deadPoint();
  }

void World::detectNpcNear(std::function<void (Npc &)> f) {
  wobj.detectNpcNear(f);
  }

void World::detectNpc(const Tempest::Vec3& p, const float r, const std::function<void(Npc&)>& f) {
  wobj.detectNpc(p.x,p.y,p.z,r,f);
  }

void World::detectItem(const Tempest::Vec3& p, const float r, const std::function<void(Item&)>& f) {
  wobj.detectItem(p.x,p.y,p.z,r,f);
  }

WayPath World::wayTo(const Npc &npc, const WayPoint &end) const {
  const auto npcPos = npc.centerPosition();

  auto begin = npc.currentWayPoint();
  if(begin==&end && MoveAlgo::isClose(npc,end)) {
    return WayPath();
    }
  if(begin==&end && !end.isConnected() && npc.canRayHitPoint(end.position()+Tempest::Vec3(0,10,0))) {
    WayPath ret;
    ret.add(end);
    return ret;
    }
  if(begin && begin->isConnected() && MoveAlgo::isClose(npc,*begin)) {
    return wmatrix->wayTo(&begin,1,npcPos,end);
    }
  auto near = wmatrix->findWayPoint(npcPos, [&npc](const WayPoint &wp) {
    if(!npc.canRayHitPoint(wp.pos))
      return false;
    return true;
    });

  if(near==nullptr) {
    // fallback to any closest point
    near = wmatrix->findWayPoint(npcPos, [](const WayPoint &wp) { return true; });
    }

  if(MoveAlgo::isClose(npc,*near) && near==&end)
    return WayPath();

  std::vector<const WayPoint*> wpoint;
  wpoint.push_back(near);
  for(auto& i:near->connections()) {
    auto p = i.point->position();
    if(npc.canRayHitPoint(Tempest::Vec3(p.x,p.y+10,p.z)))
      wpoint.push_back(i.point);
    }

  return wmatrix->wayTo(wpoint.data(),wpoint.size(),npcPos,end);
  }

GameScript& World::script() const {
  return *game.script();
  }

const VersionInfo& World::version() const {
  return game.version();
  }

void World::assignRoomToGuild(std::string_view r, int32_t guildId) {
  auto room = std::string(r);
  for(auto& i:room)
    i = char(std::toupper(i));

  if(auto rx=portalAt(room)){
    rx->guild=guildId;
    return;
    }

  Tempest::Log::d("room not found: ",room);
  }

int32_t World::guildOfRoom(const Tempest::Vec3& pos) {
  std::string_view tg = roomAt(pos);
  if(auto room=portalAt(tg)) {
    if(room->guild==GIL_PUBLIC) //FIXME: proper portal implementation
      return room->guild;
    }
  return GIL_NONE;
  }

std::string_view World::roomName(std::string_view portalName) {
  // S:<room>_<texture>
  size_t b = portalName.find(':');
  if(b==std::string::npos)
    return "";
  b++;

  size_t e=portalName.find('_');
  if(e==std::string::npos || b>e)
    return "";
  return portalName.substr(b,e-b);
  }

int32_t World::guildOfRoom(std::string_view portalName) {
  auto name = roomName(portalName);
  if(name.empty())
    return -1;

  for(size_t i=0;i<bsp.sectors.size();++i) {
    auto& s = bsp.sectors[i].name;
    if(s==name)
      return bsp.sectorsData[i].guild;
    }
  return GIL_NONE;
  }
