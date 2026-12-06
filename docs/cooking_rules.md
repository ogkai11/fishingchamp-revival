# Bait collection and cooking (phase L3)

Two small activities next to fishing. A player standing on a map's **bait spot** can dig for
bait. A player standing in a **cooking area** next to a hot pot can turn a keep-net fish into a
dish. Both run on a timer, and both pay out through the client's **temporary inventory**: a
pop-up the player empties with "take".

| Part | File |
|---|---|
| server rules: bait | `world/bait_collection.*` |
| server rules: cooking | `world/cooking.*` |
| map data: bait spot box, cooking-area tiles | `world/cooking_map.*` (from the real `.flm` and `Bait_collection_01.i3d`) |
| numbers | `world/cook_rules.*`, `data/world_rules.json` → `"cooking"` |
| host interface + reward message | `world/cook_host.h` |
| glue in the world service (handlers, re-offer) | `world/world_cooking.cpp` |
| temporary inventory (container 8) | `world/inventory.*` (`Inventory::temp`, `temp_take_container`), `world/shop.cpp` (moves out of it) |
| client handlers, senders, gates, cooking gauge | `fl_network/handlers/cook_handlers.*`, state in `GameGlobals::cook` |
| tests | `tests/world/test_cooking.cpp` (no install), `tests/world/test_cooking_real.cpp` (real maps/tables) |

Assumptions: A-L3-01..11 in `docs/assumptions.md`.

## 1. Where it can happen (map data)

**Bait spot.** The map loader keeps the last object whose model name starts with
`Bait`. That object is `Bait_collection_01.i3d` (flag 0x400), and it exists on 7
maps. Each frame, the idle state checks the avatar's (x, z) against a quad built from
that model's world box. The test is
point-in-polygon. The world builds the same box from the model's vertices times the
object matrix (`CookMap::in_bait_spot`).

| Map | Bait spot box x | z | Cookers = cooking areas |
|---|---|---|---:|
| 0 The Sanctuary | 34.05..39.06 | 13.05..18.11 | 6 |
| 1 Paradise Island | 25.00..30.02 | 100.99..106.05 | 6 |
| 2 Piscis | 21.95..26.96 | 62.03..67.08 | 5 |
| 3 Blue Dragon | - | - | 6 |
| 4 Pangaea | 55.00..60.01 | 48.75..53.81 | 2 |
| 5 Aquafarm | - | - | 4 |
| 6 Bamboo Forest | - | - | 0 |
| 7 The Whirling | 70.20..74.71 | 61.35..65.91 | 0 |
| 8 Dragon Island | 76.05..81.06 | 60.05..65.11 | 1 |
| 9 The Zuma Isles | 69.01..73.07 | 64.93..69.02 | 2 |
| 10 Tournament | - | - | 0 |

**Cooking area.** Each terrain tile has a walk attribute. The move step
`fl_main::walk_sample` sets the avatar's cooking flag when `attribute / 100 == 4`. The
value 400 marks the blocked middle of a cooker. The values 401..406 are the walkable ring of
tiles around each `am_cook_01.i3d` cooker (flag 0x10000) and its `cook_tile_01.i3d` (flag 0x1000).
The keep-net panel offers "Start cooking?" only while that flag is set (@).
`CookMap::in_cooking_area` applies the same tile rule (attribute 401..499). Maps 0, 1, 2, 3, 4,
5, 8 and 9 have cookers.

The server's position of the player is the ZoneJoin spawn point, then the arrival of each
**MoveCompleteReq** (recorded by O1's walking handlers, A-O1-05, A-L3-01).

## 2. Bait collection

| # | Dir | Message | Rule / client effect |
|---:|---|---|---|
| 1 | C->S | 0x227 CollectBaitStartReq `{timeGetTime()}` | Sent from the idle state after a click on the spot (sets), when inside the box and no reward is pending (else chat GAMEIN 0x1C). The time is stored at avatar. |
| | | | The world refuses silently when: not in a zone, seated, already collecting or cooking, a reward is pending, the map has no spot, or the position is outside the box + 0.5 (A-L3-02). |
| 2 | S->C | 0x228 CollectBaitStartNotify `{object id, key}` | avatar, bait state: BC001, then BC002 four times (counter). |
| 3 | C->S | 0x229 CollectBaitFinishReq `{time ^ key}` | Sent case 0x2A after 380 frames = **12.67 s**. The world requires the right value and at least 12.0 s (A-L3-03). An unfinished collection is dropped after 120 s (A-L3-04). |
| 4 | S->C | 0x22A CollectBaitFinishNotify `{result, object id}` | After BC003, the avatar plays BC004 / BC005 / BC006 with sound 0x20 / 0x1E / 0x1F for result 0 / 1 / 2. A wrong value or an early finish gives result 0. |
| 5 | S->C | 0x22B CollectBaitFinishReply `{uid, key, count, 8, 0}` | Results 1 and 2 only.: temporary inventory record, FLApp, UI 0x2082104. |

The world draws the result with weights 25 / 60 / 15 (nothing / found / special, A-L3-05). It
then draws the find from `found` (common worms, 2..8 units) or `special` (Platycodon,
Codonopsis, Ginseng, 1..2 units). These three roots are sold in no shop, and quests also hand
them out (REWARDATA 11-13) (A-L3-06).

## 3. Cooking

| # | Dir | Message | Rule / client effect |
|---|---|---|---|
| 1 | C->S | 0x22E StartCookingReq `{0, fish id, 3, slot}` | is the OK of the 0xC7 "Start cooking?" box. The fish id and slot are the keep-net panel's selection. |
| | | | The world refuses (reply `{0}`, the client does nothing) when: not in a zone, seated, busy, a reward is pending, not in a cooking area, the container is not 3, or the slot is empty or holds another fish. |
| 2 | S->C | 0x22F StartCookingReply `{1, kind, key}` | **The fish leaves the keep-net now** (the client clears the slot). The client stores, enters the cooking state (CM001/CM002 loop) and opens the cooking frame. |
| 3 | S->C | 0x230 StartCookingNotify `{object id}` | the cooking state of that avatar (sent like the bait notify; harmless for the cook). |
| 4 | C->S | 0x231 FinishCookingReq `{fish id ^ key}` | Sent by the frame's gauge when it reaches its target: **65** for kind 0 (8.42 s), **95 + rand()%5** for kind 1 (13.28..15.18 s), **100** for kind 2 (15.75 s). The world requires the right value and at least 8.0 / 12.5 / 15.0 s (A-L3-09). |
| 5 | S->C | 0x232 FinishCookingNotify `{kind, object id}` | (0..2 only). The cooking state plays CM003, then BC004/5/6. A wrong value or an early finish gives kind 0. |
| 6 | S->C | 0x22B CollectBaitFinishReply `{uid, dish, count, 8, 0}` | Kinds 1 and 2: the dish arrives in the temporary inventory (A-L3-08). |

The outcome kind (0 burnt / 1 cooked / 2 cooked very well) is decided at Start, with weights
20 / 60 / 20 (A-L3-07). The dish is `dishes[fish id % 4]`. The four dishes are REWARDATA's
"Fish Soup S/L/F/R" = ITEM `11 00 01` Filet Burger (+Power), `11 00 02` Fish Taco (+Luck),
`11 00 03` Sushi (+Focus Power) and `11 00 04` Fish and Chips (+Focus Rate). Kind 1 gives 1
dish, kind 2 gives 2, and kind 0 gives none.

### The cooking gauge (client, `net::CookingGauge`)

Port (start) and (update). The gauge starts with interval 0.03 s and step
0.01. Each time more than one interval has passed, the value goes up by 1. On values 45..55 and
85..90 the interval grows by the step, and the step grows by 0.004 up to 55 and up to 90. At 65
the gauge pauses for 1 s, then jumps from 66 to 72 and resets interval and step. When the value
reaches the target, the frame sends FinishCookingReq. One interval later it closes (UI 0x2082143
1) and plays sound 0x1B (100), 0x1C (65) or 0x1A (95..99). While cooking, the loop sound is
0x17/0x18/0x19 by avatar type. `world.cooking_gauge_timing` pins the times listed above.

## 4. The temporary inventory (container 8)

Rewards from collecting, cooking, fight rewards (FightingFinishReply item) and events all arrive
the same way. The client keeps ONE record, written, and sets
FLApp. While that flag is set it refuses new collections and cooking (GAMEIN 0x1C "Item has
not been processed."). The frame's "take" (command 2) sends ItemMoveReq(bag, first free
slot, 8, record slot). The bag is 1 for category < 8, 2 for < 0x0E and 4 for 0x11.

The world keeps the record as `Inventory::temp()` (container 8, one slot) and saves it in
`profile.json` as `characters[].temp_item`. It accepts moves out of container 8 into a bag the
item belongs to, and never moves anything into it. A bag also takes what "take" puts there:
food (0x11) goes to bag 4, its home bag since L5 (A-L3-10, A-L5-01). A record still pending at world entry is sent again with
CollectBaitFinishReply (A-L3-11). "Discard" (command 3, ItemDropReq) is not
handled yet. W3 lists item drop for G6w.

## 5. Checks (`ctest -L world`)

| Test | What it proves |
|---|---|
| `world.cooking_maps` | the bait spot box and cooking areas of all 11 real maps (7 spots, 8 maps with cookers) |
| `world.cooking_acceptance` | a headless session on The Sanctuary: catch a real fish, walk to the real bait spot, collect until something is found (12.7 s timer), take it into bag 2, walk into a real cooking area, cook the fish with the ported gauge, take the dish into bag 4, restart from `profile.json` and find both, decode all 45 frames cleanly |
| `world.cooking_refusals` | outside the spot or area, too early, tampered check value, seated, empty slot; an early finish burns the dish and the fish stays used |
| `world.cooking_pending_reward` | an untaken reward survives a restart and is offered again at world entry (Paradise Island) |
| `world.cooking_gauge_timing`, `world.cooking_service`, `world.bait_collection_service`, `world.cooking_client_handlers`, `world.cooking_temp_inventory`, `world.cooking_map_rules`, `world.cooking_rules_json` | the parts on their own, without the install |

## 6. What the cooking UI phase needs

**Done in LUI (`docs/lui.md`):** the bait-spot / cooking-tile picks, S10 / S11 on the fishing
core, the bait and cooking gauges, the keep-net "Start cooking?" path and the temporary inventory
pop-up with Transfer (Discard sends ItemDropReq, A-LUI-11). Open: the cooker particles, the sounds
(A-LUI-10), the FightingFinishReply reward record. The notes below are the original plan.

- **Avatar states** (G3): the bait state (BC001, BC002 ×4 with
  counter UI and UI 0x2012142 before the finish, BC003, BC004/5/6 + sounds
  0x20/0x1E/0x1F), and the cooking state (CM001, CM002 loop until
  CM003, BC004/5/6). `ClientApp::cook_event` (kBaitStart, kBaitResult, kCookStart, kCookFinish)
  is the hook. The click on the spot is (FLApp), and the box test
  before sending is `CookMap::in_bait_spot` with margin 0, or the same quad on the client's map
  objects.
- **Cooking frame** `FLCCookingFrame` (UI 0x2082143; registration, start,
  update): drive `net::CookingGauge` each frame, call `send_finish_cooking` on
  `Step::kFinish`, close on `Step::kClose`, and play `finish_sound()` / `cooking_sound(type)`. The
  lamps blink every step, and the 0x41..0x47 marks show the target band.
- **Keep-net panel** (`FlCInvenFishNetPannel`, UI 0x2082107, command 8):
  `cooking_start_gate(g)` → box 0x2089100 with GAMEIN 0xC7 → on OK
  `send_start_cooking(net, g, slot)`.
- **Temporary inventory frame** `FLCTemporaryInven_Frame` (UI 0x2082104):
  show `g.cook.temp`. "Take" calls `send_take_temp_item`; on GAMEIN 0x0C (bag full) show box
  0x2089000. "Discard" needs ItemDropReq. The chat line after a take is (0x1A, item name,
  100).
- **Map objects** (R3 already draws them): cooker particles `COOKER%03d.PTC` (A6/X1) and the
  cooker light.
- `FightingFinishReply`'s reward item (W4 handler) should fill `g.cook.temp` like does.
  Today it only broadcasts 0x2082104.
