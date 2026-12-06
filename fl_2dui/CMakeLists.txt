# fl_2dui (phase U1): the M UI library rebuilt on the MPD screens (engine/assets/mpd), text,
# the FL2DUI message bus with its managers and the panels U1 ports. See docs/ui.md.
fc_add_module(fl_2dui
  SOURCES
    ui_renderer.cpp ui_renderer.h
    text_renderer.cpp text_renderer.h
    widgets/control.cpp widgets/control.h
    widgets/button.cpp
    widgets/edit_box.cpp
    mpd_binder.cpp mpd_binder.h
    panels/panel.h
    panels/common_panels.cpp panels/common_panels.h
    panels/options_panel.cpp panels/options_panel.h  # L9: the options page + the Map Select menu
    panels/front_panels.cpp panels/front_panels.h   # G2: Map Select + character select
    panels/system_menu.cpp panels/system_menu.h     # FIX2: FlCMapSystemMenu + the shared menu actions
    panels/popup_panels.cpp panels/popup_panels.h   # FIX2: guide / help popups, FlCDurability
    panels/album_panels.cpp panels/album_panels.h   # L11: character info window, fish album
    panels/fish_viewer_panels.cpp panels/fish_viewer_panels.h  # FIX3: Fish viewer, fish card, fish manual
    front_game.h
    panels/item_ui.cpp panels/item_ui.h              # G5UI
    panels/inventory_panels.cpp panels/inventory_panels.h
    panels/shop_panels.cpp panels/shop_panels.h
    panels/game_in_items.cpp panels/game_in_items.h
    managers/managers.cpp managers/managers.h
    managers/common_popups.cpp managers/common_popups.h
    managers/game_in_context.h
    managers/chat_log.cpp managers/chat_log.h
    managers/game_in_control.cpp managers/game_in_control.h
    panels/word_filter.cpp panels/word_filter.h
    panels/game_in_panels.cpp panels/game_in_panels.h
    panels/lui_bridge.h panels/lui_common.cpp panels/lui_common.h       # LUI
    panels/lui_panels.cpp panels/lui_panels.h
    panels/quest_panels.cpp panels/quest_panels.h
    panels/cook_panels.cpp panels/cook_panels.h
    panels/cash_panels.cpp panels/cash_panels.h
    panels/tmt_panels.cpp panels/tmt_panels.h        # L4c: the tournament windows
    aqua_game.h managers/aqua_control.cpp managers/aqua_control.h   # L1c: the aquarium screens
    panels/aqua_panels.h panels/aqua_select_panels.cpp panels/aqua_main_panels.cpp panels/aqua_shop_panels.cpp
    ui_root.cpp ui_root.h
    fight/tension_view.cpp fight/tension_view.h fight/sprite_effects.cpp fight/sprite_effects.h  # G4b
    fight/fight_panels.cpp fight/fight_panels.h
  DEPS
    fc_core fc_render fc_assets fl_data gdi32)
