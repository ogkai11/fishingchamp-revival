# Aquarium: the server rules the world must implement (L1b spec, from L1a)

Phase L1a ported the client half of the aquarium (state 5): the fish behaviour
(`fl_objects/aqua/`, headless), the twelve Aqua* handlers and the request senders
(`fl_network/handlers/aqua_handlers.*`, state in `aqua_state.h`) and the fish list of the scene
load (`fl_main/procs/aquarium_scene.*`). This file is the contract for the world side (L1b): every
request the client sends, the reply it expects, every status code, and what the player sees for
it. It is inferred from the handlers, the senders, their
UI callers and the data tables. Rules the client
does not reveal are marked **[choice]**; L1b records them in `docs/assumptions.md` as A-L1-xx.

**Status (L1b):** every request below is implemented by `world/aquarium.*`; the rules the world
chose are in `docs/server_rules.md` §10 and A-L1B-01..12. Where the original client (oracle runs
`oracle/runs/l1b_run1`, `l1b_run2`) or the code showed more than this spec, the notes marked
**L1b** below correct it.

Message boxes are `FL2DUI::Broadcast(0x2089000, 2, id, 0)`: the text is GAMEINMESSAGE row `id`
(cp949 table in Interface.IGD, English in the shipped file). "log" means the client only writes
the line to Log.txt (nothing on screen).

## 1. Data the rules use

### 1.1 Tank items (ITEM.FOB category 14) and their scene files

The tank of an aquarium is an item; its ITEM.FOB model string (ITEM) names the AQU
scene in Aquarium.IGD (callers pass it to the scene load).

| item key | name | AQU scene | v4c | v50 | v54 | v58 | v5c | v70 (price) | v74 |
|---|---|---|---|---|---|---|---|---|---|
| 0x0E0009 | Basic Tank  | AQ_ST01.AQU   | 120 | 64 | 30 | 20 | 300 | 0 | 0 |
| 0x0E000A | Waterweed 1 | AQ_A01_01.AQU | 40 | 20 | 10 | 10 | 100 | 3000 | 900 |
| 0x0E000B | Waterweed 2 | AQ_A01_02.AQU | 80 | 42 | 20 | 10 | 200 | 6000 | 1800 |
| 0x0E000C | Waterweed 3 | AQ_A01_03.AQU | 120 | 64 | 30 | 10 | 300 | 9000 | 2700 |
| 0x0E000D | Waterweed 4 | AQ_A01_04.AQU | 160 | 86 | 40 | 10 | 400 | 12000 | 3600 |
| 0x0E000E | Waterweed 5 | AQ_A01_05.AQU | 200 | 108 | 55 | 10 | 500 | 15000 | 4500 |
| 0x0E000F | Waterweed 6 | AQ_A02_01.AQU | 280 | 152 | 75 | 10 | 700 | 30000 | 9000 |
| 0x0E0010 | Waterweed 7 | AQ_A02_02.AQU | 360 | 196 | 90 | 10 | 900 | 60000 | 18000 |
| 0x0E0011 | Waterweed 8 | AQ_A02_03.AQU | 440 | 240 | 105 | 10 | 1100 | 90000 | 27000 |
| 0x0E0012 | Waterweed 9 | AQ_A02_04.AQU | 520 | 284 | 110 | 20 | 1300 | 150000 | 45000 |
| 0x0E0013 | Waterweed10 | AQ_A02_05.AQU | 600 | 328 | 170 | 20 | 1500 | 300000 | 90000 |
| 0x0E0014 | Waterweed11 | AQ_A03_01.AQU | 1800 | 700 | 300 | 20 | 2500 | 600000 | 180000 |

(`fc_dump fob ITEM`, fields named after their disk offsets in `fl_data/item_manager.h`.)
Proven uses: "stat b" is the largest fish length (cm) shown in exhibit mode
(UI); v70 is the buy price column of every item [I: prices R01 §2.4]. The other
stats are not read by the aquarium code we traced [I: fish count / water capacity].

AQUASHOP.FOB (11 records, map index ignored) sells Waterweed 1..11 (keys 0x0E000A..0x0E0014),
category 1 slots 0..10. The Basic Tank is never sold: it is the starter tank **[choice: every new
character owns one Basic Tank]**.

### 1.2 Feed items (ITEM.FOB category 16)

AquaFeedReq always names three of them (immediates): 0x100001 "Herbi. 1" (v70 5),
0x100004 "Carni. 1" (v70 5), 0x100007 "Complex f.1" (v70 10). Their siblings 0x100002/3/5/6/8/9
exist in ITEM.FOB but the client never sends them.

### 1.3 The aquarium fish bag (container 10)

Fish moved to the aquarium are FishListNotify records with category 10
slot 0..49, bag size = InvenSizeNotify byte 8 ("aquabag", clamped to 50). Each fish has
seven aquarium values next to the bag in the player info

| value | wire (AquaStatusReply record) | client use |
|---|---|---|
| freshness | f18 (f32) | <= 0: the fish is shown dead, belly up at the water line |
| f1c | f1c (f32) | UI only [I] |
| u20 | u20 (u32) | UI only [I] |
| food | f24 (f32); AquaFeedReply entries | UI only; no fish code reads it |
| u28, u29 | u8, u8 | UI only [I] |
| u2c | u32 | UI only [I] |

The fish behaviour does not react to food: feeding works through these numbers. The world decides
freshness; the client renders a fish with freshness <= 0 as dead the next time the scene loads.

## 2. Session flow

Entering the aquarium ("Aquarium" button):

* **From character select (state 4)**: the client sets return state 5 and sends
  CharSelectReq. The world answers **CharSelectReply 1 first** (with return state 5 it
  goes to state 5 without ZoneJoinReq; W2 implements this), **then AquaListNotify**: its handler
  sees return state 5, clears it, and if the character has no selected aquarium
  (CharSlot) sends AquaSelectReq for list entry 0. CharSelectReply 3 (already
  selected) does the same itself and needs the list to be there already. Sending
  AquaListNotify before CharSelectReply makes CharSelectReply 1 join a zone instead.
* **From the game (state 7)**: the client sends ZoneExitReq, AquaSelectReq for entry 0
  when, and switches to state 5. The aquarium list must already be known
  **[choice: send AquaListNotify with the world-entry pushes and again after AquaAddNotify]**.
* Every 10 minutes while the aquarium main page is open (UI state 6, not in exhibit
  mode) the client sends AquaStatusReq for the selected aquarium.

## 3. Requests and replies

`key` is the first dword of a list entry: for the player's own aquariums the id from
AquaListNotify; for rankings/favourites the record's second dword (wire field "owner").

### 3.1 AquaListNotify 0x160 (push)

`u8 char_slot, u32 count, count x {u32 id, i32 tank_item, u8 kind, str8 name, f32 water}`
(deser). Handler: rebuilds the player's aquarium list: tanks with
`tank_item == 0x0E0009` first, then the others, in record order; `water` is stored as the entry's
water value. Rules: one record per aquarium the character owns **[choice: id = a stable
aquarium number, kind = 0]**; water = the pollution value the UI shows (0 after a water change).

### 3.2 AquaAddNotify 0x161 (push)

`u32 id, i32 tank_item, str8 name`. Handler: appends the aquarium, box 0x4F
"Purchase completed.", clears the waiting flag. Rule: send it after buying a Waterweed tank from
AQUASHOP (ItemBuyReq on the aquarium shop) instead of putting the tank into a bag **[choice]**.
**L1b:** the shop's buy sends ItemBuyReq {AQUASHOP record, 1, name}: the third
field is the aquarium name typed in the shop (1..10 bytes, checked against the player's own
aquarium names: boxes 6/7), pushed.

### 3.3 AquaSelectReq 0x162 -> AquaSelectReply 0x163

Request `u32 key` (the client stores the list index in CharSlot first and does not
send when it is unchanged). Reply `u8 status, u32, f32, u32 recommend_count`; the
handler reads only status and the last field:

| status | client |
|---|---|
| 0 | log "FAIELD - AQUA_SELECT_REPLY" |
| 1 | log "<name>, SelectAquaOK!!(AQUA_SELECT_REPLY)"; recommend_count -> UI and the entry; 0xFFFFFFFF logs "AquaSelectReply - nRecommend Fail" |

Rule: 1 when the key is one of the character's aquariums, else 0. The waiting flag is not cleared.

### 3.4 AquaStatusReq 0x166 -> AquaStatusReply 0x167

Request `u32 key`. Reply (layout_overrides 0x167, deser):
`u8 status`; when 1: `u32 count, count x FishListNotify record (44 bytes), f32 water`.
Handler (clears waiting):

| status | client |
|---|---|
| 0 | log "Reply Fail - AquaStatusReply::FAILED" |
| 1 | water -> selected entry; every record -> aquarium bag slot `slot` (fish id, length, value, catch time, date "YYYY/MM/DD") and the seven values; UI refresh |
| 2 | log "Reply Fail - AquaStatusReply::INVALIDKEY" |

Rules: 1 with every fish of that aquarium (category 10 records, slot = bag slot) and its current
values; 2 for a key the character does not own. **[choice]** freshness and water age with real
time (e.g. freshness -1 per day without food, water +1 per day); a fish whose freshness reaches 0
stays in the bag and is shown dead.

### 3.5 AquaFeedReq 0x16A -> AquaFeedReply 0x16B

Request `{i32 0x100001, u32 n1, i32 0x100004, u32 n2, i32 0x100007, u32 n3, u32 key}`
n1..n3 = the three feed amounts of the feed page, UI; sent by the OK of the feed
box, which sets the waiting flag. Reply `u8 status, u32 count, count x {u8 slot, f32
food}`. Handler (clears waiting):

| status | client |
|---|---|
| 0 | log "Reply Fail - AquaFeedReply:: FAILED" |
| 1 | every entry: food value of bag slot `slot`; refresh (+ page when not on page 6); box 0x69 "The fish have received food." |
| 2 | log "Reply Fail - AquaFeedReply::INVALIDKEY" |
| 3 | box 0x0A "Insufficient ping." |
| 4 | log "Reply Fail - AquaFeedReply::INVALIDFEED" |

Rules: cost = n1 x 5 + n2 x 5 + n3 x 10 ping (feed prices v70) **[choice: the feed is bought, not
taken from the bag]**, then UpdateGoldNotify; 3 when the gold is short; 4 when all amounts are 0;
1 with one entry per living fish and its new food value **[choice: food += amount of the matching
diet, freshness restored]**.

### 3.6 AquaReplaceWaterReq 0x16C -> AquaReplaceWaterReply 0x16D

Request `u32 key` (OK of box 0x67 "1000 ping required to change aquarium water.
Continue?", sets waiting). Reply `u8 status`. Handler (clears
waiting):

| status | client |
|---|---|
| 0 | log "Reply Fail - AquaReplaceWaterReply::FAILED" |
| 1 | selected entry's water = 0; refresh (+ page when not on page 2); box 0x68 "The water has been purified." |
| 2 | log "Reply Fail - AquaReplaceWaterReply::INVALIDKEY" |

Rules: 1000 ping (the box text) then UpdateGoldNotify; there is no "insufficient ping" status
here, so **[choice]** answer 0 when the gold is short.

### 3.7 AquaUpgradeReq 0x16E -> AquaUpgradeReply 0x16F

Request `u32 key` of list entry `index` the upgrade button of the aquarium shop,
Reply `u8 status`. Handler (clears waiting):

| status | client |
|---|---|
| 0 | log "Reply Fail - AQUA_UP_FAILED" |
| 1 | log "AQUA_UP_SUCCESS"; panel refresh; box 0x61 "Upgrade complete." |
| 2 | log "Reply Fail - AQUA_UP_BAD_AQUAID" |
| 3 | box 0x0A "Insufficient ping." |
| 4 | log "Reply Fail - AQUA_UP_PAYMENT_FAIL" |
| 5 | log "Reply Fail - AQUA_UP_LIMIT" |
| 6 | log "Reply Fail - AQUA_UP_INVALID_AQUA" |

Rules **[choice]**: the tank moves to the next item of §1.1 (Basic Tank -> Waterweed 1 -> ... ->
Waterweed11) for the next item's price v70; **L1b:** the original shop shows a Waterweed 1 as
"Reef 1/11" of the "Seaweed theme" next to an "UPgrade" machine, so the chain is Waterweed 1..11
only and the Basic Tank answers 6 (A-L1B-03); 5 at Waterweed11; 2 for an unknown key; 3 when short of
ping; then AquaListNotify (new tank_item) and UpdateGoldNotify.

### 3.8 AquaRankingListReq 0x170 -> AquaRankingListReply 0x171

The client never sends the request (has no caller). The reply (layout_overrides 0x171):
three fixed lists without counts, 5 + 5 + 12 records `{u32, u32 key, i32 a, i32 b, str8 name,
str8 owner, i32 score}`, then `i8 current`. Handler fills the ranking list (UI):
list 1 (5, shown with a), list 2 (5, shown with b), list 3 = a ring of 12 read newest first from
`current - 1` backwards. Rule **[choice]**: push it when the aquarium opens: list 1 = this week's
most recommended, list 2 = all-time most recommended, list 3 = the latest registered aquariums.

### 3.9 AquaViewReq 0x172 -> AquaViewReply 0x173

Request `u32 key, str8, str8` (with both strings empty from the ranking and favourite
lists; sends key 0 and its string argument [I: visit by owner name, caller]). Reply `u8 status, u32 key, i32
tank_item, u32 recommend_count, u32 count, count x {u32 fish_id, f32 length, f32 freshness}`
Handler (clears waiting):

| status | client |
|---|---|
| 0 | log "Reply Fail - AquaViewReply::FAILED" |
| 1 | when UI: viewed key, tank item, recommend count stored; the visited aquarium is shown; the player's aquarium bag and values are cleared and replaced by the records (slots 0..n-1, bag size 40) |
| 2, 3 | box 0x62 "Aquarium can not be found.  Please check and try again." |

Rules: 1 for any existing aquarium (also other players'); 2 for an unknown key or name. The
client overwrites its own bag, so after a visit the world must resend the player's own fish
(FishListNotify / AquaStatusReply) when the player returns to their aquarium **[choice]**.

### 3.10 AquaRecommendReq 0x174 -> AquaRecommendReply 0x175

Request `u32 key` of the visited aquarium (OK of box 0x65). Reply `u8 status`, handler
(clears waiting): 0 log "...::FAILED", 1 panel refresh, 2 log
"...::INVALIDKEY", 3 log "...::ALREADYRECOMMEND". Rules **[choice]**: one recommendation per
character per aquarium per day; recommending your own aquarium = 0.

### 3.11 AquaRegistFavoriteReq 0x176 -> AquaRegistFavoriteReply 0x177, FavoriteAquaListNotify 0x178

Request `u32 op, u32 key`: op 1 adds the visited aquarium (box 0x63, UI
= 100); op 0 deletes, one request per ticked favourite (counts the requests).
Reply `u8 status`, handler

| status | client |
|---|---|
| 0 | log "Reply Fail - AquaRegistFavoriteReply::FAILED" (waiting stays set) |
| 1 | panel refresh, waiting and cleared. Otherwise - 1; at 0 the favourites panel refreshes |
| 2, 3 | log "...::INVALIDKEY" (waiting stays set) |
| 4 | log "...::INVALIDNUMBER" (waiting stays set) |

FavoriteAquaListNotify `u32 count, {u32, u32 key, i32 a, i32 b, str8 name, str8 owner, i32
score}` replaces the favourites list. Rules **[choice]**: at most 10
favourites (4 when full); 2 for an unknown key; send FavoriteAquaListNotify after every change.
Because the client only clears its waiting flag on status 1, every refusal leaves the aquarium UI
waiting: prefer status 1 or a refusal the UI can recover from.

## 4. What L1b has to build (checklist)

1. World state per character: owned aquariums (key, tank item, name, water, recommend counts),
   the category-10 fish with the seven values, favourites, recommendations.
2. Pushes: AquaListNotify (world entry, after a purchase/upgrade), AquaAddNotify (tank bought),
   FavoriteAquaListNotify, AquaRankingListReply.
3. The ten request handlers of §3 with the statuses above; gold changes followed by
   UpdateGoldNotify.
4. Moving fish into the aquarium. **L1b (traced, and seen from the real client):** ItemMoveReq
   {10, free aquarium slot, 3, keep-net slot} exhibits ("Put into
   aquarium"), {3, free keep-net slot, 10, aquarium slot} takes a living fish back
   ItemMoveReply moves the fish of the 2nd place into the 1st.
   The aquarium screen refuses fish longer than the tank's ITEM v54 itself (A-L1B-12).
5. Wire the CharSelectReply status 3 call to `send_aqua_select` in the W2 handler, and
   the scene load (`aquarium_fish_list` + `load_aquarium_tank` with the tank item's AQU) in
   AquariumProc.
