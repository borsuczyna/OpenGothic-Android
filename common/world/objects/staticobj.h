#pragma once

#include "graphics/objvisual.h"
#include "vob.h"

class StaticObj : public Vob {
  public:
    StaticObj(Vob* parent, World& world, const zenkit::VirtualObject& vob, Flags flags);

    /// [ENGINE] zAmbientVobsEnabled is 0: the vobs with isAmbient are not drawn (the original: zCVob::Render and
    /// zCBspLeaf::AddVobsToRenderListOutdoor skip them while the flag of the engine at 0x8A8AC0 is 0; CoM sets it from
    /// the option of its menu of the graphics). Without the key they are drawn, as in the original.
    static bool ambientVobsHidden();

    void  setVobVisual(bool show, bool collideDynamic) override;
    void  startMorphAnim(std::string_view name) override;

  protected:
    void  filterVisual() override;
    void  visualInfo(const std::function<void(std::string_view,bool)>& f) const override;

  private:
    void  moveEvent() override;
    bool  setMobState(std::string_view scheme,int32_t st) override;
    bool  isFilteredOut() const;

    ObjVisual   visual;
    std::string scheme;
    bool        shown    = true;    // what the zen file and the scripts of the mod want
    bool        filtered = false;   // hidden by VisualFilter or as an ambient vob, the only reasons to hide it here
    bool        ambient  = false;   // isAmbient of the zen file
  };

