#include "earthquake.h"

#include <Tempest/Log>

#include "game/gamescript.h"
#include "world/world.h"

using namespace Tempest;

Earthquake::Earthquake(Vob* parent, World& world, const zenkit::VEarthquake& data, Flags flags)
  : AbstractTrigger(parent,world,data,flags), radius(data.radius), duration(data.duration),
    amplitude(data.amplitude.x,data.amplitude.y,data.amplitude.z) {
  }

void Earthquake::onTrigger(const TriggerEvent&) {
  const uint64_t len = duration>0 ? uint64_t(duration*1000.f) : 0;
  quake = world.globalFx()->startQuake(position(),radius,len,amplitude);
  Log::d("earthquake \"", name(), "\": radius ", radius, ", ", duration, " s");
  world.script().dmaEarthquake(true);    // Spine hooks zCEarthquake::OnTrigger (the vibration of the gamepad)
  }

void Earthquake::onUntrigger(const TriggerEvent&) {
  quake = GlobalFx();
  world.script().dmaEarthquake(false);
  }
