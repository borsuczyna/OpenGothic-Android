#pragma once

#include <zenkit/vobs/Misc.hh>
#include <zenkit/vobs/Trigger.hh>
#include <string>
#include <memory>

#include "world/objects/vob.h"
#include "world/collisionzone.h"
#include "physics/dynamicworld.h"

class Npc;
class World;

namespace zenkit { struct INpc; }

class TriggerEvent final {
  public:
    enum Type : uint8_t {
      T_Trigger,
      T_Untrigger,
      T_Enable,
      T_Disable,
      T_ToggleEnable,
      T_Touch,
      T_StartupFirstTime,
      T_Startup,
      T_Move,
      };

    TriggerEvent()=default;
    TriggerEvent(std::string target, std::string emitter, Type type):target(std::move(target)), emitter(std::move(emitter)), type(type){}
    TriggerEvent(std::string target, std::string emitter, uint64_t t, Type type)
      :target(std::move(target)), emitter(std::move(emitter)),type(type),timeBarrier(t){}

    void              save(Serialize& fout) const;
    void              load(Serialize &fin);

    std::string       target;
    std::string       emitter;
    Type              type        = T_Trigger;
    uint64_t          timeBarrier = 0;
    /// The npc that has set it off (the user of a mob): oCTriggerScript runs its function with SELF set to it, like
    /// the original engine (CoM SQ127 checks SELF==PC_HERO). Not saved: an event of a save runs with SELF as it is
    std::shared_ptr<zenkit::INpc> instigator;
    struct {
      zenkit::MoverMessageType msg = zenkit::MoverMessageType::FIXED_DIRECT;
      int32_t                  key = 0;
      } move;
  };

class AbstractTrigger : public Vob {
  public:
    AbstractTrigger(Vob* parent, World& world, const zenkit::VirtualObject& data, Flags flags);
    virtual ~AbstractTrigger();

    std::string_view             name() const;
    bool                         isEnabled() const;
    bool                         hasDelayedEvents() const;

    void                         processDelayedEvents();
    void                         processEvent(const TriggerEvent& evt);
    virtual void                 onIntersect(Npc& n);
    virtual void                 tick(uint64_t dt);

    void                         save(Serialize& fout) const override;
    void                         load(Serialize &fin) override;
    /// CHANGEVOBCOLLISION of the scripts: zCVob.collDetectionDynamic of a trigger switches its reaction to a touch
    void                         setVobVisual(bool show, bool collideDynamic) override;

    /// The state of an original save: how many times it has fired yet and whether it is enabled
    void                         importOriginal(int32_t countLeft, bool enabled);

  protected:
    struct Cb : DynamicWorld::BBoxCallback {
      Cb(AbstractTrigger* tg):tg(tg) {}
      void onCollide(DynamicWorld::BulletBody &other) override;
      AbstractTrigger* tg;
      };

    virtual void                 onTrigger(const TriggerEvent& evt) = 0;
    virtual void                 onUntrigger(const TriggerEvent& evt);
    virtual void                 onGotoMsg(const TriggerEvent& evt);
    void                         moveEvent() override;

    bool                         hasTicksEnabled() const;
    void                         enableTicks();
    void                         disableTicks();
    const std::vector<Npc*>&     intersections() const;

    void                         implProcessEvent(const TriggerEvent& evt);

  private:
    Cb                           callback;
    DynamicWorld::BBoxBody       box;
    CollisionZone                boxNpc;
    Tempest::Vec3                bboxSize, bboxOrigin;

    uint64_t                     fireDelay          = 0;
    uint64_t                     retriggerDelay     = 0;
    uint32_t                     maxActivationCount = uint32_t(-1);
    bool                         sendUntrigger      = true;
    bool                         reactToOnTrigger   = true;
    bool                         reactToOnTouch     = true;
    bool                         respondToNpc       = true;
    bool                         respondToPlayer    = true;
    bool                         respondToObject    = true;
    // zCVob.collDetectionDynamic: without it the original does not touch the trigger, only another trigger or a script fires
    // it (Gothic 2: EVT_CRYPT_ROOM_01_TRIGGERENTRANCE has it and fires EVT_CRYPT_ROOM_01_TRIGGERSCRIPTENTRANCE, that has not;
    // CoM switches TOMASHISTORY_SCRIPT_01/02 on with CHANGEVOBCOLLISION in the dialog DIA_TOMAS_WORK)
    bool                         collideDynamic     = true;
    bool                         touchNeedsCollide  = false;

    uint32_t                     emitCount = 0;
    bool                         disabled  = false;
    uint64_t                     emitTimeLast = 0;

    TriggerEvent                 delayedEvent;
    bool                         ticksEnabled = false;

  protected:
    std::string                  vobName;
    std::string                  target;
  };
