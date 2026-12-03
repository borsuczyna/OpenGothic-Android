#pragma once

#include "abstracttrigger.h"
#include "world/objects/globalfx.h"

class World;

/// zCEarthquake: triggered, it shakes the camera of the player in its radius for its time (or until it is untriggered)
class Earthquake : public AbstractTrigger {
  public:
    Earthquake(Vob* parent, World& world, const zenkit::VEarthquake& data, Flags flags);

    void onTrigger  (const TriggerEvent& evt) override;
    void onUntrigger(const TriggerEvent& evt) override;

  private:
    float         radius   = 0;
    float         duration = 0; // in seconds, 0 or less: until it is untriggered
    Tempest::Vec3 amplitude;
    GlobalFx      quake;
  };
