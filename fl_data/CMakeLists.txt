# fl_data (phase A2): FOB/TXT tables (FL_DATA), ported from the original loaders.
#   item_manager   CHARACTER / ITEM / FISH / EFFECT / CORK .FOB (FLItemManager.cpp)
#   shop           <ZONE>SHOP.FOB (FLShop.cpp)        cash_shop  <ZONE>CASHSHOP.FOB (FLCashShop.cpp)
#   str_data       GAMEINMESSAGE, GUIDEMESSAGE, FISHMENU (FLStrData.cpp)
#   txt_data       TXTDATA, STRINGDATA, FILTERINGMESSAGE (LETxtData.cpp)
#   quest_data     QUESTDATA, REWARDATA, SPEECHDATA (FLQuestData.cpp)
#   fighting_data  FIGHTINGDATA.TXT (FLTensionArrow.cpp)   sound_log  SOUNDLOG + map sound lists
#   game_data      everything at once
#   crt, bytes, fob_chunks, text_file, load_log: shared helpers
fc_add_module(fl_data
  SOURCES
    crt.h bytes.h fob_chunks.h text_file.h load_log.h
    item_manager.cpp item_manager.h
    shop.cpp shop.h
    cash_shop.cpp cash_shop.h
    str_data.cpp str_data.h
    txt_data.cpp txt_data.h
    quest_data.cpp quest_data.h
    fighting_data.cpp fighting_data.h
    sound_log.cpp sound_log.h
    game_data.cpp game_data.h
  DEPS
    fc_core fc_assets)
