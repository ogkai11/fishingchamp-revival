# Audio (S1): engine/audio and FLSoundMgr

The original plays sound through LeSound.dll (`LeCSoundMgrDS9`, DirectSound) driven by
`FL_MAIN\FLSoundMgr.cpp` (object, code). The rewrite keeps the
manager's logic and tables (`fl_main/sound_mgr.*`) and replaces LeSound with `engine/audio`.
Assumptions: `docs/assumptions.md` A-S1-01..08.

## 1. engine/audio

| File | What |
|---|---|
| `wav.*` | RIFF/WAVE PCM reader (8/16-bit, mono/stereo, any chunk order, odd chunks padded) |
| `mixer.*` | voices -> interleaved s16 at 22050 Hz stereo by default; linear resampling with a 32.32 position; gain from centibels |
| `device.*` | `Device` = SDL3 audio stream (push model, ~100 ms queued, topped up once per frame) or the null device (`--no-audio`: advances voices by game time); `Sound` = one LeISound buffer |

The 92 shipped files (checked by `assets` test `S1: all 92 WAV files ...`): all PCM 16-bit;
22050 Hz stereo 39, 44100 Hz mono 34, 22050 Hz mono 18, 16000 Hz mono 1. Chunks seen besides
fmt/data: `cue `, `LIST`, `scot`; 4 files have a 40-byte fmt chunk.

LeISound as FLSoundMgr calls it: +4 Release, +8 Play(0, loop), Stop, rewind [I],
IsPlaying, SetVolume(cB), GetVolume. Manager +4 = Create(path, 0xC0,
guid, 1) (same call for BGM and effects; passes the GUID).

## 2. Tables (paths `Models\Sounds\` + `%s%s\%s`)

| Table | Slots | Files | Loaded / released | Played by |
|---|---|---|---|---|
| effects | 0..4 | `FishingEffect\GameEffect01-05.wav` | at startup | |
| | 5..0x22 | `FishingEffect\FishingEffect01-30.wav` | in sound states 2, 0x11 | |
| | 0x23, 0x24 | `Stream\FLBG%02d.wav` | | (stream volume) |
| SFX | 0..13 | `SFXE\SFX01-14.wav` | in state 2 | |
| fighting | 0..14 | `Fighting\FightingEffect01-15.wav` | | stop |
| NPC | list | `NPCEffect\NPCE%02d.wav` | in state 2 | |

Callers worth knowing (from the corpus): slot 1 (GameEffect02) on UI event 0x10000 in many pages
click sound; slot 0x11 (FishingEffect13) 28 times in the fishing FSM;
SFX 6 / 0xB in the LevelUp handler (level / grade); SFX 7..10 (item effects).

## 3. Sound states

| State | Set by (proc Init) | Loads | BGM |
|---|---|---|---|
| 1 | ServerChoice, MapChoice, CharChoice | FLBG01 -> 0x24 | at once, looped |
| 2 | MainGame | SFX, NPC list, fishing effects, ambient list, streams by map | on the first |
| 0xE | Aquarium | FLBG14 -> 0x24 | at once |
| 0xF | | FLBG15 -> 0x24 | at once |
| 0x11 | Tutorial | FLBG12 -> 0x23, fishing effects | none |

Every change first stops slot 0x24; leaving state 2 releases NPC, fishing effects and SFX. Map
-> streams (0x23 / 0x24): maps 1,7 FLBG12/11; 2 FLBG13/10; 4,9 FLBG12/08; others FLBG13/09.

(procs' Update; not GameStart, not Tutorial): outside state 2 it re-applies the stream
volume. In state 2: a pending BGM starts when its timer expires (0 s after the state change, 6 s
after a fade when avatar is clear); (cast start) fades the BGM by 500 cB per
second to -5000, then stops it.

## 4. NPC ambient

SOUNDLOG.TXT entries (A2, `docs/formats/fob.md`) whose id matches one of the first 10 ids of the
map list are copied into the active list. Per entry: hours [start, end), a mode at +8 (100 =
repeat while in the window until `threshold` counted hours, 0 = wait `rand() % (threshold*75)`
seconds after `threshold` hours then reload the mode, n = play n times), a day/night
flag pair (used when avatar is 0, otherwise). Forest: 10 NPC sounds, 6 entries.

## 5. API for other phases

`FLApp::sound()` returns the `SoundHook` (`fl_main/app_hooks.h`; a do-nothing object without
audio). Constants in `fl_main/sound_mgr.h` namespace `fc::sound`.

```cpp
app.sound().play_effect(fc::sound::kEffectUiClick, false); // UI click
app.sound().play_sfx(fc::sound::kSfxLevelUp); // LevelUp kind 0
app.sound().play_sfx(fc::sound::kSfxGradeUp); // LevelUp kind 1
app.sound().play_effect(0x11, false);                        // FishingEffect13 (fishing FSM)
app.sound().load_fighting(); app.sound().play_fighting(i, loop); // fight start
app.sound().bgm_fade_out(); // cast start
app.sound().on_game_hour(h); app.sound().update_ambient(hour_float); // G3
```

Scenario command (debug): `sound sfx <i> | effect <slot> [loop] | stop <slot> | state <n> | fade |
hour <h> | fighting <i>`. Every play is logged: `PLAY BGM FLBG09.WAV (loop)`,
`PLAY SFX SFX07.WAV (sfx 6)`, `PLAY SFX GAMEEFFECT02.WAV (effect 1)`, `PLAY NPC NPCE25.WAV`,
`MUTE ...`, `STOP ...`, plus `Sound state a -> b` and `Sound zone: map ...`.

## 6. Running

`--no-audio` = null device (CTest scenarios and `scripts/verify.sh` pass it to every run; a
scenario opts back into the device with the pseudo-argument `--audio` in `EXE_ARGS`). Without
it the default playback device opens (`Sound device: wasapi: ...` in Log.txt); if that fails the
null device is used. At exit: `Sound: N frames mixed, M voices playing at exit`.
