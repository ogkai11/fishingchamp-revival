// The options page (phase L9): FLCSoundOption, common.mpd frame 0x2088100 ("OPTION"), and the
// Map Select system menu that opens it.
//
// FLCSoundOption (ctor, class; the common manager keeps it):
//   OnInit children by ControlID: the mute checks 0x40 / 0x41, the
//                     control checks 0x42 / 0x43, the sliders 3 / 4
//                     each: 10 positions, at 0, the buttons X 6 / OK 7 / Cancel 8,
//                     the gauges 0x11 / 0x12, the back picture 0x100 (3 frames:
//                     Sound, Video, Controls labels), the tab radios 0x30..0x32
//                     the texture radios 0x33 High / 0x34 Low, all unchecked
//   OnShow tab: 0 Sound (sliders, gauges, ON/OFF checks), 1 Video (High / Low from
//                     MapOption), 2 Controls Keyboard + Mouse / the second choice from
//                     the back picture shows frame `tab`; finally the Controls tab is
//                     disabled (SetEnable(0); its Disable picture is empty, so the shipped
//                     page shows two tabs)
//   Tick on the Sound tab: slider 0 -> ON/OFF unchecked, gauge 0; else checked and the
//                     gauge at 11 * position
//   Load (after the show) the sliders from the volumes (centibels ->
//                     0..9 by the ladder, reversed)
//   Click X / Cancel: close, the pending control choice back
//                     OK: (volumes, MapOption), close
//                     the pending choice, saved; ON/OFF unchecked -> that slider to 0;
//                     the control checks pick the pending choice; the tab radios switch the tab
//
// L9 deviation (ASSUMPTION A-L9-02, an offline extension, not original behaviour): the Controls tab
// stays enabled, and its second choice (check 0x43, shipped as "FishingPole" 2, the
// USB rod device) selects the mouse-circle reel (1) and is drawn with the file's own "Mouse"
// picture (the check's Disable-state image); when selected, the cyan dot of "kee-push" marks it.
#pragma once

#include <array>
#include <cstdint>

#include "fl_2dui/panels/panel.h"

namespace fc::ui {

class UiRoot;

inline constexpr std::uint32_t kOptionsFrame = 0x2088100;
inline constexpr std::uint32_t kMapSystemMenuFrame = 0x2089901;

// slider position 0..9 -> centibels; the other way.
int option_slider_to_volume(int pos);
int option_volume_to_slider(int cb);

class OptionsPanel final : public Panel {
 public:
  OptionsPanel(Page& page, const assets::mpd::Node& node) : Panel(page, node) {}
  void on_init() override;
  void on_show() override;
  void tick(float dt) override;
  bool handle(Control& src, std::uint32_t event) override;
  void draw(UiRenderer& r, int ox, int oy) override;

  void load_volumes();
  void sync_from_app();  // A-L9-03: pending control choice + texture choice from the app

  int tab() const { return tab_; }
  int pending_scheme() const { return pending_scheme_; }
  ScrollBar* slider(int i) const { return bars_[static_cast<std::size_t>(i)]; }
  CheckButton* scheme_check(int i) const { return scheme_[static_cast<std::size_t>(i)]; }
  CheckButton* mute_check(int i) const { return mute_[static_cast<std::size_t>(i)]; }
  RadioButton* texture_radio(int i) const { return texture_[static_cast<std::size_t>(i)]; }

 private:
  void select_tab(int tab);
  void reset_slider(int i);
  void save();
  void close();
  void set_scheme_checks(int scheme);
  void restore_radios();

  std::array<CheckButton*, 2> mute_{};       // (ids 0x40 / 0x41)
  std::array<CheckButton*, 2> scheme_{};     // (ids 0x42 / 0x43)
  std::array<ScrollBar*, 2> bars_{};         // (ids 3 stream / 4 effect)
  std::array<ProgressBar*, 2> gauges_{};     // (ids 0x11 / 0x12)
  Control* back_ = nullptr;                  // (id 0x100)
  std::array<RadioButton*, 3> tabs_{};       // (ids 0x30..0x32)
  std::array<RadioButton*, 2> texture_{};    // High / Low (ids 0x33 / 0x34)
  int tab_ = 0;
  int pending_scheme_ = 0;                   // FLFishingPoll
  bool tex_high_ = false;                    // the texture radios' choice (0x33 checked)
  bool tex_set_ = false;                     // set once: before that both radios stay unchecked
  Control* dot_ = nullptr;                   // "kee-push" (the selection dot's source)
};

// (FlCMapSystemMenu 0x2089901, whose OPTION calls open_options, is in panels/system_menu.*: FIX2.)

// Broadcast(0x2088100, 2) (the common manager shows the page centred and modal),
// then the options panel's.
void open_options(UiRoot& root);
// The options panel of the common page, or null.
OptionsPanel* options_panel(UiRoot& root);

void register_options_panels();

}  // namespace fc::ui
