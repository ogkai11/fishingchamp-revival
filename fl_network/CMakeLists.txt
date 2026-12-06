# fl_network (phase W1): message codec and in-process links (client side of FL_NETWORK).
#
# The 225 message structs and the Send* functions are generated at build time by
# tools/gen_messages.py from data/protocol/{messages,layout_overrides,senders}.json into
# build/win64/generated/fl_network/generated/ (included as "fl_network/generated/...").
set(FC_GEN_ROOT "${CMAKE_BINARY_DIR}/generated")
set(FC_GEN_DIR "${FC_GEN_ROOT}/fl_network/generated")
set(FC_GEN_OUTPUTS
  "${FC_GEN_DIR}/messages.h" "${FC_GEN_DIR}/messages.cpp"
  "${FC_GEN_DIR}/senders.h" "${FC_GEN_DIR}/senders.cpp")
set(FC_GEN_INPUTS
  "${PROJECT_SOURCE_DIR}/tools/gen_messages.py"
  "${PROJECT_SOURCE_DIR}/data/protocol/messages.json"
  "${PROJECT_SOURCE_DIR}/data/protocol/layout_overrides.json"
  "${PROJECT_SOURCE_DIR}/data/protocol/senders.json")
add_custom_command(
  OUTPUT ${FC_GEN_OUTPUTS}
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tools/gen_messages.py" --out "${FC_GEN_ROOT}"
  # The generator keeps unchanged files untouched; touch them so the rule is not re-run forever.
  COMMAND "${CMAKE_COMMAND}" -E touch_nocreate ${FC_GEN_OUTPUTS}
  DEPENDS ${FC_GEN_INPUTS}
  COMMENT "Generating message codec (tools/gen_messages.py)"
  VERBATIM)

fc_add_module(fl_network
  SOURCES
    stream.cpp stream.h
    message.cpp message.h
    net_log.cpp net_log.h
    net_clock.cpp net_clock.h
    link.cpp link.h
    packet_manager.cpp packet_manager.h
    connection.cpp connection.h
    send_message.cpp send_message.h
    handlers/register.cpp handlers/register.h
    handlers/game_globals.h handlers/client_app.h handlers/catch_list.h  # FIX3: catch list
    handlers/session_handlers.cpp handlers/session_handlers.h
    handlers/aqua_handlers.cpp handlers/aqua_handlers.h handlers/aqua_state.h  # L1a
    handlers/front_handlers.cpp handlers/front_handlers.h   # G2
    handlers/player_items.cpp handlers/player_items.h
    handlers/item_handlers.cpp handlers/item_handlers.h
    handlers/fishing_handlers.cpp handlers/fishing_handlers.h
    handlers/cash_handlers.cpp handlers/cash_handlers.h
    handlers/presence_handlers.cpp handlers/presence_handlers.h
    handlers/quest_client.h handlers/quest_handlers.cpp handlers/quest_handlers.h handlers/quest_table.h
    handlers/cook_handlers.cpp handlers/cook_handlers.h
    handlers/tmt_state.h handlers/tmt_handlers.cpp handlers/tmt_handlers.h  # L4
    ${FC_GEN_OUTPUTS}
  DEPS fc_core)
target_include_directories(fl_network PUBLIC "${FC_GEN_ROOT}")
# Generated sources: one big translation unit with 225 structs.
set_source_files_properties("${FC_GEN_DIR}/messages.cpp" PROPERTIES COMPILE_OPTIONS "/bigobj")
