// WorldService, phase L5: wires the CashService (world/cash_service.*) into the world service -
// its host callbacks and the request registrations. docs/cash_shop_rules.md.
#include <algorithm>

#include "engine/core/log.h"
#include "fl_network/generated/messages.h"
#include "world/world_service.h"

namespace fc::world {

namespace msg = fc::net::msg;

std::int32_t WorldService::cash_balance() const {
  return static_cast<std::int32_t>(std::clamp<std::int64_t>(profile_.cash.balance, 0, 2147483647));
}

void WorldService::init_cash() {
  CashHost h;
  h.character = [this] { return selected(); };
  h.profile = [this]() -> ProfileData& { return profile_; };
  h.send = [this](const net::Message& m) { send(game_conn_, m); };
  h.save = [this] { save(); };
  h.now = [this] { return now(); };
  h.next_uid = [this] { return next_item_uid(); };
  h.data = config_.data;
  h.in_zone = [this] { return session_.in_zone; };
  h.gs_logged_in = [this] { return session_.gs_logged_in; };
  h.object_id = [this] { return session_.object_id; };
  h.fishing = [this] { return fishing_->seat() >= 0; };
  h.set_exp_bonus = [this](bool on) { fishing_->set_exp_bonus(on); };
  h.check_new_character = [this](int slot, const std::string& name) { return check_new_character(slot, name); };
  h.make_character = [this](int slot, const std::string& name) { make_character(slot, name); };
  h.check_name = [this](const std::string& name) { return validate_new_name(name); };
  h.send_ability = [this](const CharacterRecord& c) { send_char_ability(c); };
  h.send_gold = [this](const CharacterRecord& c) { send_gold(c); };
  cash_ = std::make_unique<CashService>(config_.rules, std::move(h), config_.seed);
}

void WorldService::register_cash_handlers() {
  using net::Connection;
  // Every L5 request comes on the game connection; the service checks zone / login itself (the
  // Kinyo purchase and the cash refresh of the create screen come before any zone join).
  auto game = [this](Connection& c) {
    if (&c == &game_conn_) return true;
    fc::log::line("[world] request on the wrong connection ignored");
    return false;
  };
  CashService* s = cash_.get();
  packets_.replace_handler<msg::CashRefreshReq>([s, game](Connection& c, msg::CashRefreshReq& m) {
    if (game(c)) s->on_cash_refresh(m);
  });
  packets_.replace_handler<msg::CashItemBuyReq>([s, game](Connection& c, msg::CashItemBuyReq& m) {
    if (game(c)) s->on_cash_item_buy(m);
  });
  packets_.replace_handler<msg::CashChargeInfoReq>([s, game](Connection& c, msg::CashChargeInfoReq& m) {
    if (game(c)) s->on_cash_charge_info(m);
  });
  packets_.replace_handler<msg::CashRefreshGameClientReq>([s, game](Connection& c, msg::CashRefreshGameClientReq& m) {
    if (game(c)) s->on_cash_refresh_game_client(m);
  });
  packets_.replace_handler<msg::CashItemBuyGameClientReq>([s, game](Connection& c, msg::CashItemBuyGameClientReq& m) {
    if (game(c)) s->on_cash_item_buy_game_client(m);
  });
  packets_.replace_handler<msg::ItemUseReq>([s, game](Connection& c, msg::ItemUseReq& m) {
    if (game(c)) s->on_item_use(m);
  });
  packets_.replace_handler<msg::LuckyBoxUsedStartReq>([s, game](Connection& c, msg::LuckyBoxUsedStartReq& m) {
    if (game(c)) s->on_lucky_box_start(m);
  });
  packets_.replace_handler<msg::LuckyBoxUsedFinishReq>([s, game](Connection& c, msg::LuckyBoxUsedFinishReq& m) {
    if (game(c)) s->on_lucky_box_finish(m);
  });
  packets_.replace_handler<msg::CharNameCheckReq>([s, game](Connection& c, msg::CharNameCheckReq& m) {
    if (game(c)) s->on_name_check(m);
  });
  packets_.replace_handler<msg::CharChangeNameReq>([s, game](Connection& c, msg::CharChangeNameReq& m) {
    if (game(c)) s->on_change_name(m);
  });
}

}  // namespace fc::world
