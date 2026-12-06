# world (phases W2-W4, G6w): the in-process world service (server rules).
# W2: session, characters, save file, world-entry pushes. data/world_rules.json is embedded.
# W3: inventory, equipment, shop, selling, durability (inventory.*, shop.*, world_items.cpp).
# L3: bait collection and cooking (cook_rules.*, cooking_map.*, bait_collection.*, cooking.*,
#     world_cooking.cpp).
set(FC_WORLD_GEN "${CMAKE_BINARY_DIR}/generated/world")
add_custom_command(
  OUTPUT "${FC_WORLD_GEN}/world_rules_embedded.inc"
  COMMAND "${CMAKE_COMMAND}" -D "IN=${PROJECT_SOURCE_DIR}/data/world_rules.json"
          -D "OUT=${FC_WORLD_GEN}/world_rules_embedded.inc" -D NAME=kWorldRulesJson
          -P "${PROJECT_SOURCE_DIR}/cmake/embed_text.cmake"
  DEPENDS "${PROJECT_SOURCE_DIR}/data/world_rules.json" "${PROJECT_SOURCE_DIR}/cmake/embed_text.cmake"
  COMMENT "Embedding data/world_rules.json"
  VERBATIM)

fc_add_module(fc_world
  SOURCES
    rules.cpp rules.h
    profile.cpp profile.h
    world_service.cpp world_service.h
    chat.cpp   # HUD: ChatReq -> ChatNotify echo
    inventory.cpp inventory.h
    shop.cpp shop.h
    world_items.cpp
    progression.cpp progression.h
    fishing_progress.cpp fishing_progress.h
    fishing_rules.cpp fishing_rules.h
    fishing.cpp fishing.h
    catch_map.cpp catch_map.h  # L11: the place-caught field (A-L11-01)
    cash_rules.cpp cash_rules.h
    cash_shop.cpp cash_shop.h
    item_use.cpp item_use.h
    cash_service.cpp cash_service.h
    world_cash.cpp
    aquarium_data.cpp aquarium_data.h
    aquarium_rules.cpp aquarium_rules.h
    aquarium.cpp aquarium.h
    presence.cpp presence.h presence_world.cpp
    bot_rules.h bots.cpp bots.h
    quest_log.cpp quest_log.h quest_rules.h quests.cpp quests.h
    cook_rules.cpp cook_rules.h cook_host.h
    cooking_map.cpp cooking_map.h
    bait_collection.cpp bait_collection.h
    cooking.cpp cooking.h
    world_cooking.cpp
    tournament_rules.h tournament_log.h tournament.cpp tournament.h  # L4
    "${FC_WORLD_GEN}/world_rules_embedded.inc"
  DEPS fc_core fc_assets fl_network fl_data)
target_include_directories(fc_world PRIVATE "${CMAKE_BINARY_DIR}/generated")
