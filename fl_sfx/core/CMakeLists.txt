# fl_sfx_core (phase A6): the rendering-free particle math of LeParticleSys / LeParticle and the
# FL_SFX subclasses (fight, cooker, monster fish, aquarium, snow). X1 draws what it produces.
fc_add_module(fl_sfx_core
  SOURCES
    particle_system.cpp particle_system.h
  DEPS
    fc_core fc_assets)
