# Messages and links (fl_network, phase W1)

The client side of the original `FL_NETWORK` module: the 225 message classes, the stream codec,
the PacketManager, the two connections and the Send* functions. Evidence: report 03 §1, §2, §7
and the original code cited below. Corrections to the report are in `docs/assumptions.md` (W1).

## Wire format

- Frame: `u16 opcode, u16 body_len, body`, little-endian (receive loop).
- Body: the fields in the order the class's Deserialize (S->C) / Serialize (C->S) reads or
  writes them. Widths come from the stream slots (see `fl_network/stream.h`).
- Short string: `u8 length` + bytes (cp949, no terminator). We write at most 0xFF bytes (A-W1-03).
- Lists: `u32 count` + records, except AquaRankingListReply (fixed 5 + 5 + 12 records, no count).
- 20 messages have conditional parts (a failure reply is often just its status byte).

## Where things are

| File | What | Original |
|---|---|---|
| `data/protocol/messages.json` | snapshot of report 03's catalog (do not edit) | |
| `data/protocol/layout_overrides.json` | layouts of the 20 messages a flat list cannot express | per-entry evidence |
| `data/protocol/senders.json` | the 84 send calls: function, connection, limiter slot | |
| `tools/gen_messages.py` | build-time generator -> `build/win64/generated/fl_network/generated/` | |
| `fl_network/stream.*` | StreamReader / StreamWriter | slots |
| `fl_network/message.*` | Message base (mirror), MessageInfo, `encode_frame` | |
| `fl_network/packet_manager.*` | prototype + handler tables (1000 opcodes) | |
| `fl_network/connection.*` | frame send, receive buffer, dispatch loop | |
| `fl_network/link.*` | in-process connection pair (byte queues, connected event, latency) | stands in for TCP |
| `fl_network/send_message.*` | NetClient (login + game connection, limiter), `send_game`, `send_login` | |
| `fl_network/handlers/register.*` | registers the 148 client messages with "unhandled" stubs; server-side set for W2 | |
| `fl_network/handlers/session_handlers.*`, `game_globals.h`, `client_app.h` | W2: the 20 session-flow handlers (login .. world entry) replacing their stubs; list in `docs/server_rules.md` §4 | |

## Using it

```cpp
fc::net::Link game_link("game");
fc::net::NetClient net;                                   // SystemClock; tests pass a FakeClock
fc::net::register_client_packets(net.packets());          // 148 prototypes + stub handlers
net.packets().replace_handler<fc::net::msg::ZoneJoinReply>(
    [](fc::net::Connection&, fc::net::msg::ZoneJoinReply& m) { /* port */ });
net.game().attach(&game_link.client());
game_link.connect();                                      // "connected" event on both ends
fc::net::msg::ZoneJoinReq req; req.channel_id = 1;
fc::net::send_zone_join_req(net, req); //, slot -1
net.pump();                                               // receive + dispatch, once per frame
```

The world service (W2, `world/world_service.*`) owns both links and attaches a `Connection` with
its own PacketManager (`register_server_packets`) to each `server()` endpoint.
`Connection::set_observer` (W2) reports every message sent or received (scenario `waitmsg`, tests).

## Layout language

`MessageInfo::layout` and `layout_overrides.json` use one small language (documented at the top
of `tools/gen_messages.py`). Example, FightingFinishReply:

```
u8:status ?status==1{ u32:at_0c f32:at_10 u32:at_14 u32:at_18 u8:at_1c u8:at_1d u8:has_item
  ?has_item!=0{ i32:item_serial i32:item_key u16:item_stat_a ... u8:item_slot } }
```

## Updating the catalog

1. Copy the new `SH\reports\messages.json` over `data/protocol/messages.json`.
2. Build. The generator re-runs and refuses overrides that no longer fit.
3. `ctest --preset win64-release -L protocol` (round trips and known layouts).

`protocol.catalog_drift` reports a difference between the snapshot and the report as **skipped**
with a warning (set `FC_PROTOCOL_DRIFT_STRICT=1` to make it fail).

## Verification (W1)

- All 225 messages: 300 random bodies each are decoded and re-encoded to identical bytes, and the
  body length equals the sum of the field widths (`protocol.roundtrip_every_message_random_values`).
  The random bodies come from a separate interpreter of the layout text (`tests/protocol/layout_interp.*`).
- Hand spot-checks against the original code (field order, slot, object offset):

| Message | Original | Result |
|---|---|---|
| ZoneJoinReply 0x41 | deser | `u8 +4, i32 +8, f32, f32, u8 ` = generated, 14 bytes |
| StrikeFishReply 0xD6 | deser | `u32, f32, i16, i32, i16 x4, u16, u8` = generated, 25 bytes |
| LoginReq 0x04 | ser | `str8 +4, str8, u32, str8, u32, u32 ` = generated |
| AddPCNotify 0x67 | deser | `i32, u8, str8, i16, i16, f32 x6, u8, u8, u32 count, {u8, i32}` = generated |
| FishListNotify 0x12E | deser, ser | `u32 count`, 14-field record (44 wire bytes, 0x30 in memory) = generated |
| FightingFinishReply 0xDA | | two nested conditions = override |
| OfferItemNotify 0x1FB | | three branches; reader and writer order proven equal = override |
| AquaRankingListReply 0x171 | | fixed 5 / 5 / 12 records + i8 = override |
| AquaStatusReply 0x167 | | nested FishListNotify body = override |
| CollectBaitFinishReply 0x22B | | tail behind uninitialised (A-W1-05) = override |
| AhnHSMakeReq 0x26F | | `u16 len`, bytes when len < 200 = override |

## W3 notes (item messages)

- **ItemBuyReply 0x134**: the generated field names are shifted. Wire order by the handler
  `u8 status, u8 container, u8 slot, i32 serial, i32 item key
  u8 count `; the generated names are `status, new_item_uid, item_key, qty,
  container, slot` (A-W3-10). Use the meanings, not the names.
- **RemoveItemListNotify 0x141**: the leading i32 named `char_slot` is the object id.
- **ItemMoveReply 0x130** `f0..f22`: f0 status; f1/f2 place 1; f3..f11 record 1
  (serial, key, count, param_c, u16 x4, durability); f12/f13 place 2; f14..f22 record 2.
- The four u16 of every item record are ITEM v4c, v50, v54, v58 in wire order (A-W3-09).
- ChangeDurabilityNotify `{u8 container, u8 slot, u32 durability}`: only the slot is used, as an
  equipment slot.

## L2 notes (quest messages)

- **QuestListNotify 0x25C** records `{id, f1, f2}`: f1 = the start time (row), f2 = the
  state (row: 0 done, 1 available, 2 in progress). The handler pushes record +4,
  +8, +0 and stores id, state and start time in the quest data.
- **StartQuestReply 0x25E** `{f0 status, f1 start time}`; **FailQuestReq 0x261** `{f0 quest}`;
  **FailQuestReply 0x262** `{f0 status}`.
- **FinishQuestReq 0x25F** entries `{f0 container, f1 slot}` (fish: container 3).
- **FinishQuestReply 0x260** entries `f0..f9` = serial, item key, count
  param_c, the four u16, container, slot; read like
  AddItemListNotify's record but without durability (A-L2-07). Status values: docs/quest_rules.md §2.

## L5 notes (cash shop, item use, lucky box, renames)

Meanings of the generated names (docs/cash_shop_rules.md §1):
- **ItemUseReq 0x139** `item_uid`: the field is the ITEM **key** (A-L5-03).
- **CashItemBuyReq 0x252** `f0, f1` = item key, grid column. **CashItemBuyReply 0x253** `at_08` =
  the cash balance; `param_c` = the rental expiry (time_t).
- **CashRefreshReply / CashRefreshGameClientReply** `f0, f1` = status, cash.
  **CashChargeInfoReply** `f0` = the text (offline: "offline:free-cash+N").
- **CashItemBuyGameClientReq 0x258** `f0, f1, f2` = item key (0x140001), avatar, name.
  **CashItemBuyGameClientReply 0x259** `at_04, status, at_08` = status, billing result, cash.
- **LuckyBoxUsedStartReq 0x273** `f0..f3` = token, item key, container (always 4), slot;
  **StartReply** `f0, f1` = status, value; **FinishReq** `f0` = value ^ token.
- **CharChangeNameReq 0x26B** `f0, f1, f2` = container (4), slot, new name; **Reply** `f0, f1` =
  status, name. **ExpiredFunctionNotify 0x143** `f0, f1` = kind, value.
- **FunctionListNotify 0x148** `remaining` is the effect's expiry time_t (prints it).

## L3 notes (bait collection and cooking)

Field meanings behind the generated names (handlers, senders):

| Message | Generated fields | Meaning |
|---|---|---|
| CollectBaitStartReq 0x227 | `f0` | client `timeGetTime()` (avatar) |
| CollectBaitStartNotify 0x228 | `f0`, `f1` | object id, key (avatar) |
| CollectBaitFinishReq 0x229 | `f0` | time ^ key (xors its two arguments) |
| CollectBaitFinishNotify 0x22A | `f0`, `f1` | result 0/1/2 (avatar), object id |
| CollectBaitFinishReply 0x22B | `at_04 at_08 at_0c at_20 at_21` | serial, ITEM key (0 = none), count, container (8 = temporary inventory), slot. The tail stays unsent (A-W1-05). |
| StartCookingReq 0x22E | `f0 f1 f2 f3` | 0, fish id, container 3 (keep-net), keep-net slot |
| StartCookingReply 0x22F | `status at_05 at_08` | 1 ok / other = nothing; kind 0/1/2 (avatar); key (avatar) |
| StartCookingNotify 0x230 | `f0` | object id |
| FinishCookingReq 0x231 | `f0` | fish id ^ key |
| FinishCookingNotify 0x232 | `f0`, `f1` | kind/result 0/1/2, object id |
| MoveReq 0x6A | `to_x to_y to_z from_x from_y from_z mode` | on the wire the first triple (`to_*`, orig) is where the walk **starts** and the second (`from_*`) the **target**; each triple is x, z, height (`*_y` holds z). Agrees with O1's oracle frames (A-O1-05); sender, call |
| MoveCompleteReq 0x6C | `x y z mode` | arrival x, **z**, height (sender; A-O1-05) |
