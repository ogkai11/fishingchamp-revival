# Cash shop, item use, lucky box, renames and character unlocks (phase L5)

The original game sold "cash" items for real money: a billing balance charged on the publisher's
web site. **The rewrite has no real money.** Offline, cash is a free local number per account
(`data/world_rules.json` → `cash_shop`): every account starts with `start_balance` (50,000), and
each CashChargeInfoReq (the "charge" button) adds `charge_amount` (10,000) for free. Nothing is
bought, nothing leaves the PC, no browser is opened. Everything else - what the shop sells, the
prices, the quantities, the rental days, what each item does - comes from the original client
and its tables.

| File | What |
|---|---|
| `world/cash_rules.*` | the rule numbers (`CashRules`, parsed from `cash_shop`) and the saved state (`CashAccount` = the account's cash + unlocked avatars, `CharacterEffects` = a character's timed effects) |
| `world/cash_shop.*` | pure rules: the cash-shop purchase, where an item goes, character unlocks, the lucky-box draw |
| `world/item_use.*` | pure rules: item use by kind, effect and rental expiry |
| `world/cash_service.*` | the service: answers the requests with the original replies (like `world/fishing.*`) |
| `world/world_cash.cpp` | wires it into `WorldService` (host callbacks, request registration) |
| `fl_network/handlers/cash_handlers.*` | the 16 client handlers and the request senders (with the client's own checks) |
| `tests/world/test_cash_shop.cpp` | the acceptance tests (`ctest -L world`, real tables) |

Assumptions: A-L5-01..09 (`docs/assumptions.md`). Every number of ours is in `cash_shop`.

## 1. Messages

| Dir | Message | World rule | Client handler (port) |
|---|---|---|---|
| C→S | 0x250 CashRefreshReq `{}` (sets) | in a zone: `{1, cash}` | |
| S→C | 0x251 CashRefreshReply `{status, cash}` | | box 0xE3 off; 1 → cash |
| C→S | 0x252 CashItemBuyReq `{key, column}` | §2 | |
| S→C | 0x253 CashItemBuyReply `{status, cash, container, slot, uid, key, count, expiry, 4 stats, durability}` | 1 ok, 7 no cash, 0x11 bag full, 0 not sold | 1 → bag 1/2/4 record + box 0xDF; 7 → box 0x0B; 0x11 → box 0x0C; containers 5/6/7 → log "Cash Buy Item Fail! Inven- %d" |
| C→S | 0x254 CashChargeInfoReq `{}` | **offline:** + `charge_amount` free cash | |
| S→C | 0x255 CashChargeInfoReply `{text}` | `"offline:free-cash+N"` | kept once; the original opened the URL - our hook `open_charge_page` never opens anything |
| C→S | 0x256 CashRefreshGameClientReq `{}` (limiter 9) | after GS login: `{1, cash}` | |
| S→C | 0x257 CashRefreshGameClientReply `{status, cash}` | | 0 → box 0x101; 1 → cash + FlCCharKinyoFrame 0x2082604 shown |
| C→S | 0x258 CashItemBuyGameClientReq `{key, avatar, name}` (limiter 10) | §5 | |
| S→C | 0x259 CashItemBuyGameClientReply `{status, billing, cash}` | | {1,1} frame closed + cash; {1,7} box 0x0B; {2} box 7; {3} box 6 |
| C→S | 0x139 ItemUseReq `{ITEM key, container, slot}` | §3 | |
| S→C | 0x13A ItemUseReply `{1, kind, value, value2}` | | §3 |
| S→C | 0x13C UsedItemNotify | **always** after an ItemUseReq (A-L5-03) | (W4): new count; clears the use locks |
| S→C | 0x143 ExpiredFunctionNotify `{kind, value}` | an effect ended | 1..4 stat = value; 5/6/9 flag + icon off |
| S→C | 0x147 ExpiredItemNotify `[{key, expiry}]` | rentals expired | the expired-items window 0x2082550 |
| S→C | 0x148 FunctionListNotify `[{kind, expiry}]` | world entry: running kinds 5/6/9 | flags + icons |
| C→S | 0x273 LuckyBoxUsedStartReq `{token, key, 4, slot}` | §4 | |
| S→C | 0x274 LuckyBoxUsedStartReply `{status, value}` | 1, 2 bad item, 3 bad bag, 4 no room | 1 → panel, UI 0x2082158, "event box_01"; 4 → GAMEIN 0x81 + use lock off |
| C→S | 0x276 LuckyBoxUsedFinishReq `{value ^ token}` | must match | |
| S→C | 0x277 LuckyBoxUsedFinishReply `{1/2, container, slot, uid, key, count, expiry, stats, durability}` | the prize | box slot emptied, prize into bag 1/2/4, "%s%s" line (name + STRINGDATA 0x5D), "event box_02" |
| S→C | 0x275 / 0x278 LuckyBoxUsedStart/FinishNotify | (other players: none offline) | |
| C→S | 0x269 CharNameCheckReq `{name}` (limiter 7) | 1 free, 2 taken, 3 invalid | |
| S→C | 0x26A CharNameCheckReply `{status}` | | (resets slot 0x26A, A-W1-06) |
| C→S | 0x26B CharChangeNameReq `{4, slot, name}` (limiter 8) | §6 | |
| S→C | 0x26C CharChangeNameReply `{status, name}` | 1, 2 used, 3 invalid, 4 bad item, 0 failed | 1 → slot + avatar name, box 0xFE |
| S→C | 0x13B ItemUseNotify `{object, kind, ?}` | (other players: none offline) | their motion |

The wire layouts are W1's (`data/protocol/layout_overrides.json`): ItemUseReply and
CashItemBuyReply carry their tail only for status 1, CashItemBuyGameClientReply its cash only
for billing 1, LuckyBoxUsedFinishReply its tail for any status != 0.

## 2. Buying (CashItemBuyReq)

- **Which shop.** `<ZONE>CASHSHOP.FOB` of the character's avatar (zone = avatar − 1, like the NPC
  shop; A-L5-02). The request names the ITEM key and the **grid column** (the buy
  dialog's, its option among the row's columns): the record with that key and
  column is the offer. The 7-day and 30-day offers of one item are columns 0 and 1.
- **Price, quantity, days** (record fields, getters): price =
  (the number the dialog compares with the cash), (1, 20, 50,
  100), rental (7, 30; 0 = permanent).
- **Where it goes: the item's home bag 1, 2 or 4** - never container 7. The client's
  CashItemBuyReply handler adds the record only for containers 1/2/4 and logs an error for 5/6/7.
  Container 7 is FlCMouseItem (UI 0x2080011, "마우스아이템", Common.mpd): the item held on the mouse
  cursor (A-L5-01, corrects A-W3-04). Food and cash items (ITEM categories 17, 20+) therefore
  live in bag 4, the consumables window that uses them.
- **Rentals.** A bought item keeps its expiry `now + days × 86400` in item record [2] (wire
  calls localtime on it). When it passes, the world removes the item and sends
  ExpiredItemNotify + RemoveItemListNotify (bags, quick slots) or UsedItemNotify (worn
  equipment) (A-L5-08).
- **Stacks.** Stackable items (ITEM > 1) stack up to `items.stack_max` like the NPC shop;
  rentals never stack.
- **Refusals.** 7 not enough cash (box 0x0B), 0x11 no room (box 0x0C), 0 anything else (not in
  this avatar's file, wrong column, an item of another avatar: silent).
- **Cash balance.** The account's `cash.balance` (profile.json). UpdateGoldNotify's second field,
  ItemSellReply's and SellAllFishReply's cash field all carry it (they set).

## 3. Item use (ItemUseReq)

The bag-4 window sends `ItemUseReq(key, 4, slot)` on a right click, a quick slot
`(key, 6, slot)`. The first field is the **ITEM key** looks it up with
not a uid as the catalog named it. The client checks first: HP item
during the 10 s cooldown → GAMEIN 0xFA, HP full → 0xFC; ExpPower/PingPower/Shoestring while its
icon runs → 0xFD; Scan off the fishing seat → 0xE2.

| ITEM (use kind) | Kind | World | Client |
|---|---|---|---|
| Filet Burger, Fish Taco, Sushi, Fish and Chips 110001..4 (0) | 1..4 | stat + 5 / 10 / 100 / 15 for 600 s (A-L5-04); value = new stat, value2 = 600 | stat = value; motion 0x13..0x16; GAMEIN 0xE8..0xEB; sound 7..10; a 100-step bar of value2 × 0.01 s |
| ExpPower 110014 (5) | 5 | +20% exp until the item's rental expiry (else 7 days); value = expiry | icon 0, GAMEIN 0xF8 |
| PingPower 110015 (5) | 6 | +20% fish price; value = expiry | icon 1, GAMEIN 0xF9 |
| 14 HP items 110005..110012 (4) | 7 | HP + amount (the description's "recovers N HP"), 10 s cooldown; value = amount | text by amount (0xEC..0xF6); on the seat adds, off it SETS hp = value → the world sends UpdateAbilityNotify with the true HP |
| Scan 110013 (6) | 8 | only on a fishing seat | scan panel 0x2082155, GAMEIN 0xF7 |
| Shoestring 110016 (7) | 9 | like ExpPower | icon 2, GAMEIN 0x100 |

One unit is used; the reply is followed by UsedItemNotify with the new count (status 1 = slot
cleared). A refused use answers ItemUseReply {0} (1 byte, ignored) **and** UsedItemNotify with
the unchanged record: that notify is what clears the client's use locks (bag-4 window
quick slots tail), so without it the window would stay locked
(A-L5-03).

**+20% exp (W4).** ExpPower turns on `FishingService::set_exp_bonus`; a catch then credits
`fish_catch_exp(..., bonus=true)` = base + ftol(base × 0.2f), exactly the number the client
prints with set. **+20% fish price (W3/O1).** A keep-net fish's stored value is O1's
price without the flag (A-O1-06); with PingPower it sells for value + ftol(value × 0.2f),
which is exactly with set (`fish_sell_price(..., true)`, checked by
`world.item_use_exp_bonus_fishing`).

**HP (A-L5-04).** HP drains on the client during a fight; FightingFinishReq reports it s4,
the world now keeps it, so the world's "HP full" agrees with the client's.

**End of an effect.** Stat foods: the stat goes back, ExpiredFunctionNotify {kind, stat}. Kinds
5/6/9: ExpiredFunctionNotify {kind, expiry} (flag + icon off). Checked once per world second
while in a zone; effects that ended while offline are dropped silently at the next zone join
(the entry pushes carry the truth). World entry sends FunctionListNotify with the running 5/6/9.

## 4. Lucky box

A Lucky Box (110019 ping / 11001A cash, use kinds 0x11/0x12) right-clicked in bag 4: refused while
sitting (GAMEIN 0x42); else the panel keeps `token = rand() % 10000` and the slot and sends
LuckyBoxUsedStartReq {token, key, 4, slot}. The world checks the box (2 / 3), draws the prize from
`cash_shop.lucky_box` (weights; A-L5-07), checks room for it (the box's own slot counts as free
when it is the last box; 4 = "Insufficient space in inventory.") and replies {1, value}. When
the panel's bar is full the client sends LuckyBoxUsedFinishReq {value ^ token}; a wrong proof is
refused (status 0). Otherwise: UsedItemNotify (the box; it also frees the use lock), then
LuckyBoxUsedFinishReply {1, or 2 for a rare prize, the prize record}.

## 5. Character unlocks (Kinyo, Sena)

The shipped create screen offers avatars 1 and 2 (A-G2-01). Avatar 3 was a cash unlock: the
create-choice OK with index 2 sends CashRefreshGameClientReq and shows "Please wait."
the reply opens FlCCharKinyoFrame 0x2082604 with the cash; its OK (control 6)
sends **CashItemBuyGameClientReq {0x140001 "Kinyo", 3, the typed name}** - the cash item *is* the
character. Offline (A-L5-06):

- `cash_shop.character_unlocks`: avatar 3 ← item 140001 for 7,700 cash (the price the frame prints,
  A-LUI-01); avatar 4 (Sena) ← no item exists in ITEM.FOB, so any key, 7,700 cash (an
  offline extension).
- A plain CharCreateReq for a locked avatar is refused with status 0 ("Invalid character
  name.").
- CashItemBuyGameClientReq: the name is checked like CharCreate ({3} invalid, {2} taken; a taken
  slot {0}); the price is charged once per account (`cash.unlocked_avatars`), then
  {1, 1, cash}, CharCreateReply {1}, CharCreateNotify, UpdateAbilityNotify, ItemListNotify - the
  same as a normal create. Not enough cash: {1, 7}.

## 6. Rename

A Renamer (110017, use kind 8; KINYO/SENA cash shops) right-clicked in bag 4 opens the rename
window (UI 0x2083802; panel slot). "Check" sends CharNameCheckReq (1 free,
2 taken, 3 invalid); OK sends CharChangeNameReq {4, slot, name}. The world checks the item
(use kind 8, else 4), the name (2..12 bytes, letters/digits or cp949; unique, case-insensitive:
3 / 2), renames, uses the Renamer (UsedItemNotify) and replies {1, name}; the client renames the
slot and the avatar and shows GAMEIN 0xFE.

## 7. Saved state (profile.json)

`"cash": {"balance", "unlocked_avatars"}` per account (an older save gets `start_balance` once);
`characters[].effects: {"list": [{kind, expires, amount}], "hp_item_ready"}`; rental expiries in
each item's `param_c`. Checked by `world.kinyo_unlock_lucky_box_rename` (a second world on the
same file: cash, unlock, new name, ExpPower restored through FunctionListNotify).

## 8. UI work remaining (later G phases)

**Done in LUI (`docs/lui.md`):** the create screen's Kinyo/Sena unlock with its charge button, the
in-game cash shop with its buy dialog (whose charge button the shipped client disables
in game there is no way to charge), the bag-4 right press (item use, Renamer, lucky box), the lucky
box gauge, the rename window, the stat-food bars and the special-item icons. Still open: the
cash shop's 3D body / try-on, the scan panel, the expired-items window, the quick-slot item use
UI (`use_item` of the HUD context) and the item motions / event box models. The notes below are
the original plan.

- **G2 follow-up - create screen (Kinyo/Sena).** In FlCCharacterCreateChoice
  (`fl_2dui/panels/common_panels.cpp`, port) give the Kinyo and Sena slot buttons
  (the ids 4 and 8 that only play a sound today, A-G2-01) a case like Cory/Cindy's `pick(0/1)`:
  `pick(2)` / `pick(3)`, preview and "Ready" pictures. Case 0x19 (OK) already has the
  original branch for index 2 but only shows "Please wait."; make it (and index 3, an offline
  extension) call a new `ui::FrontGame` hook implemented in `fl_main/front_screens` with
  `net::send_cash_refresh_game_client(net, g, app)` (it shows the box itself). On CashRefreshGameClientReply 1 the handler broadcasts
  `0x2082604` mode 2: show FlCCharKinyoFrame (CharCreate.mpd) with the cash
  `g.player.info.second_currency`, a name edit, OK (control 6), close (7) and charge (8). OK →
  `net::send_kinyo_buy(net, g, app, name, avatar)` with avatar 3 (key 0x140001) or 4; close →
  hide 0x2082604; charge → `net::send_cash_charge_info(net)` then `send_cash_refresh_game_client`
  to show the new balance. The reply handler hides the frame and the character appears through
  CharCreateNotify (box "Character created."). Show Kinyo/Sena as purchasable only while
  `w.profile().cash.unlocked(avatar)` is false (an unlocked avatar creates with a plain
  CharCreateReq after its character was deleted).
- **G5/G6u - in-game cash shop window** (FLCCashShop, GameInUI): 5 tabs × 30 rows × 5 columns from
  `data::CashShop::slots` of the avatar's zone; open → `send_cash_refresh`; a cell → buy dialog
  (price, days, quantity; GAMEIN 0xDE "Would you like to purchase") →
  `send_cash_item_buy(key, column)`; names from ITEM.FOB (A-A2-04).
- **G5 - bag-4 window right click:** use kind 8 → `open_rename_window` (+ the window: name edit,
  check → `send_char_name_check`, OK → `send_char_change_name`); use kinds 0x11/0x12 →
  `send_lucky_box_start(token = orig::rand() % 10000, key, slot)` + the lucky panel 0x2082158
  whose bar calls `send_lucky_box_finish` when it reaches 100
  anything else → `send_item_use(key, 4, slot)`. Quick slots: `send_item_use(key, 6, slot)`.
- **G6u - HUD:** FLCSpecialItemFrame (0x2082153, `g.cash.special`: icons + expiry tooltip
  "MM/DD HH:MM"), the stat-food bars (0x2082144, `g.cash.stat_bars`, advance with
  `StatBar::step_s`), the scan panel (0x2082155), the expired-items window (0x2082550,
  `g.cash.expired_items`), the item motions (`ClientApp::avatar_motion` 0x13..0x16, 0x28..0x2A)
  and the event box models (`lucky_box_animation`: "event box_01.i3d" / "event box_02.i3d").
