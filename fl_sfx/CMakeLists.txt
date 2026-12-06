# fl_sfx (phase X1): the effects of the zone on top of A6's headless particle core (core/):
# point-sprite particles (fight sparks, cooker smoke, snow), FGTWAVE rings, the world EFFECT.FOB
# sprites (level up, tournament ranks, buffs), the avatar shadow texture, the street-lamp moths and
# avatar lamp light, the rod trail. docs/effects.md.
add_subdirectory(core)
fc_add_module(fl_sfx
  SOURCES
    particle_draw.cpp particle_draw.h
    particle_data.cpp particle_data.h
    fish_fight_fx.cpp fish_fight_fx.h
    cooker_fx.cpp cooker_fx.h
    snow.cpp snow.h
    street_lamp_fx.cpp street_lamp_fx.h
    shadow_texture.cpp shadow_texture.h
    rod_trace.cpp rod_trace.h
    sprite_effect.cpp sprite_effect.h
    world_effects.cpp world_effects.h
  DEPS fc_core fc_render fc_assets fl_sfx_core fl_data fl_objects)
