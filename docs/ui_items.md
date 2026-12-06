# Inventory, equipment and shop panels (phase G5UI, FL_2DUI)

The UI half of G5: the in-game item windows of `GameInUI.mpd`, the NPC shop of `Shop.mpd` (with
`ShopBG.mpd` behind it) and the cash-shop frame of `cashShop.mpd` (stub), ported from
`FL_2DUI\GameInControl`, `FL_2DUI\ShopPannel` and `FL_2DUI\FLGameInControl.cpp`. They read the
item state through a small interface and send the original requests through the W1 senders, so
G5 only wires the world flow (avatar re-assembly, NPC click) on top. Addresses are VAs in
FishingChamp.exe. Built on U1 (`docs/ui.md`).

## 1. What is on screen

| Window | Class (tag) | Original | File |
|---|---|---|---|
| Clothes page: bag 1 (4 x 4 visible, scroll), equipment 1..7 (head, chest, legs, hands, feet, eyes, bag) | FlCInventory (0x2082113) | OnInit, show, tooltip, pick, events, draw | `fl_2dui/panels/inventory_panels.*` |
| Tackle page: bag 2, equipment 8 rod, 9 net, 10 bait, 11 float, 12 hook, 13 light | FlCInventory_Prepare_Page (0x2082108) | | same |
| Consumables page: bag 4 | FlCInventory_Consumable_Page (0x2082145) | | same |
| Item slots | FlCInventorySlot 0x2089010, FlCInven_PrepareSlot 0x2089020, FlCInven_ConsumableSlot 0x2089060, FlCInvenFishNetFrame 0x2089050 | | same |
| Keep-net list (20 per page, count / capacity digits) | FlCInvenFishNetPannel (0x2082107) | class | same |
| Item tooltip | FlItemInfo_Balloon (0x2082136) | | same |
| Shop menu: cash, ping, buy / sell tabs, exit | FlCShopMenu_Pannel (0x2082001) | tabs | `fl_2dui/panels/shop_panels.*` |
| Buy shop: clothes (7 sub-categories), tackle (6), consumables, 8 items per page | FlCBuyShop_Frame (0x2082003) | | same |
| Sell shop: fish / clothes / tackle / consumables, sell, sell all fish | FlCSellShop_Frame (0x2082004) | | same |
| Try-on list, item info popup | FlCBuyList_Frame (0x2082002), FlCBuyShopItemInfo_Frame (0x2082005) | | same |
| Buy boxes in common.mpd | FlCBuyShopDirectBuy (0x2089200), FlCBuyShopDirectBaitFRM (0x2089300) | | same |
| Sell confirmations | FlCErrMsgBoxTwo_Common (0x2089100) texts 0x11 / 0x5E | handler | `ShopConfirmBox` |
| Cash shop (stub: frame, gold texts, exit; LUI replaced it, `docs/lui.md`) | FlCCashShopMenu (0x2082701), FlCCashShop_Frame (0x2082702) | | same |
| Item / shop messages, shop page loading, the hand at the cursor | FLGameInControl parts | | `fl_2dui/panels/game_in_items.*` |

Show positions are the original ones: inventory pages (0xEA, 0x106) (then where the
last page was), keep-net (0x270, 0xCC), shop menu (0, 0), try-on list (0x172, 0x95), buy / sell
shop (0x207, 0xAE), info popup (0x17D, 0xCF), cash frame (0x20B, 0xAE), bottom bar (0, 0x2CF),
top bar (0x2B0, 0). Icons: bag slots draw ITEM (32 x 32), the shops ITEM (`L<model>.tga`,
64 x 64), fish FISH, the pick highlight `ItemBG.tga` (table), all from
ItemIcon.IGD (archive slot 3).

## 2. The interface G5 wires (`fl_2dui/panels/item_ui.h`)

- `items::ItemState`: `item(container, slot)` -> key, count, serial, durability, stats;
  `capacity(container)`, `fish(slot)`, `gold()`, `cash()`, `level()`, `selected_char()`,
  `map_index()`. fl_main's `GameGlobalsItemState` reads `net::GameGlobals` (player-info bags,
  equipment, quick slots, keep-net, cash bag 7 = the hand, gold, level), i.e. exactly what the
  W2/W3 handlers write. Nothing is cached: the panels redraw from the live records.
- `items::ItemActions`: `move` (W3's `net::send_item_move` over the generated
  send_item_move_req, limiter slot 0), `buy` (`send_item_buy`, logs
  "ItemID : %d ItemCnt : %d"), `sell` (`send_item_sell`), `sell_all_fish`
  (`send_sell_all_fish`), `system_text` (through `ClientApp::system_chat`,
  logged as "[chat] ..." until the HUD's chat window exists). fl_main's `NetItemActions`
  implements it.
- `items::ItemUi` (FLItemManager's UI half): picked item, info item, icon and
  common textures, the shop lists of the selected character for the current map (from
  `GameData::shops`, rules), the sell list.
- `items::GameInItemsUi`: `message(msg, a, b, c)` (the item/shop cases),
  `open_shop(1 | 2)`, `request_close_shop()` + `update()`
  `render_hand()`, and `show_inventory_page(root, 1|2|4)`.
  `GameInItemsControl` hosts it as the state-7 UI manager while no other manager holds state 7
  (`fl_main/item_ui_glue.*`). **HUD lane**: when its FLGameInControl lands, it forwards
  `message()` / `update()` / `render_hand()` to a `GameInItemsUi` and keeps
  `register_item_panels()` before `UiRoot::create`; the HUD buttons (FlCMainPannelBottom 5 ping
  shop, 6 cash shop, 0x15 inventory, 0x16 keep-net) call the same functions as the fallback
  panel here (`HudItemButtonsPanel`).
- **G5**: the server side is W3's (merged; the scenario round-trips through it). On
  ItemMoveReply / ItemBuyReply / ItemSellReply / SellAllFishReply the panels need nothing: they
  redraw from GameGlobals, and the sell list rebuilds itself when its records change (the
  original refreshes it from the handlers). G5 adds the avatar
  re-wear (`ClientApp::wear_item`, W3), the 3D shop body (SubMenu FLBuyShop
  `C%02d_0002.i3d`, camera) and the NPC click that opens the shop.

## 3. Moving items (the hand)

The original moves every item through container 7 slot 0, "the hand" (FLItemManager):
only ever send swaps with (7, 0). A press on a slot picks its item (client
side, `ItemBG.tga` highlight); a second press/release on the same slot sends
`ItemMoveReq(7, 0, c, s)` and the server puts it in the hand; with the hand full, a press on a
slot sends `ItemMoveReq(c, s, 7, 0)` after the client checks for equipment slots
(the item's slot byte, its level against -> GAMEIN 0x20, its
character -> GAMEIN 0x55). A right press is the shortcut case 1: a bag item
straight to its equipment slot (key byte 2), an equipped item to the first free place of the
page's bag (none -> box 0x2089000 text 0x0C). The close button and the page tabs refuse while
the hand holds an item, like the original. W3's world implements the swap
(`world/shop.cpp move_item`), the cash bag accepting anything.

## 4. Tests

| Check | Where | Result |
|---|---|---|
| Panels from the real MPD files, fake item state: pick / hand / equip / unequip requests, level and character refusals, shop lists (EORISHOP map 0), buy box, bait quantity, sell list, sell all | `fc_tests_g5ui_panels` (label assets) | 73 assertions |
| W2 flow to state 7, one W4 catch, then inventory / tooltip / hand moves (float (5,11) -> hand -> bag (2,0) -> back on by right press) / keep-net / shop / refused buy (level, status 6) / bait x5 (gold 1000 -> 975) / sell all fish (keep-net 0) / sell the bait / cash shop; waitmsg on every request and reply, world and client gold checked | `scenario.g5ui_panels` (+ `.log`) | exit 0 |
| 16 static regions of the screenshots against `fc_dump mpd --composite` (ShopBG, Shop, GameInUI, cashShop) and `--png-dir` images (inventory pages and keep-net live outside the 1024 x 768 canvas in the file) | `scenario.g5ui_panels.regions` (`tests/scenarios/g5ui_regions.py`) | 16/16, RMSE <= 0.04, max diff <= 1 |

Debug commands (client-side records only, no world behind them): `front item give <c> <s>
<hex key> [count]`, `front item fish <slot> <id> <cm> <value>`, `front item shop|cashshop|close`,
`front item page <1|2|4>`.

## 5. Assumptions

A-G5U-01 .. A-G5U-08 in `docs/assumptions.md`.
