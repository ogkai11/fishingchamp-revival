// State 6 procedure. Tutorial (later phase L7; Island.flm is not installed). Init, Update.
//
// ctor (0xa188 bytes).
// G1: empty skeleton. The real screen arrives in the phase named above.
#pragma once

#include "fl_main/procs/proc.h"

namespace fc {

class TutorialProc final : public Proc {
 public:
  const char* name() const override { return "TutorialProc"; }
};

}  // namespace fc
