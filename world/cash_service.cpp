#include "world/cash_service.h"

#include <algorithm>
#include <format>

#include "engine/core/log.h"
#include "engine/core/text.h"
#include "fl_data/game_data.h"

namespace fc::world {

namespace msg = fc::net::msg;

namespace {

void clog(std::string_view text) { fc::log::line(std::string("[world] ") + std::string(text)); }

template <class... Args>
void clogf(std::format_string<Args...> fmt, Args&&... args) {
  clog(std::format(fmt, std::forward<Args>(args)...));
}

std::int32_t wire_cash(std::int64_t v) { return static_cast<std::int32_t>(std::clamp<std::int64_t>(v, 0, 2147483647)); }

// CharChangeNameReply statuses (1 ok -> box GAMEIN 0xFE; 0 FAILED, 2 USED_NEWNAME,
// 3 INVALID_NEWNAME, 4 INVALID_ITEMID, 5 INVALID_DB_UPDATE are log lines only).
enum RenameStatus : int { kRenameFailed = 0, kRenameOk = 1, kRenameUsed = 2, kRenameInvalid = 3, kRenameBadItem = 4 };
// LuckyBoxUsedStartReply statuses: 1 ok (panel, UI
// 0x2082158, event box 01); 2 INVALID_ITEMID, 3 INVALID_INVEN (log); 4 GAMEIN 0x81 "Insufficient
// space in inventory." (and the bag-4 use lock is cleared); other FAILED (log).
enum LuckyStatus : int { kLuckyFailed = 0, kLuckyOk = 1, kLuckyBadItem = 2, kLuckyBadInven = 3, kLuckyNoRoom = 4 };
// The use kind (ITEM) the client opens the rename window for.
constexpr std::uint32_t kUseKindRenamer = 8;

}  // namespace

CashService::CashService(const WorldRules& rules, CashHost host, std::uint64_t seed)
    : rules_(rules), host_(std::move(host)), rng_(seed ^ 0x4C35'4C35'0000'0005ull) {}

void CashService::send(const net::Message& m) const {
  if (host_.send) host_.send(m);
}
void CashService::save() const {
  if (host_.save) host_.save();
}
std::time_t CashService::now() const { return host_.now ? host_.now() : std::time(nullptr); }

void CashService::ensure_account() {
  if (!host_.profile) return;
  CashAccount& a = host_.profile().cash;
  if (a.initialized) return;
  a.initialized = true;
  a.balance = rules_.cash.start_balance;  // OFFLINE: free cash, not real money (A-L5-02)
  clogf("cash account opened with {} free offline cash", a.balance);
}

std::int64_t CashService::balance() const { return host_.profile ? host_.profile().cash.balance : 0; }

bool CashService::avatar_creatable(int avatar) const {
  return !host_.profile || world::avatar_creatable(rules_.cash, host_.profile().cash, avatar);
}

bool CashService::ping_bonus() const {
  const CharacterRecord* c = host_.character ? host_.character() : nullptr;
  return c && c->effects.active(kUsePingBonus, now());
}

bool CashService::exp_bonus() const {
  const CharacterRecord* c = host_.character ? host_.character() : nullptr;
  return c && c->effects.active(kUseExpBonus, now());
}

void CashService::send_used(int container, int slot, const std::optional<ItemInstance>& rec, std::uint32_t uid,
                            std::uint32_t key) {
  msg::UsedItemNotify n;
  n.container = static_cast<std::uint8_t>(container);
  n.slot = static_cast<std::uint8_t>(slot);
  n.uid = static_cast<std::int32_t>(rec ? rec->uid : uid);
  n.item_key = static_cast<std::int32_t>(rec ? rec->key : key);
  n.qty = rec ? rec->count : 0;
  n.status = rec ? 0 : 1;  // != 0: the handler writes an empty record (the slot is cleared)
  send(n);
}

// ---------------------------------------------------------------- world entry and time

void CashService::enter_zone() {
  lucky_ = LuckyPending{};
  expire(/*notify=*/false);
  if (host_.set_exp_bonus) host_.set_exp_bonus(exp_bonus());
}

msg::FunctionListNotify CashService::function_list(const CharacterRecord& c) const {
  msg::FunctionListNotify l;  // kinds 5/6/9 set their flag + icon; 7/8 "err"
  for (const auto& e : c.effects.effects) {
    if (!is_special_kind(e.kind) || static_cast<std::time_t>(e.expires) <= now()) continue;
    msg::FunctionListNotify::EntriesEntry x;
    x.function_id = static_cast<std::uint32_t>(e.kind);
    x.remaining = static_cast<std::int32_t>(e.expires);  // the expiry the icon tooltip prints
    l.entries.push_back(x);
  }
  return l;
}

void CashService::tick(float) {
  if (!host_.in_zone || !host_.in_zone()) return;
  const std::time_t t = now();
  if (t == last_check_ && expired_at_entry_.empty() && taken_off_at_entry_.empty()) return;  // 1 s clock steps
  last_check_ = t;
  expire(/*notify=*/true);
}

// Effects and rentals that ended (A-L5-05, A-L5-08). Without `notify` (world entry) nothing is
// sent now: the entry pushes carry the result, and the expired rentals are listed on the next tick.
void CashService::expire(bool notify) {
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  if (!c) return;
  const std::time_t t = now();
  bool changed = false;
  for (const EndedEffect& e : end_effects(*c, t)) {
    changed = true;
    clogf("effect {} of '{}' ended", e.kind, text::cp949_to_utf8(c->name));
    if (e.kind == kUseExpBonus && host_.set_exp_bonus) host_.set_exp_bonus(false);
    if (!notify) continue;
    msg::ExpiredFunctionNotify n;
    n.f0 = static_cast<std::uint8_t>(e.kind);
    n.f1 = e.value;
    send(n);
  }
  if (rules_.cash.rentals_expire) {
    const auto gone = expire_rentals(*c, t);
    msg::RemoveItemListNotify removed;  // bags and quick slots of my object id
    removed.char_slot = host_.object_id ? host_.object_id() : 0;
    for (const ExpiredItem& x : gone) {
      changed = true;
      clogf("rental {:06x} of '{}' expired ({}/{})", x.item.key, text::cp949_to_utf8(c->name), x.where.container,
            x.where.slot);
      expired_at_entry_.push_back({static_cast<std::int32_t>(x.item.key), x.item.param_c});
      if (!notify) {
        // The client still holds an equipped rental from the character list (its equipment is
        // filled at character select, and the entry's item list does not clear a missing slot):
        // take it off on the next tick, or the client keeps showing it (FIX8: the user's expired
        // rental hook, a refused seat and no "Hook is not ready").
        if (x.where.container == kEquipment) {
          taken_off_at_entry_.push_back({x.where.slot, x.item.uid, x.item.key});
        }
        continue;
      }
      if (x.where.container == kEquipment) {
        send_used(kEquipment, x.where.slot, std::nullopt, x.item.uid, x.item.key);  // takes it off
      } else {
        removed.removed.push_back({static_cast<std::uint8_t>(x.where.container), static_cast<std::uint8_t>(x.where.slot)});
      }
    }
    if (notify && !removed.removed.empty()) send(removed);
  }
  if (notify && !taken_off_at_entry_.empty()) {
    for (const EntryTakeOff& x : taken_off_at_entry_) send_used(kEquipment, x.slot, std::nullopt, x.uid, x.key);
    taken_off_at_entry_.clear();
  }
  if (notify && !expired_at_entry_.empty()) {
    msg::ExpiredItemNotify n;  // the expired-items window 0x2082550
    n.entries = std::move(expired_at_entry_);
    expired_at_entry_.clear();
    send(n);
  }
  if (changed) save();
}

// ---------------------------------------------------------------- cash shop

void CashService::on_cash_refresh(const msg::CashRefreshReq&) {
  msg::CashRefreshReply r;  // 1 -> the shop's cash text
  const bool ok = rules_.cash.enabled && host_.in_zone && host_.in_zone();
  r.f0 = ok ? 1 : 0;
  r.f1 = wire_cash(balance());
  send(r);
}

void CashService::on_cash_item_buy(const msg::CashItemBuyReq& m) {
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  CashBuyResult res;
  if (c && host_.in_zone && host_.in_zone() && host_.profile) {
    CashShopContext ctx;
    ctx.data = data();
    ctx.rules = &rules_;
    ctx.now = now();
    ctx.next_uid = host_.next_uid;
    res = cash_buy(*c, host_.profile().cash, ctx, static_cast<std::uint32_t>(m.f0), m.f1);
  }
  msg::CashItemBuyReply r;  // everything after the status only when it is 1
  r.status = static_cast<std::uint8_t>(res.status);
  if (res.status == kCashBuyOk) {
    r.at_08 = wire_cash(balance());
    r.container = static_cast<std::uint8_t>(res.where.container);  // (1, 2 or 4)
    r.slot = static_cast<std::uint8_t>(res.where.slot);
    r.serial = static_cast<std::int32_t>(res.item.uid);   // item [3]
    r.item_key = static_cast<std::int32_t>(res.item.key); // item [0]
    r.count = res.item.count;                             // item [1]
    r.param_c = res.item.param_c;                         // item [2]: rental expiry
    r.stat_a = res.item.stats[0];
    r.stat_b = res.item.stats[1];
    r.stat_c = res.item.stats[2];
    r.stat_d = res.item.stats[3];
    r.durability = res.item.durability;                   // item [5]
  }
  send(r);
  clogf("CashItemBuy {:06x} column {}: status {}{}", static_cast<std::uint32_t>(m.f0), m.f1, res.status,
        res.status == kCashBuyOk ? std::format(" -> {}/{} x{}, {} cash, balance {}", res.where.container,
                                               res.where.slot, res.item.count, res.price, balance())
                                 : std::string());
  if (res.status == kCashBuyOk) save();
}

// OFFLINE REPLACEMENT (A-L5-02): the original answered with the billing page URL, which the client
// opened in a browser. Offline the request adds free cash instead and the
// reply carries a plain text the ported handler only logs (no browser is ever opened).
void CashService::on_cash_charge_info(const msg::CashChargeInfoReq&) {
  std::int64_t added = 0;
  if (host_.profile && rules_.cash.enabled) {
    const std::int64_t before = balance();
    add_cash(host_.profile().cash, rules_.cash, rules_.cash.charge_amount);
    added = balance() - before;
    if (added) save();
  }
  msg::CashChargeInfoReply r;
  r.f0 = std::format("offline:free-cash+{}", added);
  send(r);
  clogf("CashChargeInfo: +{} free offline cash, balance {}", added, balance());
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  if (c && host_.in_zone && host_.in_zone() && host_.send_gold) host_.send_gold(*c);  // the cash field
}

void CashService::on_cash_refresh_game_client(const msg::CashRefreshGameClientReq&) {
  msg::CashRefreshGameClientReply r;  // 1 -> FlCCharKinyoFrame 0x2082604 shown; 0 -> box 0x101
  const bool ok = rules_.cash.enabled && host_.gs_logged_in && host_.gs_logged_in();
  r.f0 = ok ? 1 : 0;
  r.f1 = wire_cash(balance());
  send(r);
}

// The Kinyo frame's purchase (CashItemBuyGameClientReq(0x140001, 3, typed name)):
// the cash item IS the new character. A-L5-06.
void CashService::on_cash_item_buy_game_client(const msg::CashItemBuyGameClientReq& m) {
  const int avatar = m.f1;
  msg::CashItemBuyGameClientReply r;
  auto reply = [&](int status, int billing) {
    r.at_04 = static_cast<std::uint8_t>(status);
    r.status = static_cast<std::uint8_t>(billing);
    r.at_08 = wire_cash(balance());  // on the wire only when billing == 1
    send(r);
    clogf("CashItemBuyGameClient {:06x} avatar {} '{}': {}/{}", static_cast<std::uint32_t>(m.f0), avatar,
          text::cp949_to_utf8(m.f2), status, billing);
  };
  if (!rules_.cash.enabled || !host_.gs_logged_in || !host_.gs_logged_in() || !host_.profile) return reply(kGcBuyFailed, 0);
  const CharacterUnlock* u = rules_.cash.unlock_of(avatar);
  if (!u || (u->item_key != 0 && static_cast<std::uint32_t>(m.f0) != u->item_key)) return reply(kGcBuyFailed, 0);
  const int st = host_.check_new_character ? host_.check_new_character(avatar, m.f2) : 0;
  if (st == 0) return reply(kGcBuyBadName, 0);   // box GAMEIN 6 "Invalid character name."
  if (st == 5) return reply(kGcBuyNameTaken, 0); // box GAMEIN 7 "This name is already in use."
  if (st >= 0) return reply(kGcBuyFailed, 0);    // slot taken: the create screen checks it first (box 0x51)
  CashAccount& acct = host_.profile().cash;
  const std::int64_t price = unlock_price(rules_.cash, acct, avatar);
  if (acct.balance < price) return reply(kGcBuyOk, kBillingNoCash);  // box GAMEIN 0x0B "Insufficient cash."
  add_cash(acct, rules_.cash, -price);
  if (!acct.unlocked(avatar)) acct.unlocked_avatars.push_back(avatar);
  reply(kGcBuyOk, kBillingOk);
  msg::CharCreateReply cr;  // status 1: char-choice refresh (A-L5-06)
  cr.status = 1;
  send(cr);
  if (host_.make_character) host_.make_character(avatar, m.f2);  // saves
  clogf("avatar {} unlocked for {} cash, balance {}", avatar, price, balance());
}

std::optional<std::pair<ItemLocation, ItemInstance>> CashService::grant_item(std::uint32_t key, int count, int days) {
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  if (!c || !data()) return std::nullopt;
  const auto info = item_info(data()->items.items, key);
  if (!info) return std::nullopt;
  const std::uint32_t expiry = rental_expiry(now(), days);
  const auto at = find_place(c->inventory, rules_, *info, count, expiry);
  if (!at) return std::nullopt;
  const ItemInstance it = put_item(c->inventory, *at, *info, count, expiry, host_.next_uid);
  save();
  return std::make_pair(*at, it);
}

// ---------------------------------------------------------------- item use

void CashService::on_item_use(const msg::ItemUseReq& m) {
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  ItemUseResult res;
  res.where = {m.container, m.slot};
  const bool fishing = host_.fishing && host_.fishing();
  if (c && host_.in_zone && host_.in_zone()) {
    ItemUseContext ctx;
    ctx.data = data();
    ctx.rules = &rules_;
    ctx.now = now();
    ctx.fishing = fishing;
    res = use_item(*c, ctx, static_cast<std::uint32_t>(m.item_uid), m.container, m.slot);
  }
  msg::ItemUseReply r;  // (status != 1: nothing; the reply is then 1 byte)
  r.status = static_cast<std::uint8_t>(res.status);
  if (res.status == 1) {
    r.kind = static_cast<std::uint8_t>(res.kind);
    r.value = res.value;
    r.value2 = res.value2;
  }
  send(r);
  // Always a UsedItemNotify: it clears the client's use lock of the bag-4 window / quick slots
  // (tail, A-L5-03). Refused -> the unchanged record (or an empty one).
  if (res.item_found) {
    send_used(m.container, m.slot, res.after, 0, static_cast<std::uint32_t>(m.item_uid));
  } else if (m.container == kBag4 || m.container == kQuickSlots) {
    send_used(m.container, m.slot, std::nullopt, 0, 0);
  }
  clogf("ItemUse {:06x} at {}/{}: {}", static_cast<std::uint32_t>(m.item_uid), m.container, m.slot,
        res.status == 1 ? std::format("kind {} value {} value2 {}", res.kind, res.value, res.value2)
                        : "refused (" + res.reason + ")");
  if (res.status != 1) return;
  if (res.kind == kUseExpBonus && host_.set_exp_bonus) host_.set_exp_bonus(true);
  // HP off the seat: the client's SETS hp = value there, so the true HP follows
  // (in state 7). On the seat it adds, like the server. A-L5-04.
  if (res.hp_changed && !fishing && host_.send_ability) host_.send_ability(*c);
  save();
}

// ---------------------------------------------------------------- lucky box

void CashService::on_lucky_box_start(const msg::LuckyBoxUsedStartReq& m) {
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  msg::LuckyBoxUsedStartReply r;
  auto reply = [&](int status, const char* why) {
    r.f0 = static_cast<std::uint8_t>(status);
    send(r);
    clogf("LuckyBoxStart {:06x} at 4/{}: status {} {}", static_cast<std::uint32_t>(m.f1), m.f3, status, why);
  };
  lucky_ = LuckyPending{};
  if (!c || !host_.in_zone || !host_.in_zone() || !data() || !rules_.cash.enabled) return reply(kLuckyFailed, "");
  if (m.f2 != kBag4) return reply(kLuckyBadInven, "(not bag 4)");  // always sends 4
  const auto* p = c->inventory.at(kBag4, m.f3);
  if (!p) return reply(kLuckyBadInven, "(no such slot)");
  const auto key = static_cast<std::uint32_t>(m.f1);
  if (!*p || (*p)->key != key || !rules_.cash.is_lucky_box(key)) return reply(kLuckyBadItem, "(not a lucky box)");
  const LuckyReward* prize = pick_lucky_reward(rules_.cash, rng_.uniform01());
  const auto info = prize ? item_info(data()->items.items, prize->key) : std::nullopt;
  if (!info) return reply(kLuckyFailed, "(no prize table)");
  // Room for the prize; the box's own slot counts as free when this is the last box.
  std::optional<ItemLocation> skip;
  if ((*p)->count <= 1) skip = ItemLocation{kBag4, m.f3};
  if (!find_place(c->inventory, rules_, *info, prize->count, rental_expiry(now(), prize->days), skip))
    return reply(kLuckyNoRoom, "(no room)");
  lucky_.active = true;
  lucky_.token = m.f0;
  lucky_.server_value = static_cast<std::uint32_t>(rng_.next_u64());
  lucky_.box_key = key;
  lucky_.slot = m.f3;
  lucky_.prize = prize;
  r.f1 = static_cast<std::int32_t>(lucky_.server_value);
  reply(kLuckyOk, "");
}

void CashService::on_lucky_box_finish(const msg::LuckyBoxUsedFinishReq& m) {
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  msg::LuckyBoxUsedFinishReply r;  // the rest of the reply only when status != 0
  const LuckyPending pending = lucky_;
  lucky_ = LuckyPending{};
  // The client's proof that it ran the start: panel (our value) ^ (its token).
  const auto proof = static_cast<std::uint32_t>(m.f0);
  if (!c || !pending.active || proof != (pending.server_value ^ static_cast<std::uint32_t>(pending.token))) {
    r.status = 0;
    send(r);
    clog("LuckyBoxFinish refused (no open box or a wrong token)");
    return;
  }
  auto* p = c->inventory.at(kBag4, pending.slot);
  const auto info = item_info(data()->items.items, pending.prize->key);
  if (!p || !*p || (*p)->key != pending.box_key || !info) {
    r.status = 0;
    send(r);
    return;
  }
  // The box goes first (UsedItemNotify also frees the bag-4 use lock, A-L5-07), then the prize:
  // clears container 4 and adds the prize record to its container 1/2/4.
  const std::uint32_t box_uid = (*p)->uid;
  (*p)->count = static_cast<std::uint8_t>((*p)->count - 1);
  std::optional<ItemInstance> box_after;
  if ((*p)->count == 0) {
    p->reset();
  } else {
    box_after = **p;
  }
  send_used(kBag4, pending.slot, box_after, box_uid, pending.box_key);
  const std::uint32_t expiry = rental_expiry(now(), pending.prize->days);
  const auto at = find_place(c->inventory, rules_, *info, pending.prize->count, expiry);
  if (!at) {  // cannot happen: room was checked at the start and nothing else ran in between
    r.status = 0;
    send(r);
    save();
    return;
  }
  const ItemInstance it = put_item(c->inventory, *at, *info, pending.prize->count, expiry, host_.next_uid);
  r.status = static_cast<std::uint8_t>(pending.prize->rare ? 2 : 1);
  r.container = static_cast<std::uint8_t>(at->container);
  r.slot = static_cast<std::uint8_t>(at->slot);
  r.serial = static_cast<std::int32_t>(it.uid);
  r.item_key = static_cast<std::int32_t>(it.key);
  r.count = it.count;
  r.param_c = it.param_c;
  r.stat_a = it.stats[0];
  r.stat_b = it.stats[1];
  r.stat_c = it.stats[2];
  r.stat_d = it.stats[3];
  r.durability = it.durability;
  send(r);
  clogf("LuckyBoxFinish: prize {:06x} x{} -> {}/{} ({})", it.key, pending.prize->count, at->container, at->slot,
        text::cp949_to_utf8(info->name));
  save();
}

// ---------------------------------------------------------------- names

void CashService::on_name_check(const msg::CharNameCheckReq& m) {
  msg::CharNameCheckReply r;  // 1 -> OK button on; 2/3 -> "not available" mark
  const int v = host_.check_name ? host_.check_name(m.name) : 0;
  r.status = static_cast<std::uint8_t>(v < 0 ? 1 : (v == 5 ? 2 : 3));
  send(r);
}

void CashService::on_change_name(const msg::CharChangeNameReq& m) {
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  msg::CharChangeNameReply r;
  auto reply = [&](int status) {
    r.f0 = static_cast<std::uint8_t>(status);
    if (status == kRenameOk) r.f1 = m.f2;
    send(r);
  };
  if (!c || !host_.in_zone || !host_.in_zone() || !data()) return reply(kRenameFailed);
  // The rename window sends (4, its, the name).
  auto* p = c->inventory.at(m.f0, m.f1);
  const auto info = (p && *p) ? item_info(data()->items.items, (*p)->key) : std::nullopt;
  if (m.f0 != kBag4 || !info || info->use_kind != kUseKindRenamer) return reply(kRenameBadItem);
  const int v = host_.check_name ? host_.check_name(m.f2) : 0;
  if (v == 5) return reply(kRenameUsed);
  if (v >= 0) return reply(kRenameInvalid);
  const std::string old = c->name;
  c->name = m.f2;
  const std::uint32_t uid = (*p)->uid, key = (*p)->key;
  (*p)->count = static_cast<std::uint8_t>((*p)->count - 1);
  std::optional<ItemInstance> after;
  if ((*p)->count == 0) {
    p->reset();
  } else {
    after = **p;
  }
  send_used(m.f0, m.f1, after, uid, key);
  reply(kRenameOk);
  save();
  clogf("renamed '{}' -> '{}'", text::cp949_to_utf8(old), text::cp949_to_utf8(c->name));
}

// ---------------------------------------------------------------- state

nlohmann::json CashService::state_json() const {
  using nlohmann::json;
  json effects = json::array();
  if (const CharacterRecord* c = host_.character ? host_.character() : nullptr) {
    for (const auto& e : c->effects.effects)
      effects.push_back(json{{"kind", e.kind}, {"expires", e.expires}, {"amount", e.amount}});
  }
  json j{{"balance", balance()}, {"effects", effects}, {"lucky_open", lucky_.active}};
  j["unlocked_avatars"] = host_.profile ? host_.profile().cash.unlocked_avatars : std::vector<int>{};
  j["exp_bonus"] = exp_bonus();
  j["ping_bonus"] = ping_bonus();
  return j;
}

}  // namespace fc::world
