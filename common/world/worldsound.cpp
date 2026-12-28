#include "worldsound.h"

#include <Tempest/SoundEffect>

#include "camera.h"
#include "game/definitions/musicdefinitions.h"
#include "game/gamesession.h"
#include "game/serialize.h"
#include "world/triggers/abstracttrigger.h"
#include "world/objects/npc.h"
#include "world/objects/sound.h"
#include "sound/soundfx.h"
#include "utils/string_frm.h"
#include "world.h"
#include "game/gamescript.h"
#include "gamemusic.h"
#include "gothic.h"
#include "resources.h"

#include <cctype>

const float WorldSound::maxDist   = 7000; // 70 meters
const float WorldSound::talkRange = 2000;

struct WorldSound::WSound final {
  Sound          current;
  const SoundFx* eff0 = nullptr;
  const SoundFx* eff1 = nullptr;

  std::string    vobName;
  Tempest::Vec3  pos;
  float          sndRadius      = 2500;

  bool           loop           = false;
  bool           active         = false;
  uint64_t       delay          = 0;
  uint64_t       delayVar       = 0;
  uint64_t       restartTimeout = 0;

  gtime          sndStart;
  gtime          sndEnd;
  };

struct WorldSound::Zone final {
  Tempest::Vec3 bbox[2]={};
  std::string   name;
  int32_t       priority = 0;
  bool          enabled = true;
  bool          ellipsoid = false;
  bool          checkPos(const Tempest::Vec3& v) const { return checkPos(v.x, v.y, v.z); }
  bool          checkPos(float x, float y, float z) const {
    const bool inside =
        bbox[0].x <= x && x<bbox[1].x &&
        bbox[0].y <= y && y<bbox[1].y &&
        bbox[0].z <= z && z<bbox[1].z;
    if(!inside || !ellipsoid)
      return inside;
    const auto half = (bbox[1]-bbox[0])*0.5f;
    if(half.x<=0.f || half.y<=0.f || half.z<=0.f)
      return false;
    const auto offset = Tempest::Vec3(x,y,z)-(bbox[1]+bbox[0])*0.5f;
    return offset.x*offset.x/(half.x*half.x) +
           offset.y*offset.y/(half.y*half.y) +
           offset.z*offset.z/(half.z*half.z) <= 1.f;
    }
  };

void WorldSound::Effect::setOcclusion(float v) {
  occ = v;
  eff.setVolume(occ*vol);
  }

void WorldSound::Effect::setVolume(float v) {
  vol = v;
  eff.setVolume(occ*vol);
  }

WorldSound::WorldSound(GameSession &game, World& owner)
  :game(game), owner(owner) {
  plPos = {-1000000,-1000000,-1000000};
  effect.reserve(256);
  }

WorldSound::~WorldSound() {
  }

void WorldSound::setDefaultZone(const zenkit::VZoneMusic &vob) {
  def.reset(new Zone());
  def->bbox[0] = {vob.bbox.min.x, vob.bbox.min.y, vob.bbox.min.z};
  def->bbox[1] = {vob.bbox.max.x, vob.bbox.max.y, vob.bbox.max.z};
  def->name    = vob.vob_name;
  def->enabled = vob.enabled && vob.s_local_enabled;
  }

void WorldSound::addZone(const zenkit::VZoneMusic &vob) {
  Zone z;
  z.bbox[0] = {vob.bbox.min.x, vob.bbox.min.y, vob.bbox.min.z};
  z.bbox[1] = {vob.bbox.max.x, vob.bbox.max.y, vob.bbox.max.z};
  z.name    = vob.vob_name;
  z.priority = vob.priority;
  z.enabled = vob.enabled && vob.s_local_enabled;
  z.ellipsoid = vob.ellipsoid;

  zones.emplace_back(std::move(z));
  }

size_t WorldSound::setZoneEnabled(std::string_view name, bool enabled) {
  auto matches = [name](std::string_view candidate) {
    if(candidate.size()!=name.size())
      return false;
    for(size_t i=0; i<name.size(); ++i)
      if(std::toupper(uint8_t(candidate[i]))!=std::toupper(uint8_t(name[i])))
        return false;
    return true;
    };
  size_t count = 0;
  auto apply = [&](Zone& zone) {
    if(!matches(zone.name))
      return;
    if(zone.enabled!=enabled)
      nextSoundUpdate = 0;
    zone.enabled = enabled;
    ++count;
    };
  for(auto& zone:zones)
    apply(zone);
  if(def!=nullptr)
    apply(*def);
  return count;
  }

void WorldSound::save(Serialize& fout) const {
  fout.setEntry("worlds/",owner.name(),"/music-zones");
  fout.write(uint32_t(zones.size()+(def!=nullptr ? 1 : 0)));
  for(auto& zone:zones)
    fout.write(zone.name,uint8_t(zone.enabled));
  if(def!=nullptr)
    fout.write(def->name,uint8_t(def->enabled));

  fout.setEntry("worlds/",owner.name(),"/sound-zones");
  fout.write(uint32_t(worldEff.size()));
  for(auto& sound:worldEff) {
    const uint64_t remaining = sound.restartTimeout>owner.tickCount() ? sound.restartTimeout-owner.tickCount() : 0;
    fout.write(sound.vobName,uint8_t(sound.active),remaining);
    }
  }

void WorldSound::load(Serialize& fin) {
  // Optional entry keeps older saves valid; ZEN defaults apply when absent.
  if(fin.setEntry("worlds/",owner.name(),"/music-zones")) {
    uint32_t count = 0;
    fin.read(count);
    for(uint32_t i=0; i<count; ++i) {
      std::string name;
      uint8_t enabled = 0;
      fin.read(name,enabled);
      setZoneEnabled(name,enabled!=0);
      }
    }
  if(fin.setEntry("worlds/",owner.name(),"/sound-zones")) {
    uint32_t count = 0;
    fin.read(count);
    for(uint32_t i=0; i<count; ++i) {
      std::string name;
      uint8_t active = 0;
      uint64_t remaining = 0;
      fin.read(name,active,remaining);
      // ZEN order disambiguates duplicate names; do not apply an old slot to
      // an unrelated sound after a changed world file.
      if(i>=worldEff.size() || worldEff[i].vobName!=name)
        continue;
      worldEff[i].active = active!=0;
      const auto now = owner.tickCount();
      worldEff[i].restartTimeout = now+std::min(remaining,UINT64_MAX-now);
      }
    }
  nextSoundUpdate = 0;
  }

void WorldSound::addSound(const zenkit::VSound &vob) {
  WSound s;
  s.vobName   = vob.vob_name;
  s.loop      = vob.mode==zenkit::SoundMode::LOOP;
  s.active    = vob.initially_playing;
  s.delay     = uint64_t(vob.random_delay * 1000);
  s.delayVar  = uint64_t(vob.random_delay_var * 1000);
  s.eff0      = Gothic::inst().loadSoundFx(vob.sound_name);

  s.pos       = {vob.position.x,vob.position.y,vob.position.z};
  s.sndRadius = vob.radius;

  if(vob.type==zenkit::VirtualObjectType::zCVobSoundDaytime) {
    auto& prDay = (const zenkit::VSoundDaytime&) vob;
    float b     = prDay.start_time;
    float e     = prDay.end_time;

    s.sndStart = gtime(int(b),int(b*60)%60);
    s.sndEnd   = gtime(int(e),int(e*60)%60);
    s.eff1     = Gothic::inst().loadSoundFx(prDay.sound_name2);
    } else {
    s.sndStart = gtime(0,0);
    s.sndEnd   = gtime(24,0);
    }

  worldEff.emplace_back(std::move(s));
  }

Sound WorldSound::addDlgSound(std::string_view s, const Tempest::Vec3& pos, float range, uint64_t& timeLen) {
  if(!isInListenerRange(pos,range))
    return Sound();
  auto snd = Resources::loadSoundBuffer(s);
  if(snd.isEmpty())
    return Sound();

  auto ret = implAddSound(game.loadSound(snd), pos, range);
  if(ret.isEmpty())
    return Sound();

  //WA for https://github.com/Try/OpenGothic/issues/922
  static float fixupMultiplyer = 2.f;

  std::lock_guard<std::mutex> guard(sync);
  initSlot(*ret.val);
  ret.setVolume(fixupMultiplyer);
  timeLen = snd.timeLength();
  effect.emplace_back(ret.val);
  return ret;
  }

Sound WorldSound::implAddSound(const SoundFx& eff, const Tempest::Vec3& pos, float rangeMax) {
  bool loop = false;
  auto ret = implAddSound(game.loadSound(eff,loop), pos,rangeMax);
  ret.setLooping(loop);
  return ret;
  }

Sound WorldSound::implAddSound(Tempest::SoundEffect&& eff, const Tempest::Vec3& pos, float rangeMax) {
  if(eff.isEmpty())
    return Sound();
  auto ex = std::make_shared<Effect>();
  eff.setPosition(pos);
  eff.setMaxDistance(rangeMax);

  ex->eff     = std::move(eff);
  ex->pos     = pos;
  ex->vol     = ex->eff.volume();
  ex->maxDist = rangeMax;
  ex->setOcclusion(0);

  return Sound(ex, pos);
  }

void WorldSound::tick(Npc& player) {
  std::lock_guard<std::mutex> guard(sync);

  auto cx = game.camera().listenerPosition();
  plPos = cx.pos;

  game.updateListenerPos(cx);

  for(auto& i:worldEff) {
    if(!i.active || !i.current.isFinished())
      continue;
    if(i.current.isFinished())
      i.current = Sound();

    if(i.restartTimeout>owner.tickCount() && !i.loop)
      continue;

    if(!isInListenerRange(i.pos,i.sndRadius))
      continue;

    auto time = owner.time();
    time = gtime(0,time.hour(),time.minute());

    const SoundFx* snd = nullptr;
    if(i.sndStart<= time && time<i.sndEnd) {
      snd = i.eff0;
      } else {
      snd = i.eff1;
      }

    if(snd==nullptr)
      continue;

    i.current = implAddSound(*snd,i.pos,i.sndRadius);
    if(!i.current.isEmpty()) {
      effect.emplace_back(i.current.val);
      i.current.play();
      }

    i.restartTimeout = owner.tickCount() + i.delay;
    if(i.delayVar>0)
      i.restartTimeout += uint64_t(std::rand())%i.delayVar;

    if(!i.loop)
      i.active = false;
    }

  tickSlot(effect);
  tickSlot(effect3d);
  for(auto& i:freeSlot)
    tickSlot(*i.second);
  tickSoundZone(player);
  }

void WorldSound::stopAllSounds() {
  std::lock_guard<std::mutex> guard(sync);
  auto stop = [](Effect& sound) {
    // NPCs, vobs and effects may still own a Sound sharing this slot. Clearing
    // only the world's vectors would leave those sounds playing (or looping).
    sound.active = false;
    sound.loop   = false;
    sound.eff    = Tempest::SoundEffect();
    };
  for(auto& sound:effect)
    stop(*sound);
  for(auto& sound:effect3d)
    stop(*sound);
  for(auto& sound:freeSlot)
    stop(*sound.second);
  for(auto& sound:worldEff) {
    if(sound.current.val!=nullptr)
      stop(*sound.current.val);
    sound.current = Sound();
    }
  effect.clear();
  effect3d.clear();
  freeSlot.clear();
  }

/// The sounds that a character makes: they have its place
void WorldSound::stopSoundsAt(const Tempest::Vec3& pos, float radius) {
  std::lock_guard<std::mutex> guard(sync);
  auto stop = [&](Effect& sound) {
    if((sound.pos-pos).quadLength()>radius*radius)
      return;
    sound.active = false;
    sound.loop   = false;
    sound.eff    = Tempest::SoundEffect();
    };
  for(auto& sound:effect3d)
    stop(*sound);
  for(auto& sound:freeSlot)
    stop(*sound.second);
  }

bool WorldSound::execTriggerEvent(const TriggerEvent& e) {
  if(e.type!=TriggerEvent::T_Trigger && e.type!=TriggerEvent::T_Untrigger)
    return false;
  std::lock_guard<std::mutex> guard(sync);
  bool emitted=false;
  for(auto& i:worldEff)
    if(i.vobName==e.target) {
      i.active = e.type==TriggerEvent::T_Trigger;
      i.restartTimeout = 0;
      if(!i.active) {
        // The effect vector shares the slot. Releasing just current would
        // leave the source playing until its natural end (or forever in a loop).
        if(i.current.val!=nullptr) {
          i.current.val->active = false;
          i.current.val->loop = false;
          i.current.val->eff = Tempest::SoundEffect();
          }
        i.current = Sound();
        }
      emitted = true;
      }
  return emitted;
  }

void WorldSound::tickSoundZone(Npc& player) {
  if(owner.tickCount()<nextSoundUpdate)
    return;
  nextSoundUpdate = owner.tickCount()+5*1000;

  Zone* zone = nullptr;
  if(currentZone!=nullptr && currentZone!=def.get() && currentZone->enabled && currentZone->checkPos(plPos)) {
    zone = currentZone;
    }
  // Re-evaluate overlapping zones even while still inside the previous one.
  // Preserve the current zone only for ties, avoiding boundary oscillation.
  for(auto& z:zones)
    if(z.enabled && z.checkPos(plPos) && (zone==nullptr || z.priority>zone->priority))
      zone = &z;
  if(zone==nullptr && def!=nullptr && def->enabled)
    zone = def.get();

  gtime time  = owner.time().timeInDay();
  bool  isDay = (gtime(4,0)<=time && time<=gtime(21,0));
  bool  isFgt = owner.isTargeted(player) || player.isDead();

  GameMusic::Tags mode = GameMusic::Std;
  if(isFgt) {
    if(player.weaponState()==WeaponState::NoWeapon) {
      mode  = GameMusic::Thr;
      } else {
      mode = GameMusic::Fgt;
      }
    }
  GameMusic::Tags tags = GameMusic::mkTags(isDay ? GameMusic::Day : GameMusic::Ngt,mode);

  if(zoneInitialized && currentZone==zone && currentTags==tags)
    return;

  if(currentZone!=zone && zone!=nullptr) {
    // mods of Ikarus and LeGo: the player has entered a place. The script gets the name of the music theme, not of the zone:
    // oCZoneMusic::GetNewTheme (0x641ba0) drops the first word of the zone ("SWAMP_SWP") and adds the time of day and the mood,
    // so that the script reads "SWP_DAY_STD" and compares its beginning with "SWP_".
    std::string_view word = zone->name;
    if(const size_t sep = word.find('_'); sep!=std::string_view::npos)
      word = word.substr(sep+1);
    const std::string_view mood = mode==GameMusic::Fgt ? "FGT" : (mode==GameMusic::Thr ? "THR" : "STD");
    const string_frm       theme(word,'_',(isDay ? "DAY" : "NGT"),'_',mood);
    owner.script().dmaZoneMusic(theme);
    }
  currentZone = zone;
  currentTags = tags;
  zoneInitialized = true;
  if(zone==nullptr) {
    // Silence only the zone track; explicit CoM track overrides still play.
    GameMusic::inst().clearZoneMusic();
    return;
    }

  Zone*           zTry[]    = {zone, def.get()};
  GameMusic::Tags dayTry[]  = {isDay ? GameMusic::Day : GameMusic::Ngt, GameMusic::Day};
  GameMusic::Tags modeTry[] = {mode, mode==GameMusic::Thr ? GameMusic::Fgt : GameMusic::Std, GameMusic::Std};

  // multi-fallback strategy
  for(auto zone:zTry)
    for(auto day:dayTry)
      for(auto mode:modeTry) {
        if(zone==nullptr || !zone->enabled)
          continue;
        const size_t sep = zone->name.find('_');
        const char*  tag = zone->name.c_str();
        if(sep!=std::string::npos)
          tag = tag+sep+1;

        tags = GameMusic::mkTags(day,mode);
        if(setMusic(tag,tags))
          return;
        }
  }

void WorldSound::tickSlot(std::vector<PEffect>& effect) {
  for(size_t i=0;i<effect.size();) {
    auto& e = *effect[i];
    if(e.eff.isFinished() && !(e.loop && e.active)){
      effect[i]=std::move(effect.back());
      effect.pop_back();
      } else {
      ++i;
      }
    }
  for(auto& i:effect) {
    tickSlot(*i);
    }
  }

void WorldSound::tickSlot(Effect& slot) {
  if(slot.eff.isFinished()) {
    if(!slot.loop)
      return;
    slot.eff.play();
    }

  if(slot.ambient) {
    slot.setOcclusion(1.f);
    } else {
    auto  dyn  = owner.physic();
    auto  head = plPos;
    auto  pos  = slot.pos;
    float occ  = 1;

    if((pos-head).quadLength()<slot.maxDist*slot.maxDist)
      occ = dyn->soundOclusion(head, pos);
    slot.setOcclusion(std::max(0.f,1.f-occ));
    }
  }

void WorldSound::initSlot(WorldSound::Effect& slot) {
  auto  dyn = owner.physic();
  auto  pos = slot.pos;
  float occ = dyn->soundOclusion(plPos, pos);
  slot.setOcclusion(std::max(0.f,1.f-occ));
  }

bool WorldSound::setMusic(std::string_view zone, GameMusic::Tags tags) {
  bool             isDay = (tags&GameMusic::Ngt)==0;
  std::string_view smode = "STD";
  if(tags&GameMusic::Thr)
    smode = "THR";
  if(tags&GameMusic::Fgt)
    smode = "FGT";

  string_frm name(zone,'_',(isDay ? "DAY" : "NGT"),'_',smode);
  if(auto* theme = Gothic::musicDef()[name]) {
    GameMusic::inst().setMusic(*theme,tags);
    return true;
    }
  return false;
  }

bool WorldSound::isInListenerRange(const Tempest::Vec3& pos, float sndRgn) const {
  float dist = sndRgn+800;
  return (pos-plPos).quadLength()<dist*dist;
  }

bool WorldSound::canSeeSource(const Tempest::Vec3& p) const {
  auto dyn = owner.physic();
  for(auto& i:effect3d) {
    auto rc = dyn->ray(p, i->pos);
    if(!rc.hasCol)
      return true;
    }
  return false;
  }

void WorldSound::aiOutput(const Tempest::Vec3& pos, std::string_view outputname) {
  if(isInListenerRange(pos,talkRange)){
    std::lock_guard<std::mutex> guard(sync);
    Gothic::inst().emitGlobalSound(Resources::loadSoundBuffer(string_frm(outputname,".wav")));
    }
  }
