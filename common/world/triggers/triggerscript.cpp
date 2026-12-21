#include "triggerscript.h"

#include <zenkit/vobs/Trigger.hh>
#include <Tempest/Log>

#include "world/world.h"

TriggerScript::TriggerScript(Vob* parent, World &world, const zenkit::VTriggerScript& data, Flags flags)
  :AbstractTrigger(parent,world,data,flags) {
  function = data.function;
  }

void TriggerScript::onTrigger(const TriggerEvent &evt) {
  AbstractTrigger::onTrigger(evt);
  if(function.empty())
    return;
  // the original engine runs the function with SELF set to the npc that has set the trigger off (the user of a mob);
  // without one SELF stays as it is
  auto& vm   = world.script().getVm();
  auto* self = vm.global_self();
  auto  prev = self!=nullptr ? self->get_instance() : nullptr;
  if(self!=nullptr && evt.instigator!=nullptr)
    self->set_instance(evt.instigator);
  try {
    vm.call_function(function);
    }
  catch(const std::exception& e){
    Tempest::Log::e("Triggerscript: \"", vobName, "\" - ", e.what());
    }
  if(self!=nullptr && evt.instigator!=nullptr)
    self->set_instance(prev);
  }
