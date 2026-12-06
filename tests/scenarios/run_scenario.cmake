# Runs one scenario for CTest:
#   cmake -D EXE=... -D SCENARIO=... -D PROFILE=... -D SHOTS=... [-D "EXTRA_ARGS=a|b"] -P run_scenario.cmake
# EXTRA_ARGS: more exe arguments, separated by '|'. EXPECT_EXIT: required exit code (default 0).
# Old outputs are deleted first so a stale screenshot can never pass.
foreach(var EXE SCENARIO PROFILE SHOTS)
  if(NOT DEFINED ${var})
    message(FATAL_ERROR "run_scenario.cmake: ${var} is required")
  endif()
endforeach()

if(NOT DEFINED RUN_TIMEOUT OR RUN_TIMEOUT STREQUAL "")
  set(RUN_TIMEOUT 120)  # seconds; long fights (G4b) pass RUN_TIMEOUT
endif()
string(REPLACE "|" ";" EXTRA_ARGS "${EXTRA_ARGS}")
# S1: test runs are silent (--no-audio: the null device still logs every play) unless the
# scenario asks for the real device with the pseudo-argument --audio.
list(FIND EXTRA_ARGS "--audio" _audio_at)
if(_audio_at GREATER -1)
  list(REMOVE_ITEM EXTRA_ARGS "--audio")
else()
  list(APPEND EXTRA_ARGS "--no-audio")
endif()
file(REMOVE_RECURSE "${PROFILE}" "${SHOTS}")
# SEED_PROFILE (optional): a profile.json to start from (W2 persistence scenarios).
if(DEFINED SEED_PROFILE AND NOT SEED_PROFILE STREQUAL "")
  if(NOT EXISTS "${SEED_PROFILE}")
    message(FATAL_ERROR "run_scenario.cmake: SEED_PROFILE ${SEED_PROFILE} does not exist")
  endif()
  file(MAKE_DIRECTORY "${PROFILE}")
  file(COPY_FILE "${SEED_PROFILE}" "${PROFILE}/profile.json")
  # L9: the options.json next to a seeding profile.json comes along (persistence runs).
  get_filename_component(_seed_dir "${SEED_PROFILE}" DIRECTORY)
  get_filename_component(_seed_name "${SEED_PROFILE}" NAME)
  if(_seed_name STREQUAL "profile.json" AND EXISTS "${_seed_dir}/options.json")
    file(COPY_FILE "${_seed_dir}/options.json" "${PROFILE}/options.json")
  endif()
endif()
# SEED_OPTIONS (optional, L9): an options.json to start from.
if(DEFINED SEED_OPTIONS AND NOT SEED_OPTIONS STREQUAL "")
  if(NOT EXISTS "${SEED_OPTIONS}")
    message(FATAL_ERROR "run_scenario.cmake: SEED_OPTIONS ${SEED_OPTIONS} does not exist")
  endif()
  file(MAKE_DIRECTORY "${PROFILE}")
  file(COPY_FILE "${SEED_OPTIONS}" "${PROFILE}/options.json")
endif()

# RUN_TIMEOUT (optional, seconds): long scenarios (G4a's casts) raise it; default 120.
if(NOT DEFINED RUN_TIMEOUT OR RUN_TIMEOUT STREQUAL "")
  set(RUN_TIMEOUT 120)
endif()
execute_process(
  COMMAND "${EXE}" --warp --hidden --fixed-dt 0.0166667 --seed 1
          --profile-dir "${PROFILE}" --scenario "${SCENARIO}" --shot-dir "${SHOTS}" ${EXTRA_ARGS}
  RESULT_VARIABLE rc
  TIMEOUT ${RUN_TIMEOUT})

if(NOT DEFINED EXPECT_EXIT OR EXPECT_EXIT STREQUAL "")
  set(EXPECT_EXIT 0)
endif()
if(NOT rc STREQUAL "${EXPECT_EXIT}")
  message(FATAL_ERROR "FishingChamp.exe exited with '${rc}' (expected ${EXPECT_EXIT}) for ${SCENARIO}")
endif()
message(STATUS "scenario OK: ${SCENARIO}")
