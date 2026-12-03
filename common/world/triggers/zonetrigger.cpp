#include "zonetrigger.h"

#include <zenkit/vobs/Trigger.hh>

#include "world/objects/npc.h"
#include "world/world.h"

ZoneTrigger::ZoneTrigger(Vob* parent, World &world, const zenkit::VTriggerChangeLevel& trig, Flags flags)
  :AbstractTrigger(parent,world,trig,flags){
  levelName = trig.level_name;
  startVobName = trig.start_vob;
  }

void ZoneTrigger::onIntersect(Npc &n) {
  if(!n.isPlayer())
    return;
  // the original (oCTriggerChangeLevel::TriggerTarget): a player transformed by a spell is transformed back
  // (oCSpell::EndTimedEffect) and stays in this world, the trigger changes the level the next time
  if(n.isTransformedBySpell()) {
    n.transformBack();
    return;
    }
  world.triggerChangeWorld(levelName, startVobName);
  }
