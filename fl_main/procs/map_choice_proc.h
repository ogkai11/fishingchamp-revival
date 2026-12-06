// State 3 procedure. Never entered in the original log; kept empty (PLAN §1.5). Init, Update.
//
// ctor (0x120 bytes).
// G1: empty skeleton. The real screen arrives in the phase named above.
#pragma once

#include "fl_main/procs/proc.h"

namespace fc {

class MapChoiceProc final : public Proc {
 public:
  const char* name() const override { return "MapChoiceProc"; }
};

}  // namespace fc
