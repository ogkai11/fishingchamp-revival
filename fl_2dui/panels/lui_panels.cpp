#include "fl_2dui/panels/lui_panels.h"

#include "fl_2dui/panels/cash_panels.h"
#include "fl_2dui/panels/cook_panels.h"
#include "fl_2dui/panels/quest_panels.h"

namespace fc::ui::lui {

void register_lui_panels() {
  register_quest_panels();
  register_cook_panels();
  register_cash_panels();
}

}  // namespace fc::ui::lui
