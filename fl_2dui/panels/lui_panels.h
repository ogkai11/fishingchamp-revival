// Phase LUI: the client windows of the world-side features (quests L2, bait collection and
// cooking L3, cash shop / item use / lucky box / rename / Kinyo-Sena unlock L5). See docs/lui.md.
#pragma once

namespace fc::ui::lui {

// Registers every LUI panel class. Called at the end of items::register_item_panels(), so the
// LUI classes replace G5UI's cash-shop stub and confirmation box (both before UiRoot::create).
void register_lui_panels();

}  // namespace fc::ui::lui
