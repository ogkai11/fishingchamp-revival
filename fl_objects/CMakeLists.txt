# fl_objects (phases R2, R3, G3, G4a, G4b): avatars + fishing FSM, fish, line, tension HUD, camera.
# R2: avatar model manager (FLAvatarModelMng) and the avatar look (FLBasicBaseAvatar base).
# R3: the world scene: FLCamera, LeHMap terrain + water, LeSkyBox, placed objects, sun/clock.
fc_add_module(fl_objects
  SOURCES
    avatar_model_mng.cpp avatar_model_mng.h
    base_avatar.cpp base_avatar.h
    le3d_math.h
    camera.cpp camera.h
    scene_texture.cpp scene_texture.h
    sun_light.cpp sun_light.h
    sky.cpp sky.h
    terrain.cpp terrain.h
    map_objects.cpp map_objects.h
    world_scene.cpp world_scene.h
    # G3: picking (FLMouse / LeHMap pick functions) and FLMyAvatar S0/S1 + the sit flow
    picking.cpp picking.h
    my_avatar.cpp my_avatar.h
    # L6c: FLOtherAvatar (per-frame FSM; cork / bait / line through G4a's fishing_visuals)
    other_avatar.cpp other_avatar.h
    # G4a: cork / bait / cast cursor / fishing line / CKWAVE ring of the seated avatar
    fishing_visuals.cpp fishing_visuals.h
    cork_window.cpp cork_window.h
    # G4c: the hooked fish's swim (FLFish hooked state), its FGTWAVE rings and FIGHTPTC burst
    fish_swim.cpp fish_swim.h
    fish_model.cpp fish_model.h  # FIX3: FLFish, the caught fish in the hand (S8)
    # L1a: aquarium fish behaviour (FLAquaFish / FLAquaFishMng / FLAquaForm, headless)
    aqua/aqua_math.cpp aqua/aqua_math.h aqua/aqua_tank.cpp aqua/aqua_tank.h
    aqua/aqua_fish.cpp aqua/aqua_fish.h aqua/aqua_fish_mng.cpp aqua/aqua_fish_mng.h
    # L1c: the aquarium room at draw time (walls, water, objects, fish models, particles)
    aqua/aqua_render.cpp aqua/aqua_render.h
  DEPS fc_core fc_render fc_assets fl_data fl_fishing fl_sfx_core)

# GCORE: the headless fishing logic of FLMyAvatar (FSM S2..S13, aim/cast, strike detector, cork
# bite patterns, reel input, tension system). No rendering, no network: it emits messages and
# events (fishing/fishing_events.h) that G4a/G4b wire to visuals, sound, UI and fl_network
# (fishing/net_adapter.h). See docs/fishing.md.
add_library(fl_fishing STATIC
  fishing/orig_math.h
  fishing/fishing_tables.h
  fishing/fishing_events.h
  fishing/strike_detector.cpp fishing/strike_detector.h
  fishing/aim.cpp fishing/aim.h
  fishing/fish_on_hook.cpp fishing/fish_on_hook.h
  fishing/cork_bite.cpp fishing/cork_bite.h
  fishing/reel_input.cpp fishing/reel_input.h
  fishing/anim_port.cpp fishing/anim_port.h
  fishing/fight_params.cpp fishing/fight_params.h
  fishing/fishing_core.cpp fishing/fishing_core.h
  fishing/net_adapter.h
  tension/fight_skills.cpp tension/fight_skills.h
  tension/fight_table.h
  tension/tension_arrow.cpp tension/tension_arrow.h
  tension/tension_hud.cpp tension/tension_hud.h
  tension/tension_system.cpp tension/tension_system.h)
target_include_directories(fl_fishing PUBLIC "${PROJECT_SOURCE_DIR}")
target_link_libraries(fl_fishing PUBLIC fc_core fl_data)
fc_target_defaults(fl_fishing)
add_library(fc::fl_fishing ALIAS fl_fishing)
