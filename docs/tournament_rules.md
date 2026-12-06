# Tournaments against bots (phase L4)

A tournament is a timed fishing contest in a **room** on the Tournament map (map index 10,
`Tournament.flm`, TXTDATA ;MapName 10 "TournamentMap", 160 chairs). The original server is gone.
This document says what the client code proves, what the offline world decides, and what the
tournament UI (lane LUI / L4c) still has to draw.

Code:
- World: `world/tournament.*` (rooms, requests, scoring, prizes), `world/tournament_rules.h`
  (numbers), `world/tournament_log.h` (what a character keeps), hooks in `world/bots.*`
  (`enlist`, `dismiss`, catch listener) and `world/world_service.cpp`.
- Client: `fl_network/handlers/tmt_state.h` (the FLTournament data object as `GameGlobals::tmt`),
  `fl_network/handlers/tmt_handlers.*` (the 19 handlers, the data methods
  the senders and the create panel's checks).
- App: `fl_main/client_session_tmt.cpp` (`front tmt ...` in scenarios, `/client/tmt` probes).
- UI (L4c): `fl_2dui/panels/tmt_panels.*`, `fl_main/tmt_glue.*` (§7).
- Rules: `data/world_rules.json` "tournament". Assumptions: A-L4-01..10, A-L4C-01..10 (`docs/assumptions.md`).
- Tests (`ctest -L world`): `world.tournament_logic`, `world.tournament_real`,
  `world.tournament_player_room`; scenario `l4_tournament`. Oracle: `docs/oracle.md` §8.

## 1. What a tournament is (from the client)

| Fact | Evidence |
|---|---|
| Three rules: 1 "Biggest fish caught", 2 "Most fish caught", 3 "Total length of all fish" | TXTDATA ;TournamentRule; the ranking sort uses (the f32, modes 1 and 3) or (the count, mode 2); the panels print "%.2fCm" for 1/3 and "%d" + STRINGDATA 0x1B for 2 |
| Length 5/10/15/20/30 minutes | create panel; TXTDATA ;TournamentTime; the clock x 60 s |
| Room size 2/3/4/5/10/20 | TournamentPerson; shown as two digits |
| Entry fee 10/100/1000/5000/10000/50000/100000 ping | TournametMoneyRule; the panel refuses a fee above the gold (GAMEIN 0x30) |
| Level limit 10..90 or none | maps the panel index 0..8 to 10..90 and 9 to 255; the panel refuses a limit below the creator's level (GAMEIN 0x3C) |
| Optional password; a room name | (GAMEIN 0x2E without a name) |
| Prize in ping | the result panel prints the TMTFinishNotify i32 as "%d" + STRINGDATA 0x17 " Ping" |
| Users carry their grade | TMTJoinNotify/UsersNotify i16 -> user, rank - 1 -> TXTDATA ;PlayClass name; the original client shows "Pupae Marlin" |
| At least 2 users to start; only the room master starts | (GAMEIN 0x2D) |
| The room list opens with the T key (DIK 0x14) | UI 0x2082401 -> TMTListReq |
| The client's clock is display only | counts down and sends nothing; the end comes from TMTFinishNotify |

## 2. Message flow

All TMT messages travel on the game connection of the Tournament map server.

| The player does | Client sends | World answers | Client handler does |
|---|---|---|---|
| enters map 10 | ZoneJoinReq | (world-entry pushes, AddPC of the bots) + **TMTCreateNotify** of the hosted room | room list row + "Marlin created a new tournament room right now." |
| T key (room list) | TMTListReq | TMTListNotify {id, name, 0 public / 1 private / 2 playing} | list rebuilt |
| clicks a row | TMTReviewReq {id} | TMTReviewReply {owner, 1, max, minutes, fee, level index, mode} | review block |
| Participate | TMTJoinReq {id, password} | TMTJoinReply {1, id, owner, 1, max, minutes, fee, level index, mode} + TMTUsersNotify | my room, UI, mode 1; users |
| | | refusals: 3 password (box 0x2082411), 4 full (0x29), 5 ping (0x22), 6 playing (0x2A + row state 2), 7 refused (0x2A), 8 level (0x45) | |
| Create a room | TMTCreateReq {name, pw, fee, level, minutes, mode, max} | TMTCreateReply {1, id} + TMTCreateNotify; refusals 0, 2 (in a room: 0x2A), 3 (ping: 0x22) | room id, mode 1 |
| Ready | TMTReadyReq {1} | TMTReadyNotify {name, 1} | user ready byte |
| (bots join my room) | | TMTJoinNotify {name, grade, 0}, later TMTReadyNotify {name, 1} | " is participating in the tournament." |
| Start (room master) | TMTStartReq (limiter slot 11) | TMTStartReply {1} + UpdateGoldNotify (fee) + TMTStartNotify; refusals 0 (0x36), 2 (0x2A), 3 (0x2D), 5 (0x35) | frees slot 11; ranks from the users, "The tournament has started.", ranking UI, clock |
| (hosted room: everybody ready) | | after 5 s: UpdateGoldNotify (fee) + TMTStartNotify | the same |
| catches a fish | FightingFinishReq 1 | FightingFinishReply, UpdateGold/Exp/LevelUp ..., **then TMTRankNotify {name, f32, count}** | row update, sort, effects |
| (a bot catches) | | TMTRankNotify {bot, f32, count} | the same |
| (time is up) | | **TMTFinishNotify {(rank, name, prize)...}** + UpdateGoldNotify (prize) | final rows (scores taken by POSITION from the previous rows), "The tournament has ended.", result panel |
| Kick (room master) | TMTPurgeReq {name} | TMTPurgeReply {1} + TMTExitNotify {name, 1}; {4} for the master (box 0x31) | "... was kicked ..." |
| Exit / close the room frame | TMTExitReq (+ TMTListReq: the list shows again) | nothing to the leaver; a player-made room with no human left: TMTDeleteNotify | resets locally, mode 0 |

TMTRankNotify follows the catch: the world queues it while it answers the request and sends it at
the end of the world frame, after FightingFinishReply and the gold/exp/level messages
(`world.tournament_real` checks the order for every catch).

The f32 of TMTRankNotify is the mode's length (best fish for mode 1 and 2, total length for 3);
the i16 is the fish count. The client sorts by the f32 for modes 1/3 and by the count for mode 2.

## 3. Rooms and bots

- **The hosted room** (A-L4-02): when the player first enters a tournament map, the world creates
  one room owned by a bot ("Let's get fishin'!" = TXTDATA ;TournamentName 0, mode 1, 5 minutes,
  5 users, 100 ping, no level limit) with three bot members (ready), and announces it. It starts by
  itself 5 s after everybody (the player included) is ready, and again after each round when the
  player gets ready again.
- **A room the player creates** (A-L4-03): two bots join, one every 3..8 s, each ready 2..5 s later;
  the player starts it.
- **Bots** are L6 NPC fishers enlisted on the map (`BotDirector::enlist`): AddPCNotify, walk to a
  chair, cast, bites by the W4 rules (`roll_bite` on map 10's pool), strikes and fights with the L6
  skill numbers. Their landed fish (FightingFinishNotify caught) count while the room plays. They
  never leave on their own; a kicked bot, or a closed room's bots, walk out (`dismiss`).
  Names, levels and grades: "tournament" rules (A-L4-04). Bots pay a virtual fee into the pot.

## 4. Scoring

While a room plays, every landed fish of a member adds: count + 1, total + length, best = max.
Mode 1 ranks by best, mode 2 by count, mode 3 by total; equal scores keep the join order (A-L4-08).
Only fish landed between TMTStartNotify and the end count. Lost fights count nothing.

## 5. Prizes (A-L4-06)

- The fee is taken from the player at the start (UpdateGoldNotify before TMTStartNotify; GAMEIN 0x2C
  warns that quitting loses it). Pot = fee x participants.
- Place k gets `prize_shares[k]` of the pot (0.5 / 0.3 / 0.2). Paid places = min(participants,
  number of shares, members with at least one fish); the shares of the paid places are normalised
  to 1; the rounding rest goes to the winner. Nobody caught anything: every fee is paid back.
- The player's prize is added to the gold with UpdateGoldNotify right after TMTFinishNotify and
  saved; `char.tournaments` keeps played / wins / prize_total / fees_paid / best_rank / last result.

Example (`world.tournament_real`, seed 7): pot 400; Gudgeon 87.43 cm 200, Champ (player) 81.02 cm
120, Sculpin 48.15 cm 80, Marlin 0; gold 1000 -> 900 -> 1020.

## 6. Client state (GameGlobals::tmt, FLTournament)

`TmtClient` mirrors the data object: the room list, my room, users
review, started, ranks, selected row, reviewed id
the globals the handlers touch (results pending, clock started,
MainGame game mode, password, MainGame invite). Faithful quirks kept:

divides rank / count as integers before the float, so every middle rank is quarter 1.
- TMTFinishNotify takes the score, count and grade of row `rank - 1` of the previous ranking
  (position, not name).
only replaces rows that exist; a TMTRankNotify for an unknown name changes nothing.
(user remove) skips the row after a removed one; removes a room id before
  adding it again.
- TMTModifyRelay stores the room size as an INDEX (2..20 -> 0..5) where the other paths store the
  count. No client code sends TMTModifyRelay; the world ignores one (A-L4-09).

Not kept (A-L4-10): the "an avatar is still playing a rank effect" check (needs the
effect list), the MainGame shop flags (a `shop_open` field stands for them),
chat-tab text pointers (the broadcasts carry the mode instead).

## 7. The tournament windows (lane L4c)

Code: `fl_2dui/panels/tmt_panels.*` the frames, their list boxes, the FLGameInControl parts
`fl_main/tmt_glue.*` (the `ui::tmt::Bridge` over
`GameGlobals::tmt` and the TMT senders). Hooks in `fl_2dui/managers/game_in_control.cpp`: the
frame messages, T / MENU 7 (`HudAction::kTournament`), the shop return, the box-OK of text 0x7A,
the modal password box, the hotkeys while a create-panel box is typed.

Tags (GameInUI.mpd, SH/a5/classes_exe.json; the L4 handler constants carry these values, some of
their old labels were wrong, A-L4C-01):

| Tag | Class | Shown | Ported functions | What it does |
|---|---|---|---|---|
| 0x2082401 | FlCTournamentFrame (room list) | (0, 240) | init, show, draw, buttons | show = TMTListReq + review cleared +; rows 4 of 7 (Previous/Next by 4); Participate by the row state: 0 join, 1 password box, 2 GAMEIN 0x2A; also 0x2A while a room or the ranking is up; Create a room; Termination / x hide |
| 0x2072400 | FlCTournamentFrameList | | cells, press, double click | No. = the room id, the "toner ready or ing" frame by state, the name, Rank = PlayClass[row byte] (never written: "Larvae"); a press on a new row clears review + users and sends TMTReviewReq (review frame) |
| 0x2082402 | FlCTournamentRoomInfoFrame (review) | (320, 240) | draw | the review block: "lv%d %s" of the level INDEX or "All", " %d%s / %d%s" persons, " %d%s" minutes, the rule, " %d%s" fee; its list shows MY room's users |
| 0x2082403 | FlCTournamentMakeFrame (create) | (351, 240) | show, draw, tick | the choices (level 9 / persons 3 / rule 1) and (name / time / fee 0); a click on the read-only name or password box empties it and takes the keyboard; OK = the checks (box 0x2E no name, box 0x30 fee above the gold, chat 0x3C level) + TMTCreateReq + my room locally |
| 0x2082404 | FlCTournamentJoinUserFrame | (195, 240) | draw | the "04/05" digits; x leaves and shows the list |
| 0x2072402 | FlCTournamentJoinUserList | | press | PlayClass name, name, the ready icon; a press picks the kick target |
| 0x2082405 | FlCTournamentRoomFrame (master) | (0, 240) | show, draw | the room name from its copy, the rest from the create panel's choices; Expel (TMTPurgeReq of the picked user), START, Exit / x (leave + list), Terminate (leave); "Modify room" has no case; the setting arrows are disabled |
| 0x2082412 | FlCTournamentUserFrame (member) | (0, 240) | show, draw | the copy of my room ("%d%s" persons / minutes with STRINGDATA 0x2E / 0x2F); Ready toggles TMTReadyReq after a fee check against the CREATE panel's fee choice (gold short: leave + 0x22) |
| 0x2082407 | FlCTournament_Ranking_Frame | (0, 240) | show (+ the clock once), draw | TIME mm:ss, top 3 (grade, name, "%.2fCm" or "%d%s" count + STRINGDATA 0x1B), MY INFORMATION; Exit asks (box 0x2089100 text 0x7A, leave, the list); the small frame |
| 0x2082408 | FlCTournament_MyRanking_Frame | (0, 240) | draw | the clock and MY INFORMATION only; the big frame |
| 0x2082409 | FlCTournament_Final_Frame (result) | (314, 240) | show, tick | written once on show: 1st..3rd name, score, "%d%s" prize + " Ping", mine; closes itself after 10 s (or x) and shows the room frames again |
| 0x2082413 | FlCTournament_Total_Rank_Frame (+ list 0x2072403) | (720, 240) | show (copy of 20 rows), cells | the full ranking |
| 0x2082410 | FLCTMT_Password_Frame | (85, 240), modal | | OK: box, TMTJoinReq for the row (mode 0) |
| 0x2082411 | FLCTMT_Password_Bad_Message | (85, 240), modal | show, tick | TMTJoinReply 3; hides itself after 1 s |

T / MENU 7 (through): nothing while a shop tab is open, my room's frame is up
the ranking is up; else the list is shown, or hidden with the review and the
create panel. After the shop page the frames that were up come back, and a result that
came during the shop is replaced by "The tournament has ended." and the room frames.

Faithful quirks kept: the review prints the level INDEX ("lv3 Below"); the master frame shows the
create panel's choices, not the room's; Ready checks the create panel's fee; the password box joins
the row (which a click on a private row does not set); the master frame's rule arrow wraps to
0 and its level arrow to 11; the room list's No. column is the room id.

Acceptance (real inputs): `scenario.l4c_tournament_ui` (hosted room with a catch, then our own room
through the create panel and its refusals, kick, start, big/small ranking, result; 18 shots),
`scenario.l4c_tournament_password` (MENU 7, the password box and its wrong-password message, the
leave confirmation 0x7A, "in progress"), `scenario.l4c_tournament_ui.oracle` (every window against
the original client, `tests/scenarios/l4c_oracle_check.py`: RMSE <= 0.06, max 1),
`assets.l4c_tournament_panels` (the frames on the real GameInUI.mpd with a recording bridge),
`world.l4c_refusal_texts` (every refusal code of the TMT replies and the create panel's checks).
Hardware run: `tests/scenarios/l4c_hw_tournament.py`.

Rank effects for avatars (`tmt.effects`: kind 0 first, 1..5 by quarter, 6/7 last = EFFECT.FOB rows
B0001..B0006_01) are drawn by X1 over the ranked avatars (A-X1-08; `docs/effects.md`).
