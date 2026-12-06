# The world-side windows (phase LUI)

The client screens of the three world-side features whose rules and handlers already existed:
quests (L2), bait collection and cooking (L3), and the cash shop with item use, the lucky box,
the Renamer and the Kinyo/Sena unlock (L5). Everything here is UI and main-game wiring; the
decisions stay in the ported handlers (`fl_network/handlers/{quest,cook,cash}_handlers.*`) and
the world (`world/`). Addresses are VAs in FishingChamp.exe. Assumptions: A-LUI-01..22 in
`docs/assumptions.md`.

## 1. What is on screen

| Window | Class (tag) | Original | File |
|---|---|---|---|
| Offered quests | FLCQuestList (0x2083500), Quest.mpd | ctor, OnInit, draw ("LV.%d" + EM_GRADE emblem), close, cells, row click | `fl_2dui/panels/quest_panels.*` |
| One quest | FLCQuestFrame (0x2083501) | OnInit, OnShow (buttons by mode), buttons, reward icons, time out | same |
| Speech box, portrait | FLCQuestBox (0x2073501), FLCPelikan (0x2013503) | (the bulb blinks every 0.5 s) | same |
| Bait gauge | FLCBaitCollectionFrame (0x2012142), GameInUI.mpd | | `fl_2dui/panels/cook_panels.*` |
| Cooking gauge | FLCCookingFrame (0x2082143) | (the gauge itself: L3's `net::CookingGauge`) | same |
| Reward pop-up | FLCTemporaryInven_Frame (0x2082104) | (take 2 / discard 3), show | same |
| "Start cooking?" / "Purchase?" | FlCErrMsgBoxTwo_Common (0x2089100) texts 0xC7 / 0xDE | | same (`LuiConfirmBox` over G5UI's box) |
| Cash shop | FlCCashShopMenu (0x2082701), FlCCashShop_Frame (0x2082702), cashShop.mpd | | `fl_2dui/panels/cash_panels.*` |
| Offer info / buy dialog | FlCCashShopItemInfo (0x2082705), FlCCashShopItemBuy (0x2082706) | | same |
| Lucky box gauge | FLCLuckyBoxFrame (0x2082158) | | same |
| Rename window | FlCChangeNameFrame (0x2083802), GameInUIPopUp.mpd (common popup 6) | show | same |
| Stat-food bars, effect icons | FLCBuffCookingFrame (0x2082144), FLCSpecialItemFrame (0x2082153) | | same |
| Kinyo/Sena purchase | FlCCharKinyoFrame (0x2082604), CharCreate.mpd | (price 0x1E14) | same |

Main game (`fl_main/procs/main_game_lui.*`, hooks in `main_game_proc.cpp`):

- **Hover** (head after the chair test): bait spot (FLApp, cursor 2),
  cooking tile (cursor 4), quest NPC (6), repair NPC (8).
- **Click** (NPC branches): squared distance < 16 -> the quest NPC talks
  list, panel or GAMEIN 0xDA, the repair NPC opens 0x2083801 with a rod; farther -> walk there.
  tail sets when the click went through over the bait spot.
- **S0** and inside the bait spot's world box -> CollectBaitStartReq(rand()),
  or GAMEIN 0x1C while a reward waits. **S1 stop** in a cooking area after a
  cooking-tile click -> the keep-net panel 0x2082107 when it holds a fish.
- **Activity states**: CollectBaitStartNotify -> the fishing core's S10 (BC001, BC002 x4,
  CollectBaitFinishReq with ^, BC003, BC004/5/6); StartCookingReply -> S11
  (CM001, CM002 loop, CM003, the end clip by kind). They run on GCORE's `FishingCore`
  while the avatar stands (`MyAvatar::start_activity`, A-LUI-08).

Other wiring: the HUD Quest button -> hides the quest frame when it is up,
else `quest_open_current` with Give up on, Complete off and speech type 2 (A-LUI-20: the hand-in
is the quest NPC's); the bag-4 right
press -> Renamer / lucky box / ItemUseReq; the keep-net right press (param 1)
-> the cooking gate; the sub-UI messages of the quest handlers -> FLGameInSubControl;
system lines -> the chat window; the create screen's slots 3/4 (Kinyo /
Sena) -> `FrontGame::unlock_*` (`fl_main/front_screens.cpp`). The glue is `fl_main/lui_glue.*`
(`ui::lui::LuiBridge` over `net::GameGlobals`).

## 2. Running it

```bash
python -I tests/scenarios/lui_rules.py data/world_rules.json out/lui        # the test rules
./build/win64/bin/Release/FishingChamp.exe --warp --fixed-dt 0.0166667 --seed 1 --no-bots \
    --profile-dir out/profiles/lui_quest --rules out/lui/lui_quest.json \
    --scenario tests/scenarios/lui_quest.fcs --shot-dir out/shots/lui_quest
ctest --preset win64-release -R lui                                          # the three + regions
```

New scenario command: `pick npc | repair | bait | cook <k> [button]` clicks a pixel whose ray the
main game's picks resolve to that object (like `chair <n>`; targets 1000+ of the chair probe).
Probes: `expect world /lui/{quest,cook,bait,cash,chat,bags}/...` and `/avatar/lui/...`
(`bait_hover collect_click collect_sent talks keep_net_opens cursor last_pick activity`).
`front lui quest talk | use <slot>` do the NPC talk / a bag-4 use without the mouse.

## 3. Results (WARP, `--fixed-dt`, seed 1)

| Scenario | Round trip | Frames |
|---|---|---|
| `lui_quest.fcs` | NPC far -> MoveReq; NPC near -> list + portrait; row -> offer (mode 1, speech, the row's selection picture); Accept -> StartQuestReq/Reply 1; HUD Quest -> progress "Pale Chub 0/3" (mode 2, speech 2, Give up); Give up -> FailQuestReply 1, offered again; talk + accept again; 3 catches; HUD Quest -> mode 3 with Complete hidden, again -> hidden; the quest NPC (headless talk, seated) -> mode 3 ("Quest Completion", Complete); Complete -> FinishQuestReply 1, gold 1,000 -> 11,000, keep-net 0, quest done | 1,939 |
| `lui_cook.fcs` | bait spot hover (cursor 2) -> walk -> CollectBaitStartReq -> S10 + gauge -> nothing found; walk away and back -> Maggot x3 -> pop-up; a third try refused (GAMEIN 0x1C); Transfer -> ItemMoveReq -> bag 2; a fish on seat 13; stand up; camera half turn; cooking tile (cursor 4) -> cooking area -> keep-net; right press -> "Start cooking?" -> OK -> StartCookingReq/Reply -> S11 + cooking gauge (kind 2, 15.70 s) -> FinishCookingReq -> Fish Taco x2 -> pop-up -> Transfer -> bag 4 | ~5,300 |
| `lui_cash.fcs` | create screen: Kinyo (slot 3, "paid" portrait) -> Create -> CashRefreshGameClientReq/Reply -> the Kinyo frame (50,000 / 7,700 / 42,300) -> charge -> 60,000 (the frame shows again, name cleared) -> name -> OK -> CashItemBuyGameClientReq/Reply 1 -> created (balance 52,300); in the zone the Cash Shop button -> CashRefreshReq/Reply; consumables tab; ExpPower 7 days, Renamer, Lucky Box (next page) through the buy dialog + 0xDE box -> CashItemBuyReply 1 each; the dialog's charge button is disabled (nothing sent); ExpPower used (ItemUseReply kind 5, the special icon, "You have earned 20% bonus experience."); Lucky Box -> StartReply, 10 s gauge, FinishReply (100 Ping); Renamer -> the window -> check (free) -> apply -> CharChangeNameReply 1, name "Renamed1" | 1,205 |
| `lui_oracle.fcs` | the oracle run's steps: avatar 1 "Oracle", the quest NPC (walk, talk), list, offer, Accept, HUD Quest (progress); the Cash Shop button: recommended, consumables, ExpPower's buy dialog, clothes, equipment | 710 |
| `lui_regions.py` | 17 static regions of those shots against `fc_dump mpd --composite` / single images of Quest.mpd, GameInUI.mpd, cashShop.mpd, CharCreate.mpd, GameInUIPopUp.mpd: all RMSE <= 0.04, max diff <= 1 (16 of them exactly 0) | |

**Against the original client.** Oracle run `RE/oracle/runs/lui2` (`docs/oracle.md` §2;
`fc_worldd --no-level-gate --time 12:00 --rules` = `lui_quest.json`): avatar 1 "Oracle" on The
Sanctuary, the quest NPC clicked from the spawn (205, 185) and again near it (440, 328), the row
(700, 220), Accept (801, 589), the HUD Quest button (143, 742), close (911, 371), the Cash Shop
button (789, 737), the consumables tab (915, 163), ExpPower's BUY (939, 388), Cancel, Next, the
clothes and equipment tabs. Captures: `zone, after_npc, quest_list, quest_offer, quest_accepted,
quest_progress, cash_shop, cash_consumables, cash_buy_dialog, cash_consumables_next, cash_clothes,
cash_equip.png`; frames in `frames.log` (StartQuestReq/Reply, CashRefreshReq/Reply decode
cleanly). `lui_oracle.fcs` repeats the steps and `tests/scenarios/lui_oracle_check.py`
(`scenario.lui_oracle.oracle`, verify.sh) compares:

| Pair | Compared | RMSE |
|---|---|---|
| cash_shop / cash_consumables / cash_buy_dialog / cash_clothes / cash_equip | the whole frame minus the 3D body (and the BUY under the cursor) | 0.012..0.016, max diff 1 (limit 0.1) |
| quest_offer / quest_progress | the quest frame | 8.96 / 8.64 (limit 10: 1-2 px text placement, A-U1-06) |

What the comparison changed: the offers' second line (no character name, A-LUI-07), the icon
offsets (+9, +7 in the grid, +1, +1 in the dialog), the dialog's charge button disabled, the
current tab pushed and no radio left checked (A-LUI-18), the grade emblem at 32 x 16 (it was
squeezed to 16 x 16), the list's selection picture (A-LUI-17), the sub UI under the HUD and the
last shown frame on top (A-LUI-19), the HUD Quest button's speech / buttons (A-LUI-20), no minimap
in the shops (A-LUI-21), the portrait's blinking bulb (A-LUI-22). Remaining differences: the
quest list's cell text 2 px higher and "LV.1" 1 px right (U1's list / edit box text placement),
the translucent quest list over a camera that ended the walk at a slightly different spot (not
compared), the 3D shop body. No original capture shows the cooking / bait / temporary-inventory,
lucky box, rename or Kinyo frames (Kinyo cannot be picked in the shipped create screen, A-LUI-02;
the cooking flow needs a long walk and fish): those are checked against the .mpd files only
(`lui_regions.py`).

## 4. Not in LUI

The quest reward tooltip (0x2082136 text), the quest time window FLCQuestTime
(0x2082152), the NPC talk clip, the collection marker model, the cash shop's 3D body and try-on
the sounds of the activity frames, a world rule for ItemDropReq (discard),
the expired-items window (0x2082550) and the scan panel (0x2082155): A-LUI-04, -07, -09, -10, -11.
