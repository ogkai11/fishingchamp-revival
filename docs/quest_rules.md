# Quests (phase L2)

Quests are small jobs a quest NPC (`N002_Quest`, an FLM object NPC of kind 1, string)
hands out: "bring me 3 Pale Chubs". The original server is gone, so the world service decides
who may accept which quest, checks the hand-in and pays the reward. The client side (the quest
table, the hand-in selection, the four handlers) is ported from the original client. The
Quest.mpd panel itself (drawing, speech pages, icons) is a UI phase; everything that decides
state or builds a request is ported headless and can be driven from scenarios (`front quest`).

| File | What |
|---|---|
| `world/quests.*` | the server rules: start, finish (hand-in check, rewards), fail, QuestList push, progress |
| `world/quest_log.*` | per-character quest states in `profile.json` ("quests") |
| `world/quest_rules.h` | `QuestRules` from `data/world_rules.json` "quests" (A-L2-xx) |
| `fl_network/handlers/quest_client.h` | FLQuestData + the FLQuestPannel fields: `GameGlobals::quest` |
| `fl_network/handlers/quest_handlers.*` | the 4 handlers, FLQuestData / FLQuestPannel logic, 3 senders |
| `fl_network/handlers/quest_table.h` | fills `GameGlobals::quest` from fl_data's QUESTDATA/REWARDATA/SPEECHDATA |
| `fl_main/client_session.cpp` | registration, table load, `front quest ...`, `/client/quest` probe |
| `tests/world/test_quests*.cpp` | `ctest -L world`: rules, every status, the client handlers, the acceptance playthrough |
| `tests/scenarios/l2_quest.fcs` | the real app: QuestList, accept, progress, refused hand-in, give up |

## 1. The data (QUESTDATA, REWARDATA, SPEECHDATA)

Loaded by A2 (`fl_data/quest_data.*`, loaders, order).
12 quests, 17 rewards. A quest row (0xA8 bytes) carries QuestNumber, QuestName, ReqLevel,
ReqGrade, Map (map index), TimeLimit (seconds), Reward[5] (REWARDATA numbers), RequestFishID[2]
(-1 none, 999 any fish), RequestSize[2] (minimum cm), Quantity[4] (fish 1, fish 2, item 1, item 2),
RequestItem1/2 `{category, key byte 1, number}` (number 0 = any item of that category; no shipped
quest asks for items) and two runtime fields: ** start time, state**.

States: **0 done**, **1 available** (the loader's default), **2 in progress**
(writes it; resets to 1; sets 0).

REWARDATA rows are `{number, image, text}`: "Quest Money.tga" + "10000 Ping", "GradeExp.tga" +
"20 exp", and items ("Bait_029.tga" Platycodon, "Cook_001.tga" "Fish Soup S" ...). SPEECHDATA lines
are `{quest, line, type, text}`, type 1 offer, 2 goal, 3 not done, 4 done (the panel's speech box).

## 2. Messages

| Opcode | Message | Fields | Who | Evidence |
|---|---|---|---|---|
| 0x25C | QuestListNotify | `count, {id, start, state}` | world-entry push | handler (pushes: +4, +8, +0) |
| 0x25D | StartQuestReq | `quest` | client, limiter slot 4 | panel button 0x11 |
| 0x25E | StartQuestReply | `status, start` | world | 0 Fail, 1 ok, 2 INVALID_QUEST, 3 INVALID_ADD |
| 0x25F | FinishQuestReq | `quest, count, {container, slot}` | client, slot 5 | button 0x14; entries interleaved fish1[i], fish2[i], item1[i], item2[i] for i = 0..19 |
| 0x260 | FinishQuestReply | `status, count, {serial, key, count, u32, u16 x4, container, slot}` | world | statuses (below) |
| 0x261 | FailQuestReq | `quest` | client, slot 6 | button 0x13 |
| 0x262 | FailQuestReply | `status` | world | 0 FAILED, 1 ok, 2 INVALID_QUEST, 3 INVALID_DELETE |

FinishQuestReply statuses (log texts): 0 FAILED, 1 ok, 2 QUEST_TIME_OUT,
3 INVALID_QUEST, 4 INVALID_QUEST_ITEM, 5 INVALID_UPDATE, 6 INVALID_INVEN, 7 INVALID_INVEN_SLOT,
8 INVALID_QUEST_ITEM_DELETE, 9 INVALID_FISHID, 10 INVALID_ITEMID, 11 INVALID_FISH_COUNT,
12 INVALID_ITEM_COUNT. The client only logs failures; nothing changes on its side.

## 3. One quest, message by message

Checked by `world.quest_playthrough_real` (real tables, real maps, W4 fishing, restart).

| # | Dir | Message | World rule | Client (port) |
|---:|---|---|---|---|
| 1 | S->C | QuestListNotify, 12 records | every QUESTDATA row with the character's state and start (A-L2-11) | per record, builds the list offered here: Map == channel row map, state 1, ReqLevel <= level, ReqGrade <= grade |
| 2 | | (talk to N002_Quest) | | current quest -> panel; else list (0x2083500) if something is offered; else GAMEIN 0xDA "There are no possible quests" |
| 3 | | (click a list row) | | panel: offer speech, panel mode 1 |
| 4 | C->S | StartQuestReq `{1}` | known quest; none in progress (else 3, A-L2-02); state available; map, level, grade like (else 0, A-L2-03). Start = now (time_t), saved | button 0x11 |
| 5 | S->C | StartQuestReply `{1, start}` | | current quest, time window (FLCQuestTime 0x2082152) for a time limit |
| 6 | | catches (W4) | `FightingFinishReply` puts the fish into the keep-net; the world logs the quest progress | the keep-net entry keeps `caught_time` |
| 7 | | (HUD quest button) | | case 0x18 -> panel; progress: picks keep-net fish (id or 999, length >= RequestSize, caught_time - start >= 0, up to Quantity) into the hand-in selection; text "%s %d/%d"; all met -> mode 3 (Complete enabled) |
| 8 | C->S | FinishQuestReq `{1, [{3, slot} x3]}` | §4 | button 0x14 (time window empty -> GAMEIN 0xDC "Time's up!" instead) |
| 9 | S->C | FinishQuestReply `{1, reward items}` | hand-in removed, quest done, rewards (§5), saved | keep-net / bag slots of the selection cleared, (done), reward records into bags 1/2/4 + "<name> has been acquired." (GAMEIN 0x1A) |
| 10 | S->C | UpdateGoldNotify | ping rewards | |
| 11 | S->C | UpdateExpNotify `{1, 0, grade exp, bar}` | grade exp rewards | kind 1: chat "Rank Exp Pts got N" |
| 12 | S->C | LevelUpNotify `{1, object, grade}` per grade crossed | grade curve (A-L2-04) | kind 1: grade, sound 0xB |

Giving up: FailQuestReq -> FailQuestReply `{1}`; the quest is available again
the world counts it as `abandoned`.

## 4. The hand-in check (world)

`QuestService::on_finish`, in this order (first failure wins, nothing changes on a failure):

1. character and tables, else 0; the quest exists and is in progress, else 3;
2. TimeLimit > 0 and now - start > TimeLimit -> 2 (the quest stays in progress, A-L2-09);
3. every `{container, slot}` once, else 7. Container 3: a fish in that keep-net slot (else 7) that
   fills fish request 1 or 2 by the client's rule (species or 999, length, caught at/after the
   start, not over Quantity), else 9. Containers 1/2/4: an item (else 7) matching RequestItem 1/2
   in the bag names for its category, else 10. Any other container -> 6;
4. counts: fish below Quantity -> 11, item units below Quantity -> 12;
5. the reward items must fit (after the hand-in left the bags), else 5 (A-L2-10).

Then: the hand-in slots are emptied (whole item records, as clears them), the quest is
done (`finished` time, `completions`), gold and grade exp are added, the reward items are placed,
profile.json is written, and the replies go out.

## 5. Rewards (A-L2-01, A-L2-05, A-L2-06)

| REWARDATA | World gives |
|---|---|
| "Quest Money.tga", "N Ping" | N ping (UpdateGoldNotify) |
| "GradeExp.tga", "N exp" | N grade exp (UpdateExpNotify kind 1, LevelUpNotify kind 1 per grade) |
| any other image | the ITEM.FOB item whose name is the text, else whose texture is the image; 20 units for baits (category 10), 1 otherwise |

Shipped: 11..13 Platycodon / Codonopsis / Ginseng (baits 0A001B..0A001D, by name); 14..17 "Fish
Soup S/L/F/R" have no ITEM.FOB name, the texture gives Filet Burger, Fish Taco, Sushi, Fish and
Chips (110001..110004). Reward items go into the bag names (1..7 -> 1, 8..13 -> 2,
17 -> 4), because the reward handler accepts only containers 1, 2 and 4: cooking items
land in bag 4, not W3's container 7 (A-L2-06). A reward record carries the whole stack (count
after stacking) at its slot.

## 6. Progress

There is no progress message: the client counts the keep-net itself when the panel
opens. The world uses the same rule (`quest_progress`) for `/quests/list/N/have|need|complete`
and logs it after every catch (`[world] quest 1 progress: fish 2/3 ...`). Selling or registering a
fish before the hand-in takes it out of the count, as in the original (A-L2-12).

## 7. Client state (`GameGlobals::quest`, FLQuestData)

`quests` (rows with `start`/`state`), `rewards`, `speech`, `current_quest`
`selected_quest`, `available` / `available_count`, `needs_fish` /
`needs_items`, `time_limit`, the four hand-in selections
20 slots each, -1 = none and their item containers, `ui_busy`
plus the panel fields the handlers read: `panel_open` (finds the
panel), `panel_quest`, `panel_index`, `panel_mode` (1 offer, 2 progress,
3 complete, 4 timed out), `pending`, `progress_text`, and the time window `timer_left`
The reply handlers act only while the panel is up, like the original.

Scenario hook (D = 0, needs state 7):
`front quest talk | pick <row> | accept <quest> | open | finish | giveup | close | button <id>`.
Probes: `/client/quest/{loaded,current,available,panel_mode,pending,progress,list_records,
start_status,finish_status,fail_status,rewards,grade,grade_exp,rows}` and
`/quests/{active,list/N/{quest,name,state,start,completions,have,need,complete}}`,
`/char/quests/N/{quest,state,start,finished,completions,abandoned}`.

## 8. What the quest UI phase needs

**Done in LUI (`docs/lui.md`):** the quest NPC pick, FLCQuestList, FLCQuestFrame (all five
buttons, speech box, reward icons, grade emblems), the portrait and the HUD quest button. Open:
the reward tooltip and the time window FLCQuestTime (A-LUI-04). The notes below are the plan.

- **Quest NPC**: clicking `N002_Quest` (FLM object NPC kind 1) calls `quest_talk`
  shows what it returns: 1 the list (class 0x2083500; FLCQuestList / FLCQuestListBox by the
  strings [I]; rows from `available`), 2 the panel on the current quest, 4 the chat line.
- **List row click** -> `quest_pick(row)`.
- **Quest.mpd panel** (FLQuestPannel, class 0x2083501): buttons by ControlID 0x10/0x12 close,
  0x11 Accept, 0x13 Give up, 0x14 Complete -> `quest_panel_button(id)`; the Complete button is
  enabled only in `panel_mode` 3 (control); texts: "LV.%d" (ReqLevel), the quest name,
  `progress_text`, mode 4 STRINGDATA 0x55. Refresh = `quest_refresh_progress`.
- **Speech box** (FLCQuestBox 0x2073501): lines of SPEECHDATA (`speech_quest`, `speech_type`;
  line, count), colour 0xFFFF0055.
- **Reward icons**: REWARDATA image upper-cased ("QUEST MONEY.TGA", "GRADEEXP.TGA", "BAIT_029.TGA",
  "COOK_001.TGA") loaded per reward (released); tooltip 0x2082136 with the
  REWARDATA text at the cursor; grade icons EM_GRADE_001..015.TGA.
- **Portrait** FLCPelikan (0x2013503), **time window** FLCQuestTime (0x2082152, at 811, 41;
  seconds left `timer_left`; the "%02d%s %02d%s" text is probably its format [I]), **special item frame** FLCSpecialItemFrame (0x2082153).
- **HUD quest button** -> `quest_open_current`.
