# Server rules of the offline world (world/, phase W2+)

The original servers are gone. `world/` is our server: it sits behind the two in-process links
(login and game, W1 `fl_network/link.*`), answers the client with the original messages, and
keeps a save file. Rules come from what the client code sends and expects (report 03, the
handler code) and from the data tables; where neither says anything the value is ours,
lives in `data/world_rules.json` and has an entry in `docs/assumptions.md` (A-W2-xx).

| File | What |
|---|---|
| `world/world_service.*` | owns both links and the server-side connections; dispatches C->S messages; sends replies and pushes |
| `world/rules.*` | `WorldRules` from `data/world_rules.json` (embedded at build time; `--rules FILE` replaces it) |
| `world/profile.*` | the save file `profile.json` (account, 4 character slots, items), atomic writes |
| `world/inventory.*` | W3: items, equipment, keep-net of a character; ITEM.FOB view; equip rules |
| `world/shop.*` | W3: buy, sell, sell-all-fish and move rules (pure functions) |
| `world/world_items.cpp` | W3: the item requests and pushes of `WorldService`, starter kit, cast check, rod wear |
| `fl_network/handlers/session_handlers.*` | the client handlers of this flow (ports, below) |
| `fl_network/handlers/item_handlers.*` | W3: the client item handlers and senders (§6) |
| `fl_network/handlers/player_items.*` | the player-info item setters both handler files share |
| `fl_network/handlers/game_globals.h` | the original globals they write, as named fields |
| `fl_main/client_session.*` | wires world + client into FLApp (tick hook, watchdog, procs, scenario probes) |
| `world/quests.*`, `world/quest_log.*` | L2: quests (start, hand-in, rewards, give up, QuestList); see §8 and `docs/quest_rules.md` |
| `fl_network/handlers/quest_handlers.*` | L2: the client quest handlers, FLQuestData / FLQuestPannel logic, senders |

## 1. Per frame

`FLApp::frame` (order, PLAN §1.2 decision 5): **world tick** (the server reads what the
client sent last frame and answers) -> **client receive loop** (on both connections; the
handlers run and request states) -> watchdog -> state tick -> clock. One
request/reply round trip therefore takes one frame. ZoneJoinReply switches to state 7 inside its
handler (calls the state tick itself).

## 2. Session order

"L" = login link, "G" = game link. Every row is checked by `world.session_fresh` (headless client,
real handlers) and by the scenario `w2_session.fcs` (the real app, states 1 -> 2 -> 4 -> 7).

| # | Dir | Message | Who / evidence | Client effect |
|---:|---|---|---|---|
| 0 | | intro, then connect L | GameStartProc: 3 images (2.7 + 1.7 + 1.7 s), "Connect To LogIn Server OK!" | state 2 requested |
| 1 | S->C L | 0x03 LoginConnectedNotify | sent when the link is accepted | login expected, sends LoginReq |
| 2 | C->S L | 0x04 LoginReq | from the (empty) login globals | |
| 3 | S->C L | 0x05 LoginReply `{1, gs_key, 0}` | A-W2-03 | stores gs_key |
| 4 | S->C L | 0x08 ServerListNotify: 11 records + server time | A-W2-04 | Map Select slots, clock start, sends CheckInReq |
| 5 | C->S L | 0x06 CheckInReq (garbage u32, ignored) | | |
| 6 | S->C L | 0x07 CheckInReply `{1}` | | state 2, (slot clicks allowed) |
| 7 | user | Map Select slot click | (`front slot n`) | connects G to the slot's host/port |
| 8 | S->C G | 0x09 GameConnectedNotify | sent when the link is accepted | game expected, sends GSLoginReq |
| 9 | C->S G | 0x0A GSLoginReq `{name, gs_key}` | key must match | |
| 10 | S->C G | 0x0B GSLoginReply `{1}` | | (logs only on 0) |
| 11 | S->C G | 0x33 MyCharListNotify (last selected slot, the characters) | **before 0x3D**, A-W2-01 | (needs state 2): 4 slots, selection or 0xFF = create |
| 12 | S->C G | 0x78 UpdateAbilityNotify + 0x12D ItemListNotify (container 5), per character | A-W2-13/14 | stats/HP and equipment for the select screen |
| 13 | — | (no ZoneListReply here: only on request, A-W2-18) | oracle O1-BUG-1 | throws in state 2 and the client loses 0x3D |
| 14 | S->C G | 0x3D ChannelListReply (one row, row 0 = this map) | A-W2-07, A4b §6 | state 4 (6 with the tutorial flag) |
| 15 | C->S G | 0x35 CharCreateReq `{avatar 1..4, name, ""}` | `front create a name`, limiter slot 1 | |
| 16 | S->C G | 0x36 CharCreateReply, then 0x37 CharCreateNotify + 0x78 + 0x12D (container 5, W3) | A-W2-08, A-W3-01 | (releases slot 1) / fills the slot; the worn kit reaches the select screen |
| 17 | C->S G | 0x3A CharSelectReq `{name}` | `front select name` | |
| 18 | S->C G | 0x3B CharSelectReply `{1, name}` | | rebuilds player info, **sends ZoneJoinReq** |
| 19 | C->S G | 0x40 ZoneJoinReq `{channel_id of row 0, zone id}` | | |
| 20 | S->C G | 0x41 ZoneJoinReply `{1, object id, spawn x, z, slot}` | A-W2-05/06 | state 7 at once, shop file of the avatar |
| 21 | S->C G | 0x65 GameTime, 0x66 Weather, 0x78 UpdateAbility, 0x132 InvenSize, 0x12D ItemList, 0x12E FishList, 0x148 FunctionList, 0x25C QuestList, 0x24B CatalogList, 0x74 UpdateGold | A-W2-02/10/11 | HP (only from 0x78), capacities, clock, gold |

Other requests answered in W2: ZoneListReq -> 0x3F (sent by the select screen's character
click with row 0's channel id; the ONLY time the zone list is sent, A-W2-18); CharDeleteReq -> 0x39 `{status, name}`;
ZoneExitReq -> 0x44 `{1}` (client handler, FIX2); CheckOutReq -> 0x0D `{1}` (FIX2, A-FIX2-01:
the map-server session ends, the client reconnects the login server and returns to Map Select);
LogoutReq -> nothing (saved); RepaireItemReq -> 0x145 `{status, item serial}` + UpdateGoldNotify
(FIX2, A-FIX2-05).

## 3. Rules

**Login.** Always succeeds; the gs_key is a constant the GSLoginReq must echo (A-W2-03).

**Map servers.** One per Map Select slot, server id
(slot 0 = id 15 The Sanctuary ... slot 10 = id 20 Tournament), port 4100 + slot (A-W2-04). A map
with `enabled: false` gets no ServerList record, which disables its tile (tests id and
port for 0).

**Channels and zones.** One channel per map server, `map*100+1`; row 0 carries the slot's map,
which is the map the client loads (A-W2-07).

**Characters.** One account, four slots; slot = avatar 1..4. Names 2..12 bytes, unique
(case-insensitive). New characters get the starting values of A-W2-09. Selecting a character
remembers it as the next session's preselection (MyCharList selected slot).

**Zone join.** Allowed on the map server's own channel, for the selected character, at or above
the map's level (A-W2-06). Object id = 1000 + character id. Spawn = the map's rule point
(A-W2-05); the client adds the terrain height.

**Save file.** `profile.json` (A-W2-16), written after create, delete, select and zone join.

**Not yet (later phases).** Repair, drop, divide (G6w); item use, the cash shop, lucky box and renames are L5 (§10);
quests: §9 (L2). Fishing, bites, fight parameters, catches, exp, level-up and catalog: §7 (W4).

## 4. Client handlers ported in W2

All in `fl_network/handlers/session_handlers.cpp`; each writes `GameGlobals`
(`game_globals.h`, original addresses in the comments) and asks the app for state changes through
`net::ClientApp` (`client_app.h`, implemented by `fl_main/client_session`).

| Opcode | Message | Notes |
|---|---|---|
| 0x03 | LoginConnectedNotify | |
| 0x05 | LoginReply | statuses 4/5/6/other -> boxes 0x3B/0x01/0x6A/0x3A |
| 0x07 | CheckInReply | |
| 0x08 | ServerListNotify | id -> slot |
| 0x09 | GameConnectedNotify | |
| 0x0B | GSLoginReply | |
| 0x33 | MyCharListNotify | record offsets verified from deser (wire a/b/c/d/e/f/g) |
| 0x36 | CharCreateReply | |
| 0x37 | CharCreateNotify | |
| 0x3B | CharSelectReply | player-info rebuild incl. equipment setter |
| 0x3D | ChannelListReply | |
| 0x3F | ZoneListReply | |
| 0x41 | ZoneJoinReply | state 7 + state tick, shop load, quit on shop failure |
| 0x65 | GameTimeNotify | |
| 0x66 | WeatherNotify | |
| 0x74 | UpdateGoldNotify | |
| 0x78 | UpdateAbilityNotify | HP clamp |
| 0x12D | ItemListNotify | bag setter (ITEM.FOB stats for categories outside 1..6) |
| 0x12E | FishListNotify | keep-net / aquarium fish |
| 0x132 | InvenSizeNotify | A-W2-10 |
| 0x39 | CharDeleteReply | G2 (`fl_network/handlers/front_handlers.cpp`): box 9, the slot wiped by name |
| 0x0D | CheckOutReply | FIX2: limiter slot 2, Sleep(1500), login reconnect (-> CheckInReply -> state 2) |
| 0x44 | ZoneExitReply | FIX2: return state 4 / 5 -> player info back into the slot, that state |
| 0x145 | RepaireItemReply | FIX2 (`item_handlers.cpp`): durability = ITEM, boxes 0xD9 / 0xD7 / 0xD8 |

## 5. Items, equipment, shop, selling, durability (W3)

Code: `world/inventory.*`, `world/shop.*`, `world/world_items.cpp`; numbers in
`data/world_rules.json` → `items`; assumptions A-W3-00..10. Checked by `ctest -L world`
(`world.items_*`, on the real ITEM/FISH/SHOP tables) and the scenario `w3_items`.

### 5.1 Equipment slots (settled from code)

Equipment = container 5, slots 1..13 (player info + slot * 0x78, getters).
**An item can only be worn in the slot equal to its ITEM category (key byte 0)**: the
inventory windows send ItemMoveReq to container 5 only when `category == slot`
@, then checks the level and the avatar.

| Slot | Item (ITEM category) | Evidence |
|---:|---|---|
| 1-7 | hair, coat, pants, gloves, shoes, glasses, bag | avatar parts (docs/avatars.md) |
| **8** | **rod** - its record is the durability | TryCast < 1 → box GAMEIN **0xFB** "You must repair your fishing pole!"; ItemBuyReply gives a durability (ITEM) only to category 8; ChangeDurabilityNotify |
| 9 | keep-net upgrade ("Basic net"...) [I] | ITEM category 9 |
| **10** | **bait** | TakeChairReply status 4: slot 10 empty → chat **0x16** "Bait is not ready" |
| **11** | **float** | slot 11 empty → **0x17** "Float is not ready" |
| **12** | **hook** | slot 12 empty → **0x18** "Hook is not ready" |
| 13 | chemilight [I] | ITEM category 13 ("Basic light"...) |

The GAMEIN pointer array starts (loader), so 0x15: TakeChairReply
status 0 shows **0x15 "This seat is already taken"**. "Need to equip a fishing rod before sitting"
(0x14) is shown by the CLIENT's chair click when the avatar has no rod model
(avatar), before any request. R02 §5.3 ("slot 8 = bait count") is wrong; R03 §6.2
had the slots right but not status 0's text (A-W3-00).

Wear gates: ITEM (level) ≤ character level, else GAMEIN 0x20;
key byte 1 (avatar) 0 or the selected avatar, else GAMEIN 0x55.

### 5.2 Containers and the ITEM fields used

| Container | Holds | Size |
|---:|---|---|
| 1 / 2 / 4 | bags: clothes (cat 1-7) / fishing gear (8-13) / others (14, 16...) (A-W3-04) | InvenSize bag1/bag2/bag4 (A-W2-10), ≤ 50 |
| 3 | keep-net fish `{uid, fish_id, length_cm, caught_time, value}` | InvenSize keep_net |
| 5 | equipment, §5.1 | 13 |
| 6 | quick slots F1/F2 | 2 |
| 7 | the mouse-cursor item (FlCMouseItem 0x2080011; anything moved in) - **not a bag**: food and cash items (cat 17, 20+) live in bag 4 (L5, A-L5-01) | 50 |

ITEM.FOB (runtime offset / disk offset / getter): **level**
stack (100 = baits); **durability of a new rod** (Basic Rod 50);
cash flag; cash price
**buy price (ping)**; **sell price**
use kind. Wire stats u16 x4 = ITEM v4c, v50, v54, v58 (A-W3-09).

### 5.3 Requests

| Request | Rule | Reply |
|---|---|---|
| ItemBuyReq `{key, qty, ""}` (key = shop record, qty = record or a typed 1..250) | A-W3-02: sold in the avatar's shop on this map; avatar; not cash; qty; level (ITEM); gold ≥ buy × qty; room (stacking A-W3-05) | ItemBuyReply `{status, container, slot, uid, key, count}` (wire order, A-W3-10): 1 ok (+ **UpdateGoldNotify**, the reply has no gold), 2 not sold here, 3 not enough ping (box 0x0A), 4 other avatar, 5 bag full (0x0C), 6 level too low (0x44), 0 other |
| ItemSellReq `{container, slot, uid, qty}` | A-W3-06: the whole record at ITEM per unit; a keep-net fish at its stored value | ItemSellReply `{status, container, slot, gold, cash}`: 1 ok, 4 cannot be sold (box 0x13), 0 wrong uid/slot |
| SellAllFishReq `{}` | the sum of the fish's sell prices, computed now (x sell_value_multiplier, + the PingPower bonus; A-O1-06, A-L11-01); keep-net emptied | SellAllFishReply `{1, count, gold, cash}` (clears the client keep-net up to its capacity) |
| ItemMoveReq `{c1, s1, c2, s2}` (limiter slot 0) | A-W3-03: swap; every item must fit its new place (§5.1 for equipment) | ItemMoveReply `{status, place 1 + record, place 2 + record}`: 1 ok, 0 refused; always sent (frees limiter slot 0) |
| ThrowCorkReq (W3 placeholder; W4 owns it) | A-W3-08 cast check: bait (count ≥ 1) / float / hook worn, rod worn with durability ≥ 1, keep-net not full | ThrowCorkReply 1, or 0 (ignored) |

Pushes: **ChangeDurabilityNotify `{5, 8, d}`** whenever the rod wears (`WorldService::wear_rod`,
1 per catch, A-W3-08); ItemListNotify (containers 1/2/4/5/6/7) and FishListNotify (keep-net) at
world entry; ItemListNotify (container 5) per character on the select screen and after
CharCreateNotify. Everything is saved in `profile.json` (`characters[].inventory`, `keepnet`,
`next_item_uid`) after each change.

**Fish value.** "You earned %d experience points" number
`trunc(length_cm * 0.1f)` is the catch's EXP; a catch pays no gold. A
fish sells for the shop's price of its species and length, computed when it is sold
(`keep_net_fish_price`; A-O1-06, A-L11-01). The fish record's u32 (FightingFinishReply
FishListNotify / AquaStatusReply "value", CatalogListNotify) is the **map where the fish was
caught**, shown by the client as TXTDATA ;MapName (A-L11-01; pre-L11 saves are migrated, A-L11-02).

**Starter kit (A-W3-01):** worn Basic Rod `08 0S 01` (avatar S, durability 50), 20 Earthworms
`0a0003`, Honeybee float `0b0001`, Bronze hook `0c0001`; 1000 ping.

### 5.4 For W4 / G5 / G6w (interfaces)

- `WorldService::active_inventory()` → `Inventory*` of the selected character
  (`equipment(slot)`, `at(container, slot)`, `keep_net()`, `add_fish`, `all_items`).
- `WorldService::add_fish_to_keep_net(fish_id, length_cm, time, value)` → slot or -1 (full);
  `value` is the ping the fish sells for.
- `world::fish_catch_exp(FishRecord, length_cm, bonus)` = the number.
- `WorldService::check_cast()` → 0 or the GAMEIN id; `WorldService::wear_rod(n)`.
- Bait use per cast is W4's (the client learns a count change from UsedItemNotify 0x13C, handler
  not ported yet).
- Client: `net::send_item_move / send_item_buy / send_item_sell / send_sell_all_fish`;
  `ClientApp` hooks `wear_item` (avatar re-assembly), `shop_bought`, `shop_sold`,
  `fish_sold_all`, `item_moved`, `system_chat`, `item_durability` for the UI phase G5.

## 6. Client handlers ported in W3

`fl_network/handlers/item_handlers.cpp` (setters in `player_items.cpp`):

| Opcode | Message | Notes |
|---|---|---|
| 0x130 | ItemMoveReply | frees limiter slot 0; stores the record, then the one; equipment with wear = 1; statuses 2/3/4/5 → chat 0x19/0x5A/0x5A/0x59 |
| 0x134 | ItemBuyReply | bag setter; rod durability ITEM; boxes 0xDF/0x0A/0x0C/0x44 |
| 0x136 | ItemSellReply | clears the record, sets gold/cash; 4 → box 0x13 |
| 0x13F | SellAllFishReply | clears the keep-net up to its capacity, sets gold |
| 0x140 | AddItemListNotify | bags only; 5/6/7 logged |
| 0x141 | RemoveItemListNotify | only for my object id; bags and quick slots |
| 0x146 | ChangeDurabilityNotify | equipment slot durability (container byte unused); ≤ 0 → box 0xFB |

ItemListNotify (W2) now uses the shared `item_from_wire` (A-W3-09).
## 7. Fishing (phase W4)

Code: `world/fishing.*` (the service), `world/fishing_rules.*` (pure rules: pools, bites, sizes,
fight parameters, value), `world/fishing_progress.*` (catalog, species records, best fish in
profile.json "fishing"), `world/progression.*` (exp curve). Over W3: the keep-net is W3's
(`Inventory::keep_net`, `add_fish_to_keep_net`), casts go through `check_cast()`, the rod wears
through `wear_rod()`, the exp formula is `world::fish_catch_exp`. Numbers: `data/world_rules.json` "fishing" and
"progression". Assumptions: A-W4-01..16.

### 7.1 One catch, message by message

Checked by `world.fishing_sequence` (real handlers + world) and the scenario `w4_fishing.fcs`.

| # | Dir | Message | World rule | Client handler (port) |
|---:|---|---|---|---|
| 1 | C->S | 0xC9 TakeChairReq `{seat}` | seat exists, free, level gate (slot 0 seat 51: level 100), rod (A-W4-01) | |
| 2 | S->C | 0xCA TakeChairReply `{1}` (0 refused, 4 bait/float/hook missing) | | seated, UI 0x2082102; 0 -> GAMEIN 0x15 line; 4 -> 0x16/0x17/0x18 |
| 3 | C->S | 0xCE FishingReadyReq `{}` | seated, complete kit, rod durability > 0 | sent by S2 begin |
| 4 | S->C | 0xD0 FishingReadyNotify `{object id}` (else ErrorNotify `{0}`) | | (avatar) |
| 5 | C->S | 0xD1 ThrowCorkReq `{x, z, power}` | ready, no cast running, cork <= 60 from the seat, keep-net room, bait (A-W4-02); bite drawn now | |
| 6 | S->C | 0xD2 ThrowCorkReply `{1}` (0 refused; W3 `check_cast()` first) | | cork lands; night hint below level 11 |
| 6b | S->C | 0x13C UsedItemNotify `{0, 5, 10, uid, key, count}` | one bait used per accepted cast (A-W4-10); status 1 when the last one is gone | equipment slot 10 record |
| 7 | S->C | 0xD4 BiteFishNotify `{object id, 0, fish id, length cm}` after the cork's flight (cast clip, 1.2-6 s; FightingMotionTrade 8..11 fixes it) + a 5..15 s wait by bait and pool (A-FIX7-01) | pool of the map, bait, hour (A-W4-04..07) | fish, size buckets, distance = len * f5106 (x0.15 below level 11) |
| 8 | C->S | 0xD5 StrikeFishTrade `{object id, 1}` | only with a pending bite | flag 0 = miss: no reply (A-W4-12) |
| 9 | S->C | 0xD6 StrikeFishReply `{fish, length, gauge_a, gauge_b, p0..p4, 0}` | fight parameters (A-W4-08) | 50 x 5 table `v*100>>2` |
| 10 | C->S | 0xD9 FightingFinishReq `{1, stats.., fish id, score, xor}` | the hooked fish | built |
| 11 | S->C | 0xDA FightingFinishReply `{1, fish, length, time, catch map, 3, slot, no item}` (A-L11-01) | keep-net insert, species records, best fish | keep-net + "... is added to net. You earned N experience points" |
| 12 | S->C | 0x74 UpdateGoldNotify `{gold, second}` | unchanged: the fish is paid on sale (A-W4-03, priced then: A-L11-01) | |
| 13 | S->C | 0x73 UpdateExpNotify `{0, 0, total exp, bar PERCENT 0..100}` (A-O1-04) | + exactly the N the client printed (proven formula) | |
| 14 | S->C | 0x72 LevelUpNotify `{0, object id, level}` per level crossed | exp curve (A-W4-09) | level, sound 6 |
| 15 | S->C | 0x146 ChangeDurabilityNotify `{5, 8, d}` | the rod wears `rod_wear_per_catch` (W3 `wear_rod`, A-W3-08) | (W3) |

A lost fight (`FightingFinishReq` result 0) gets `FightingFinishReply {0}`: no keep-net entry, no exp,
no gold; the client stays seated (LOSE effect); then the rod wears
`items.rod_wear_per_lost_fight` (ChangeDurabilityNotify). Only when that breaks the rod (durability
0) the answer is `{2}`: the client stands up (S7) and hides the fish-god count frame 0x2082150
(G4b, A-G4B-01; `world.fishing_lost`, `world.fishing_rod_breaks`).
RiseChairReq -> RiseChairNotify `{object id, seat}` frees the seat; the client stands
the avatar on the chair whose seat number is that byte, so it must be the seat (A-G3-06).
CatalogUpdateReq `{fish, len, time, catch map, 3, slot}` -> CatalogUpdateReply `{1}` moves a keep-net
fish into the catalog (A-W4-13); the entry keeps the catch map (CatalogListNotify -> album
"Location", A-L11-01). At world entry FishListNotify carries the keep-net and
CatalogListNotify the catalog.

### 7.2 What the client decides and what the world decides

Client (ported later in G4a/G4b): aiming, the cast animation, the strike gesture and its window
roll (it sends flag 1 or 0), the whole fight (distance, tension, HP drain) and win/lose. World:
the seat, readiness, the cast's validity, **which fish, how long, when**, the fight parameters, and
the rewards. The exp the client prints and the exp the world credits come from the same proven
formula (`world::fish_catch_exp` = `net::catch_line_exp`, checked on 110,000 simulated catches).

### 7.3 Bait and gear (W3 boundary)

`world::FishingGear` is the only way the fishing rules see equipment: rod (+ durability), bait (+
count and ITEM code), float, hook; `consume_bait` once per accepted cast. The world service installs
`InventoryGear` over W3's equipment (slots 8/10/11/12); the bait's ITEM code drives the bait rules
(W3's starter kit: Earthworm 0A0003). `StarterGear` (full kit, endless bait) is used by the rule
tests only. The keep-net is W3's: a catch calls `add_fish_to_keep_net(fish, len, time, value)` and
W3's SellAllFish/ItemSell pay the stored `value`; a catch then calls `wear_rod(rod_wear_per_catch)`.

### 7.4 Client handlers ported in W4

All in `fl_network/handlers/fishing_handlers.cpp`; state in `GameGlobals::fishing`
(`FishingClient`), `GameGlobals::catalog`, `exp_bonus`, `ping_bonus`
avatar/UI reactions go to `ClientApp::fishing_event` (G3/G4).

| Opcode | Message | Notes |
|---|---|---|
| 0xCA | TakeChairReply | statuses 0/1/4 |
| 0xCD | RiseChairNotify | |
| 0xD0 | FishingReadyNotify | |
| 0xD2 | ThrowCorkReply | night window 21.5-24 / 0-5.25 h, level < 11, no chemilight -> hint 8 |
| 0xD4 | BiteFishNotify | buckets, distance |
| 0xD6 | StrikeFishReply | fight table; gauges/flag only for category != 0 |
| 0xDA | FightingFinishReply | keep-net, catch line, lost panel, reward popup |
| 0x72 | LevelUpNotify | kind 0 level / 1 grade |
| 0x73 | UpdateExpNotify | kind 0 total + bar / 1 grade exp line |
| 0x75 | UpdateBestfishNotify | no-op |
| 0x24B | CatalogListNotify | slot = catalog number - 1 |
| 0x24D | CatalogUpdateReply | limiter slot 3 released |
| 0x13C | UsedItemNotify | containers 4/5/6; float/hook lost boxes 0xE4/0xE5 |

Senders (the avatar FSM will call them in G3/G4; the scenario `front fish ...` uses them now):
`send_take_chair`, `send_fishing_ready`, `send_throw_cork`
`send_strike`, `send_fighting_finish` (5 stats + xor from player info),
`send_rise_chair`, `send_catalog_update`.
## 8. Fight parameters: client semantics (GCORE feedback for W4)

What the client does with BiteFishNotify and StrikeFishReply, proven from the code ported in
`fl_objects/fishing` and `fl_objects/tension` (details and addresses: `docs/fishing.md`):

- **Bite size** (BiteFishNotify `size`, also StrikeFishReply `size_factor_f32`): fight distance =
  `size * FISH f5106` (`x0.15` below level 11). The raw size also picks the cork bite
  class (> 10.99/30.99/50.99/80.99/150.99), the lift animation group (15/50/100/300),
  the hook/fight animation grade (< 50, < 200, else) and a pull bonus tier `ftol((size-1)*0.05)`
  W4 sends the length in cm (A-W4-05), which matches these thresholds (A-GC-12).
- **p0** (stored `p*100>>2`): fish distance removed by every reel turn in the right direction
  (`ftol(p0)`). The fight is won when the distance reaches 0.
- **p1**: after a hit, `rand()%100 < p1/2` -> "fish turn": the next hit gains an extra
  `p2 * p3 * 0.01` and the angry-face/round triggers play. The chance is
  computed from the RAW stored value (`(stored << 2) / 200`); our client read the de-obfuscated p1
  until FIX4, which made it 0 % (A-FIX4-02).
- **p4**: line HP = **the player's HP** (FIX5, A-FIX5-01). While the tension arrow is in the
  danger zone the client takes 1 HP every 0.1 s (10 per second); at 0 the line snaps, the fight is
  lost and the client sends FightingFinishReq result 0 with s4 = 0. Every tick overwrites the
  player's HP (clamped to the max), so p4 above the maximum freezes the HUD bar (the bug
  FIX5 fixed). The danger zone is mostly not avoidable by reeling: the fish's pull (arrow rotation)
  comes from FISH columns (amplitude `f5109 + tier bonus` per pattern of `[f510a, f510b]` s, side
  rule `f510c`) and a hit swings the arrow back by `opp` <= 0.037 rad (mostly 0.003) per frame of
  the hit pause, so a player spends about 45 % of the fight in danger (A-FIX5-04).
- FightingFinishReq `ftol_u32` = the sum of all gains (= the fight distance for a win), useful for
  validation. FightingFinishReply status: 1 caught, **0 = lost, stay seated**, 2 = lost and stand
  up (A-GC-11).

**The world's formula (A-FIX4-01, `world::fight_params`).** Expected gain per hit
`E = d_max(level) * 60 / (turns_per_factor * f5108)`, d_max = the client's distance of the species'
largest fish **at the player's level** (x0.15 below 11), so landing a fish of length factor f takes
`f * turns_per_factor * f5108 / 60` hits at every level. `p0 = max(1, floor(E / (1 + chance * 5)))`,
chance = p1/2 %; the fraction goes into the turn bonus `p2 = (E - p0) / chance * 100 / p3`, so the
integer p0 does not distort small gains. `p1 = 2 * (4 + 2 * f510a)`, `p3 = 50 + 10 * f510b`,
`p4 = character HP` (FIX5; was `max(HP, hp_floor 1000)`). Shipped: `turns_per_factor` 400.

**Reel rates (measured in the sim).** Keyboard (scheme 0, the default): about **13.5 hits per
second**. Reply_Kebord 43.96 rad/s is 7 revolutions per second, and the keyboard turn detector
counts two turns per revolution: its prev-quadrant-2 case tests the mouse quadrant
which is 0 in keyboard mode (faithful, A-FIX4-01). Mouse circles (scheme 1, L9's option): one hit
per circle, 4 per second for the sim's good reeler.

**Simulation** (`unit.fight_sim`: real FISH/CORK/FIGHTINGDATA, the 85 catalogued species x levels
1, 10, 11, 30; per species and level 24 keyboard runs, 24 mouse runs (lengths `factor * max_cm`,
factor 0.3..1 stratified) and 6 no-input runs; 60 fps; every run walks the whole FSM from the cast).
Keyboard player: holds the key that hits the fish's side and follows a side change after 0.25 s
(`test::HumanKeyboardReeler`). Mouse player: one circle per 0.25 s in the right direction.
Species means (min-max, median) and the longest win (FIX4, line HP 1000; FIX5's table with p4 = HP
follows below):

| Rules | Level | Keyboard wins | Keyboard mean s (median) | Keyboard max s | Mouse wins | Mouse mean s (median) | Mouse max s | No input |
|---|---|---|---|---|---|---|---|---|
| before (W4 + A-GC-13, port bug A-FIX4-02) | 1, 10 | 2040/2040 | 0.8-1.5 (1.1) | 2.3 | 2040/2040 | 2.1-4.8 (3.1) | 7.1 | 510/510 lost after 77-104 s |
| before | 11, 30 | 2040/2040 | 4.0-9.0 (6.0) | 13.6 | 2040/2040 | 13.3-32.6 (20.2) | 49.4 | 510/510 lost after 77-104 s |
| **FIX4** | **1, 10** | 2040/2040 | **2.4-30.7 (21.0)**; 13.1-30.7 without the 5 exempt | **46.3** | 2040/2040 | 7.5-110.4 (72.0) | 163.6 | 510/510 lost after 189-241 s |
| **FIX4** | **11, 30** | 2040/2040 | **13.1-30.7 (20.9)** | **46.3** | 2040/2040 | 44.2-110.2 (71.4) | 163.4 | 510/510 lost after 189-241 s |

Exempt (a fish whose whole distance at the level is shorter than the hit target: E < 1, p0 stays 1
and the bonus 0): at levels 1-10 Asiatic Ricefish (2.4 s), Pale Chub, Kumgang Minnow, Tench (7-9 s)
and Shuttles Hoppfish (22 s, 15 % shorter); at 11+ Asiatic Ricefish (14.6 s). For the other 80
species the keyboard mean at level 1 is within 20 % of level 30 (most within 5 %). The mouse fights
are about 3.4 x the keyboard ones because the keyboard counts two turns per revolution; the user
decides about the mouse scheme separately (no client change).

**Frame rate** (`unit.fight_fps`, 8 species x 16 fights per level and player at 60 / 155 / 240 fps;
`unit.strike_window_fps`): mean fight keyboard 21.62 / 21.64 / 21.86 s at level 1 and 21.30 / 21.27 /
21.45 s at level 30; mouse 75.4 / 75.0 / 74.1 s and 74.1 / 73.8 / 72.7 s (all within 2 %). The
strike window is the clip's frames / 30 at every rate (Perch Cork_113: hooked presses 1.27..2.72 s,
window 38..82 = 1.267..2.733 s). Per frame in the original as well, and kept (A-FIX4-03): the arrow's
swing-back during the hit pause and the 0.1 s drain-timer reset, so the line HP a fight costs varies
a little with the frame rate. `FC_SIM_FPS=155` runs `unit.fight_sim` at another rate: at 155 fps
the result is the same (mouse 2040/2040 per level); at 240 fps the mouse player keeps >= 95 % for
every species but the Axolotl (21/24: the arrow can wrap past the bottom of the dial).

**Hardware** (`tests/scenarios/fix4_hw_fight.py`: the real GPU at play.bat's frame rate, here vsync
240 fps; a new level-1 character on The Sanctuary seat 1; REAL OS input: Space at the middle of the
bite clip's strike window, then it holds the arrow key under the blinking green hint light (read
from the screen) and switches when the other light blinks). Client log, S6 begin -> finish, next to
the sim (`play()` with the same fish, length and level, 40 seeds at 240 fps):

| Fish (level 1) | Hardware s | reel turns / hits | Sim mean s (min-max) |
|---|---|---|---|
| Hoppfish 10.34 cm | 25.8 | 348 / 324 | 22.6 (22.5-24.2) |
| Striped Shinner 28.45 cm | 22.0 | 294 / 279 | 26.3 (24.2-28.1) |
| Goby Minnow 16.99 cm | 17.1 | 228 / 223 | 19.9 (18.0-23.1) |
| Goby Minnow 22.05 cm | 31.4 | 424 / 404 | 25.6 (22.8-29.0) |
| Chub 21.18 cm | 17.6 | 233 / 224 | 16.6 (16.0-17.4) |
| Asiatic Ricefish 3.07 cm (exempt) | 2.5 | 23 / 23 | 1.9 |

Mean of the five: hardware 22.8 s, sim 22.2 s; the reel turns 13.2-13.5 per second as in the sim.
The world's time (StrikeFishReply -> FightingFinishReq) is 1.6 s longer (the S5 hook clip). Earlier
hardware runs of the same script took 47-63 s or lost after 181 s because the script's side detection
failed (a grey-level step of 25 where the light changes the region's mean by ~3; then a brightness
test fooled by the yellow combo ring): 0-1 key switches and 22-65 % of the turns on the fish's side.
The green-pixel test fixed it (93-98 % hits).

**Logs** (A-FIX4-04): the client writes `Fight: FightingFinishReq result R after S s (S6 begin ->
finish; ..., reel turns N, hits H)`, the world `[world] fight finished (...): result R after S s (StrikeFishReply ->
FightingFinishReq); p0 .. p4 ..`. Per-species numbers: `build/win64/test_out/fishing/fight_sim.csv`
and `fight_fps.csv`.

**FIX5: the fail state (A-FIX5-01..04).** p4 is the character's HP, with no floor. The client
drains it 10 per second in the danger zone and writes it into the player's HP, so the HUD bar and
the fight panel's gauge follow it. At 0 the line snaps: result 0, s4 0, LOSE, the avatar stays
seated. The world keeps the reported HP, and both sides regenerate 1 HP per 0.4 s whenever no fight
runs. The maximum HP is 300 (`characters.start`; older saves are raised on load).

The danger share is about 45 % whatever the reel does. A hit's swing-back
`clamp((17 - (size + f5109 + tier) * 0.04545) * 0.004, 0.003, 0.04)` is mostly the minimum against
pulls of 1.3-4.3 rad per pattern (`unit.fight_arrow_control`: held key 49 %, no input 52 %, a
player who watches the arrow 20 % but 37 s instead of 21 s). The skill is to reel fast on the right
side, so the fight ends before the line HP does. `turns_per_factor` stays 400 (FIX4's fight
lengths).

`unit.fight_sim` (60 fps, 85 species x 24 sizes per level and player). The careless player
notices a side change after 0.8 s and has the key up for 1 s of every 3 s:

| Line HP (p4) | Level | Keyboard wins (species means s) | HP used | Careless wins (mean s, HP used) | Mouse wins | No input |
|---|---|---|---|---|---|---|
| before: max(HP 100, floor 1000) = 1000 | 1, 10 | 2040/2040 (2.4-30.7, median 21.0) | 78 (bar full) | 2040/2040 (37.0, 138) | 2040/2040 | 510/510 lost after 189-241 s |
| before | 11, 30 | 2040/2040 (13.1-30.7, median 20.9) | 81 (bar full) | 2040/2040 (38.0, 141) | 2040/2040 | 510/510 lost after 189-241 s |
| HP 100 (no floor, old maximum) | 10 | 1442/2040 (2.4-23.9) | 67 | 712/2040 (26.3, 85) | 148/2040 | 510/510 lost after 22-39 s |
| HP 100 | 11, 30 | 1414/2040 (11.8-23.5) | 69 | 699/2040 (27.2, 87) | 77/2040 | 510/510 lost after 22-39 s |
| **FIX5: HP 300** | **1, 10** | **2039/2040 (2.4-30.7, median 21.0)** | **78** | **1961/2040 (36.7, 136)** | 963/2040 | **510/510 lost after 53-78 s** |
| **FIX5: HP 300** | **11, 30** | **2039/2040 (13.1-30.7, median 20.9)** | **81** | **1954/2040 (37.6, 139)** | 945/2040 | **510/510 lost after 53-78 s** |

(With HP 100 the means count won fights only, so they are shorter.) The HP carries over between
fights. In `unit.fight_sim_session` (level 30, eight fights in a row per species, 50 HP of
regeneration between fights = 20 s of catch display, cast and bite wait):

| Player | Wins | Mean HP at the strike |
|---|---|---|
| keyboard | 572/680 | 231 |
| careless | 378/680 | 171 |
| no input | 0/170 | |

A player who keeps fishing at low HP rests or uses an HP item. The test asserts the following:

- per species, the keyboard player wins >= 85 %, the HP drops, and no input always loses with the
  line HP at 0;
- per level, the keyboard player wins >= 97 %, and the careless player loses >= 2 % but wins
  >= 50 %;
- in the session, the keyboard player wins >= 75 %.

`FC_SIM_HP=<n>` measures another line HP; the "before" rows are `FC_SIM_HP=1000`. The mouse
scheme (L9's option) is left to the user.
`unit.fight_fps` now runs with an undrainable line HP, because it measures frame-rate independence
and not balance.

History: GCORE (A-GC-13) measured only level 30 with mouse circles (13-33 s mean, max 50 s) and
raised `hp_floor` 10 -> 400; FIX4 replaced that with the table above;
FIX5 removed the floor (p4 = the HP).


## 9. Quests (phase L2)

Full rules, evidence and the UI hand-off: `docs/quest_rules.md`. In short: QuestListNotify at world
entry carries every QUESTDATA row `{id, start, state}` (0 done, 1 available, 2 in progress);
StartQuestReq is accepted on the quest's map with ReqLevel/ReqGrade met and no other quest in
progress (StartQuestReply `{1, start time}`); the hand-in (FinishQuestReq `{quest, [container,
slot]}`) must name keep-net fish caught after the start that meet RequestFishID/RequestSize/
Quantity (and RequestItem units); success removes them, marks the quest done and pays the
REWARDATA rewards (ping -> UpdateGoldNotify, grade exp -> UpdateExpNotify kind 1 + LevelUpNotify
kind 1, items -> FinishQuestReply records in bags 1/2/4). FailQuestReq makes it available again.
States live in profile.json "quests". Numbers: data/world_rules.json "quests". Assumptions:
A-L2-01..13.


## 10. Cash shop, item use, lucky box, renames, character unlocks (phase L5)

All in `docs/cash_shop_rules.md` (rules, message table, the UI work left). In short: offline
cash is a free local balance per account (`cash_shop.start_balance`, free top-ups; **not real
money**); CashItemBuyReq buys an offer of the avatar's CASHSHOP file into the item's home bag
1/2/4 (rentals keep their expiry); ItemUseReq covers every kind the client handles (stat foods,
+20% exp - credited by W4's catch formula -, +20% fish price - paid by W3's sale -, HP items,
scan, shoestring), always followed by UsedItemNotify; lucky boxes, the Renamer and the Kinyo/Sena
unlock (CashItemBuyGameClientReq from the create screen; a locked avatar's CharCreateReq answers
status 0). Code: `world/cash_*.{h,cpp}`, `world/item_use.*`, `world/world_cash.cpp`; client
`fl_network/handlers/cash_handlers.*`. Assumptions A-L5-01..09. Tests: `ctest -L world -R
"world\.(cash|item_use|kinyo|lucky)"`.

## 11. Aquarium (phase L1b)

The message contract is `docs/aquarium_rules.md` (L1a); this section lists what the world
decides. Code: `world/aquarium.*` (service), `world/aquarium_rules.*` (numbers + ageing),
`world/aquarium_data.*` (save data, `profile.json` → character → `"aquarium"`). Numbers:
`data/world_rules.json` `"aquarium"`. Assumptions: A-L1B-01..12. Acceptance:
`ctest -L world -R aquarium` (`tests/world/test_aquarium.cpp`) and `scenario.l1b_aquarium`.

### 11.1 Session order

| Step | Client | World |
|---|---|---|
| 1 | CharSelectReq (return state 5 set by "Go to aquarium", case 6) | CharSelectReply 1, **then AquaListNotify** (always, for every CharSelectReply 1; a character without a tank gets the starter Basic Tank first) |
| 2 | state 5 (no ZoneJoinReq); clears the return state and, with CharSlot, sends AquaSelectReq for list entry 0 | AquaSelectReply {1, key, water, recommends}; the **first select of a session** adds InvenSizeNotify, the keep-net FishListNotify (category 3), UpdateGoldNotify, AquaRankingListReply, FavoriteAquaListNotify; then AquaStatusReply of the selected aquarium |
| 3 | From the game: ZoneExitReq, AquaSelectReq | ZoneExitReply, then as step 2 |
| 4 | every 10 min on the main page and when the tank view opens: AquaStatusReq | AquaStatusReply |

### 11.2 Rules

| Request | Rule |
|---|---|
| AquaSelectReq | 1 for an own key (it becomes the session's selected aquarium: fish moves go there), else 0 |
| AquaStatusReq | ages the tank to now, then 1 with **one record per bag slot below the capacity** (an empty slot as fish id 0xFFFFFFFF: empties it, so a visit's fish never stay in the bag) + every fish, then the water; 2 for a foreign key, 0 without a character |
| ItemMoveReq {10, a, 3, k} | exhibit: the keep-net fish k moves to aquarium slot a of the selected aquarium (the real client's "Put into aquarium", oracle run l1b_run2). The fish at the 2nd place moves to the 1st, the 1st must be empty. Refused (0) when a fish is longer than the tank's ITEM v54 (the client's own box: "Fish greater than N Cm can not be put in this aquarium"). A new aquarium fish starts at freshness 100, food 0. ItemMoveReply, then AquaStatusReply (the seven values) |
| ItemMoveReq {3, k, 10, a} | a living fish back to an empty keep-net slot (offers only freshness > 0) |
| Ageing (any access) | per day: water +5 (max 100); each living fish eats 10 food; each day without food costs 10 freshness, 20 while the water is ≥ 50. Exact for any split of time. Freshness 0 = dead, stays in the tank (shown belly up), is never fed |
| AquaFeedReq | the three keys must be 0x100001/0x100004/0x100007 and not all amounts 0 (else 4); key not own: 2; no living fish: 0 (nothing sold); cost n1·5 + n2·5 + n3·10 (ITEM v70) > gold: 3; else 1: every living fish gets food and freshness += n1 + n2 + 2·n3 (caps 100), one entry {slot, food} per fed fish, then UpdateGoldNotify |
| AquaReplaceWaterReq | 1000 ping (box 0x67): water 0, UpdateGoldNotify; short of ping: 0; foreign key: 2 |
| AquaUpgradeReq | the Seaweed theme (Waterweed 1..11 = "Reef 1/11" in the original shop) goes one level up for the next level's ITEM v70, then AquaListNotify + UpdateGoldNotify; at level 11: 5; Basic Tank (not in the theme): 6; foreign key: 2; short of ping: 3 |
| ItemBuyReq {AQUASHOP key, 1, name} | (the third field is the typed aquarium name) a new aquarium: AquaAddNotify, AquaListNotify, UpdateGoldNotify. Refusals as ItemBuyReply: name empty / > 10 bytes / already one of the character's names / qty != 1: 0; not category 14: 2; 5 aquariums already: 5; short of ping: 3. Keys not in AQUASHOP.FOB go to the W3 shop |
| AquaRankingListReq / open | list 1: this week's recommendations (weeks start Monday), list 2: all-time, list 3: the 12 latest aquariums (ring, newest first). Every character of the profile takes part (a never-selected character gets its starter tank then). Record {rank, key, week count, total, name, owner, tank item} |
| AquaViewReq | key ≠ 0: any aquarium of the profile; key 0: by character name (its first aquarium) or aquarium name, case-insensitive. 1 {key, tank item, recommends, {fish id, length, freshness}…}; 2 when not found |
| AquaRecommendReq | own: 0; unknown: 2; same character + aquarium + day again: 3; else 1 (total and week counters) |
| AquaRegistFavoriteReq | op 1: unknown key 2, 10 favourites already 4, else 1 (adding a favourite twice is 1); op 0: 1 (deleting a missing one too); other ops 0. FavoriteAquaListNotify after every status 1 |

### 11.3 Client handler fix (W3 port)

`fl_network/handlers/item_handlers.cpp` ItemMoveReply: the fish of the record (2nd place)
is read, its slot emptied, and the record (1st place) receives it.
The W3 port copied the just-emptied slot back, which lost an exhibited fish on the client.

## 12. Bait collection and cooking (phase L3)

Full rules, message tables and evidence are in `docs/cooking_rules.md`. Code: `world/bait_collection.*`, `world/cooking.*`,
`world/cooking_map.*` (bait spot box + cooking-area tiles from the real maps), `world/cook_rules.*`
(`data/world_rules.json` "cooking"), `world/world_cooking.cpp` (handlers, re-offer);
client: `fl_network/handlers/cook_handlers.*` (senders, `CookingGauge`).
Assumptions A-L3-01..11.

- CollectBaitStartReq → CollectBaitStartNotify `{object id, key}`; after ≥ 12 s CollectBaitFinishReq
  `{time ^ key}` → CollectBaitFinishNotify `{result, object id}` (+ CollectBaitFinishReply with the
  find for results 1/2). Only inside the map's bait spot box.
- StartCookingReq `{0, fish, 3, slot}` → StartCookingReply `{1, kind, key}` (+ StartCookingNotify),
  the fish leaves the keep-net; after the gauge time FinishCookingReq `{fish ^ key}` →
  FinishCookingNotify `{kind, object id}` (+ CollectBaitFinishReply with the dish for kinds 1/2).
  Only in a cooking area (tile attribute 401..499).
- Rewards wait in the **temporary inventory**, container 8 (one record, `Inventory::temp`, saved as
  `temp_item`, re-sent at world entry); ItemMoveReq(bag, slot, 8, 0) takes them (bag).
- **For other phases:** the range checks use the position O1's MoveCompleteReq handler records
  (A-O1-05, A-L3-01); `WorldService::player_position()`, `bait_collection()`, `cooking()`,
  `cook_map(map)`; `ClientApp::cook_event` for the avatar/UI side.
## 13. Other players and NPC fishers (phase L6)

Code: `world/presence.*` (who is in a zone, what the others are told), `world/presence_world.cpp`
(the player's side in `WorldService`), `world/bots.*` + `world/bot_rules.h` (NPC fishers),
`fl_network/handlers/presence_handlers.*` (the client handlers, state for FLOtherAvatar).
Numbers: `data/world_rules.json` "bots". Assumptions: A-L6-01..10. Checked by `ctest -L world`
(`world.other_avatar_handlers`, `world.presence_snapshot`, `world.bot_rules`, and on the real
maps `world.bots_seen_by_client`, `world.bots_yield_seat_to_player`,
`world.presence_player_broadcast`, `world.bots_deterministic`) and the scenario `l6_bots`.

### 13.1 What the original server relayed

The client code shows which notifies exist for other players and what each does to an
FLOtherAvatar (class). The server's job was to relay what one
client did to the others in the same zone:

| A client sends | The others get | Their handler does (FLOtherAvatar) |
|---|---|---|
| (enters the zone) | 0x67 AddPCNotify | new avatar of kind slot-1, position, name, level, grade, equipment (per item) |
| (already there, for a joiner) | 0x68 PCStateNotify | seat + one of 6 fishing states (§13.2) |
| 0x6A MoveReq | 0x6B MoveNotify | walk to the second triple (walk or run) |
| 0x6C MoveCompleteReq | 0x6D MoveCompleteNotify | snap if within 0.3, else walk on |
| 0xC9 TakeChairReq (reply 1) | 0xCB TakeChairNotify {id, seat} | put at the chair, turn, then sit (FSM 2) |
| 0xCE FishingReadyReq | 0xD0 FishingReadyNotify {id} (to everyone) | back to seated when a fishing step was running |
| 0xD1 ThrowCorkReq (reply 1) | 0xD3 ThrowCorkNotify {id, x, z} | cork at (x, -0.2, z) |
| (world: the bite) | 0xD4 BiteFishNotify (to everyone) | FSM 4 and the fish (not for fish 0x5E) |
| 0xD5 StrikeFishTrade | 0xD5 StrikeFishTrade | strike animation 0x12 |
| 0xD7 FightingStartTrade {id, fish} | the same | FSM 5 |
| 0xD8 FightingMotionTrade {id, motion, arg} | the same | motions 8-10 cast (FSM 3), 0x11 cork reeled in, 0x14-0x1B fight (FSM 6); every motion plays as animation |
| 0xD9 FightingFinishReq | 0xDB FightingFinishNotify {id, caught, fish, length} | result 1 caught / 2 lost |
| (a big catch) | 0xDC FishUpNotify {name, fish, length} | zone notice "%s %s %0.2fCm %s" (UI 0x2082131) |
| 0xCC RiseChairReq | 0xCD RiseChairNotify {id, **seat**} | back at that chair, FSM reset |
| (leaves) | 0x69 DeleteObjectNotify | avatar removed |

MoveOKReply / MoveErrorReply have the empty handler and the original client walks
without them (O1 runs 3-4): the world does not send them (A-L6-04).

### 13.2 Wire facts settled from code (corrections to report 03 / the generated names)

- **Positions are (x, z, height).** MoveNotify builds the target as
  (f0, f2, f1); MoveCompleteNotify and AddPCNotify the
  same. The original client's MoveReq bytes agree (oracle run4 #35: 47.93, 82.83, 0.172 = the spawn
  x, z and the terrain height). The generated field names y/z of these messages are swapped.
- **MoveReq's first triple is where the avatar stands, the second where it goes.** Sender
  (from, to, run) writes `from` to, which Serialize writes first; mode = run + 1
  (1 walk, 2 run); a negative x or z is not sent. The generated names `to_*` / `from_*` are swapped.
- **The walk target for a chair is the chair's own position** (oracle run4 #41: target
  47.900, 77.525 = Sanctuary chair 1), and the client sends TakeChairReq **before**
  MoveCompleteReq (#42, #43).
- **RiseChairNotify's second byte is the chair number** (looks it up
  logs "Couldn't Find Chair in RiseChairResult!" otherwise). W4 sends 0 to the player's own client,
  whose handler only uses it for other avatars; the world sends the seat to the others.
- **PCStateNotify** (table): 1 seated (chair, step 6), 2 cork out
  (FSM 3), 3 bite (FSM 4 + fish), 4 hook set (FSM 5 + fish), 5 fight (FSM 6 + fish), 6 FSM 8 + fish;
  seat, cork x/z, fish id, size. Other values log
  "No Match Other Character's State in PCStateResult()".
- **AddPCNotify** is a "Move Type" checked to be 0..2 and otherwise unused; goes to
  avatar; the second float triple is not read (A-L6-04).
- **FightingMotionTrade motions the original client sends** (callers): 6 (back to
  seated after a miss or a lost fight), 8/9 cast style by aim |a| > 0.35, double
  11 (boss / special rod) from S3 begin, 0x0D (float bob: 30% every
  15 +- 2 s) and 0x11 (cork reeled in without a bite).
- Other avatars walk at 3.191 units/s (run 5.176; base ctor @).

### 13.3 The player (WorldService + Presence)

- ZoneJoin: after the world-entry pushes (§2 row 21) the player gets AddPCNotify for every PC on
  the map, each followed by PCStateNotify (seated/fishing) or MoveNotify (walking); the others get
  the player's AddPCNotify (with the worn equipment). ZoneExit / another map server / disconnect:
  DeleteObjectNotify to the others.
- MoveReq / MoveCompleteReq (O1-BUG-3) are relayed; MoveCompleteReq sets `/player/pos` (as O1
  did); L6's handlers replace O1's position-only ones.
- The W4 answers are unchanged; what W4 sends the player is watched (`on_fishing_sent`) and the
  matching notify goes to the others: TakeChairReply 1 -> TakeChairNotify, FishingReadyNotify,
  ThrowCorkReply 1 -> ThrowCorkNotify, BiteFishNotify, FightingFinishReply 1/2 ->
  FightingFinishNotify (+ FishUpNotify), RiseChairNotify {id, seat}. StrikeFishTrade (with a
  pending bite), FightingStartTrade and FightingMotionTrade are relayed as they came.
- Offline there is one session, so these broadcasts only reach a second listener (the tests attach
  one; a networked world, L8, would attach real sessions).

### 13.4 NPC fishers (world/bots.*)

Per map, `count_per_map` bots (5, 4, 4, 4, 4, 3, 3, 3, 3, 3, 0; Tournament is L4's). When the
player first enters a map its bots are simulated for `prewarm_s` (90 s) without observers, so a few
are already fishing; the rest arrive one per `arrival_interval_s` (40 s). A bot:

1. arrives near the spawn point (AddPCNotify; avatar 1-4, level within the map's minimum, the
   worn kit of A-W3-01 with its own rod);
2. picks one of the `seat_choice` nearest free chairs that the seat gates allow, never the
   `keep_free_near_spawn` (4) chairs nearest the spawn point, never a chair within 0.5 of where the
   player is walking, and claims it in the W4 seat registry (so the player's TakeChairReq for it
   is refused like any taken seat);
3. walks there (MoveNotify, at 3.191 units/s), then TakeChairNotify, MoveCompleteNotify,
   FishingReadyNotify (the original client's order);
4. after `aim_s` casts along the chair's look direction rotated by an aim in +-0.61 rad, onto
   water: ThrowCorkNotify + FightingMotionTrade 8/9; the bite is `roll_bite` of W4 (the map's
   pool, the bot's level, bait Earthworm, the server hour) from the bot generator;
5. waits (float bob 0x0D as the client), BiteFishNotify, then after `strike_reaction_s`
   StrikeFishTrade 1 (85%) or 0; hooked: FightingStartTrade, a fight of 4 s + 0.12 s/cm
   (5..25 s), FightingFinishNotify caught (85%) or lost, FishUpNotify when the size factor is at
   least 0.95; then FishingReadyNotify (+ motion 6 after a miss or a lost fight);
6. after 3..8 casts: RiseChairNotify {id, seat}; 25% walk back to the spawn point and leave
   (DeleteObjectNotify; a new bot with a new id arrives 20..60 s later), else choose again.

The player's TakeChairReq for a chair a bot is still walking to: the bot gives it up and picks
another one (A-L6-05). A seated bot keeps its chair. Bots keep no inventory and earn nothing.

### 13.5 Client side: what the handlers keep, and what FLOtherAvatar rendering needs

`net::OtherAvatars` (the list) holds one `OtherAvatar` per object with the fields the
original virtual calls write (each with its object offset): kind, name, level
grade, seat, walk mode (stop/walk/turn/emote), fishing step
result, run flag, chair-pending, position (matrix),
target, direction, cork, the FSM index (table: 0 stand, 1 walk/turn,
2 seated, 3 cast/float, 4 bite, 5 hook set, 6 fight, 8), the last animation id and flag
(SetAnimation), fish id/size, strike flag, equipment[1..13]
Error lines are the original texts. `chair_lookup` resolves chairs. The
app (`fl_main/client_session`) registers the handlers and shows the list under `/client/others`.

What a rendering phase must add to show them (not done in L6; **done in L6c**, see the end of this section):
- the model of each kind assembled like the local avatar (R2 `avatar_model_mng`, kind = avatar
  slot - 1) with the equipment list (per slot; default hair when slot 1 is empty), and
  the name tag with level/grade
- the FLOtherAvatar FSM updates per frame: state 1 walks toward the target at 3.191 (5.176 run)
  units/s on the terrain height, stops within 0.3 (dist^2 0.09), turns to the chair
  then sits (FSM 2) while is set; state 0 turns a pending chair into the
  turn-and-sit; states 3..8 play the fishing clips by the animation ids above. The
  handler state model completes the chair turn at once (it has no frame updates);
- the rod, line and cork: the cork (y -0.2), the line from the rod tip, hidden after
  motion 0x11 or FishingReady; the fish on the line during FSM 4..6;
- the chair placement: on TakeChair/PCState the avatar matrix is the chair matrix turned by pi
  with the rod shown; RiseChair puts it back at the chair
- the FishUp notice panel (UI 0x2082131) and the boss-win UI for fish 0x5E;
- the AddPC water-tile flag (heightmap tile attribute / 100 == 4) needs the map's tile
  attributes.

**L6c (our client draws them).** `fl_objects/other_avatar.*` ports FLOtherAvatar's per-frame FSM
(states 0..8, the virtual calls of the handlers; walk 3.191 / run 5.176 units/s on the ground,
stop within 0.3, turn 9.42 rad/s to the chair, then sit; the fishing clips by animation id; the
cork landing frames), G4a's `fl_objects/fishing_visuals.*` the cork, bait, line and
CKWAVE ring per avatar (the fight line ends at the y -0.2 cast point),
`fl_main/other_avatars_view.*` the objects with their R2 models and equipment (created on
AddPCNotify, removed on DeleteObjectNotify, the FishUp text into FlCFishRelayPannel), and
`fl_main/name_tag.*` the "Name [level]" tag with the grade emblem over every avatar (the local
one too). The handlers notify the objects through `OtherAvatars::on_event`. Checked by
`ctest -R l6c` (unit FSM + the `l6c_bots` scenario against `RE/oracle/oracle_bots.png`).
Assumptions A-L6C-01..11.

## 14. Tournaments against bots (phase L4)

Full rules: `docs/tournament_rules.md`. Code: `world/tournament.*` (+ `BotDirector::enlist` /
`dismiss` / the catch listener in `world/bots.*`), client `fl_network/handlers/tmt_handlers.*`.
Numbers: `data/world_rules.json` "tournament". Assumptions: A-L4-01..10. Checked by `ctest -L world`
(`world.tournament_logic`, `world.tournament_real`, `world.tournament_player_room`), the scenario
`l4_tournament` and the original client (`docs/oracle.md` §8).

- TMT* requests are answered on the tournament maps (`maps`, default [10]); elsewhere the list is
  empty and create/join are refused (0 / 7).
- Entering a tournament map: after the world-entry pushes and the AddPC/presence messages, the hosted
  room is announced with TMTCreateNotify (first visit creates it with 3 bot members).
- Join: TMTJoinReply then TMTUsersNotify (the whole member list, the joiner included).
- Start: UpdateGoldNotify (entry fee) then TMTStartNotify; a player-started room sends TMTStartReply
  {1} first. The hosted room starts 5 s after everybody is ready.
- A counted catch: FightingFinishReply and its gold/exp/level messages first, then TMTRankNotify
  {name, length (best or total), count}, queued and sent at the end of the world frame. Bot catches
  give TMTRankNotify too.
- End (minutes x `seconds_per_minute`): TMTFinishNotify {(rank, name, prize)} then UpdateGoldNotify
  with the prize; the profile keeps `tournaments` per character.
- The level-limit i16 of TMTJoinReply / TMTReviewReply is the panel index (level / 10 - 1, -1 = no
  limit; the client turns -1 into 9). The room size byte is the count (2..20).
