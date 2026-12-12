#include "ui/watch_ui.h"

#include "ui/icons.h"
#include "ui/theme.h"

LV_FONT_DECLARE(elma_font_body_16)
LV_FONT_DECLARE(elma_font_body_20)
LV_FONT_DECLARE(elma_font_title_30)
LV_FONT_DECLARE(elma_font_decision_64)
LV_FONT_DECLARE(elma_font_count_56)
LV_FONT_DECLARE(elma_font_icon_40)

namespace elma::ui {
namespace t = theme;

namespace {

constexpr uint32_t kBootMinMs = 1200;
constexpr uint32_t kPageIdleMs = 20000;
constexpr uint32_t kConfirmWindowMs = 5000;
constexpr uint32_t kForcedRenderMs = 1000;  // durations/clock on list pages

lv_obj_t* plain_box(lv_obj_t* parent) {
  lv_obj_t* o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
  return o;
}

lv_obj_t* text(lv_obj_t* parent, const lv_font_t* font, lv_color_t color) {
  lv_obj_t* l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, color, 0);
  lv_label_set_text(l, "");
  return l;
}

lv_color_t tone_color(Tone tone) {
  switch (tone) {
    case Tone::Good: return t::good();
    case Tone::Bad: return t::bad();
    case Tone::Warn: return t::warn();
    case Tone::Neutral: return t::text();
    default: return t::muted();
  }
}

void set_text_if_changed(lv_obj_t* label, const std::string& s) {
  const char* cur = lv_label_get_text(label);
  if (!cur || s != cur) lv_label_set_text(label, s.c_str());
}

void fade_in(lv_obj_t* obj) {
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, obj);
  lv_anim_set_values(&a, 90, LV_OPA_COVER);
  lv_anim_set_duration(&a, 160);
  lv_anim_set_exec_cb(&a, [](void* o, int32_t v) {
    lv_obj_set_style_opa(static_cast<lv_obj_t*>(o), static_cast<lv_opa_t>(v), 0);
  });
  lv_anim_start(&a);
}

void bump(lv_obj_t* obj) {
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, obj);
  lv_anim_set_values(&a, -8, 0);
  lv_anim_set_duration(&a, 220);
  lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
  lv_anim_set_exec_cb(&a, [](void* o, int32_t v) {
    lv_obj_set_style_translate_y(static_cast<lv_obj_t*>(o), v, 0);
  });
  lv_anim_start(&a);
}

}  // namespace

WatchUi::WatchUi(WatchCore& core, std::string api_address, UiStatusBoard* board)
    : core_(core), api_address_(std::move(api_address)), board_(board) {}

void WatchUi::create() {
  scr_ = lv_screen_active();
  lv_obj_remove_style_all(scr_);
  lv_obj_set_style_bg_color(scr_, t::bg(), 0);
  lv_obj_set_style_bg_opa(scr_, LV_OPA_COVER, 0);
  lv_obj_set_style_text_font(scr_, &elma_font_body_16, 0);
  lv_obj_remove_flag(scr_, LV_OBJ_FLAG_SCROLLABLE);

  build_status();
  build_home();
  build_list();

  // Optional touch: a transparent layer maps tap / long-press to the primary
  // button, so touch and non-touch boards share one interaction model.
  lv_obj_t* touch = plain_box(lv_layer_top());
  lv_obj_set_size(touch, t::kWidth, t::kHeight);
  lv_obj_add_flag(touch, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(touch, touch_cb, LV_EVENT_SHORT_CLICKED, this);
  lv_obj_add_event_cb(touch, touch_cb, LV_EVENT_LONG_PRESSED, this);

  boot_until_ = lv_tick_get() + kBootMinMs;
  set_page(Page::Home);
  update();
}

void WatchUi::touch_cb(lv_event_t* e) {
  auto* self = static_cast<WatchUi*>(lv_event_get_user_data(e));
  bool long_press = lv_event_get_code(e) == LV_EVENT_LONG_PRESSED;
  self->on_button({hal::Button::Primary, long_press ? hal::Press::Long : hal::Press::Short});
}

// ------------------------------------------------------------------ build

void WatchUi::build_status() {
  status_ = plain_box(scr_);
  lv_obj_set_pos(status_, t::kSideInset, t::kStatusY);
  lv_obj_set_size(status_, t::kWidth - 2 * t::kSideInset, t::kStatusH);

  brand_ = text(status_, &elma_font_body_20, t::brand());
  lv_obj_set_style_text_letter_space(brand_, 3, 0);
  lv_label_set_text(brand_, "ELMA");
  lv_obj_align(brand_, LV_ALIGN_LEFT_MID, 0, 0);

  lv_obj_t* right = plain_box(status_);
  lv_obj_set_size(right, 140, t::kStatusH);  // fixed: content-sized flex rows clip children
  lv_obj_align(right, LV_ALIGN_RIGHT_MID, 0, 0);
  lv_obj_set_flex_flow(right, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(right, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(right, 12, 0);
  // Control-center connectivity is shown by the footer (HUB ...), which has
  // room for icon + words; the status bar carries the camera link.
  cam_ = text(right, &elma_font_body_16, t::muted());
  battery_ = text(right, &elma_font_body_16, t::muted());
}

void WatchUi::build_home() {
  home_root_ = plain_box(scr_);
  lv_obj_set_size(home_root_, t::kWidth, t::kHeight - t::kPanelY);
  lv_obj_set_pos(home_root_, 0, t::kPanelY);

  // Decision panel ---------------------------------------------------------
  panel_ = plain_box(home_root_);
  lv_obj_set_pos(panel_, t::kPanelX, 0);
  lv_obj_set_size(panel_, t::kPanelW, t::kPanelH);
  lv_obj_set_style_radius(panel_, 18, 0);
  lv_obj_set_style_bg_opa(panel_, LV_OPA_COVER, 0);
  lv_obj_set_style_pad_hor(panel_, 10, 0);
  lv_obj_set_style_pad_ver(panel_, 6, 0);
  lv_obj_set_flex_flow(panel_, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(panel_, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(panel_, 2, 0);

  panel_row_ = plain_box(panel_);
  lv_obj_set_size(panel_row_, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(panel_row_, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(panel_row_, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(panel_row_, 10, 0);
  panel_icon_ = text(panel_row_, &elma_font_icon_40, t::text());
  panel_title_ = text(panel_row_, &elma_font_title_30, t::text());

  panel_detail_ = text(panel_, &elma_font_body_20, t::text());
  lv_label_set_long_mode(panel_detail_, LV_LABEL_LONG_MODE_WRAP);
  lv_obj_set_width(panel_detail_, t::kPanelW - 20);
  lv_obj_set_style_text_align(panel_detail_, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_line_space(panel_detail_, -1, 0);

  panel_caption_ = text(panel_, &elma_font_body_16, t::muted());
  lv_obj_set_style_text_align(panel_caption_, LV_TEXT_ALIGN_CENTER, 0);

  // Counts -----------------------------------------------------------------
  counts_ = plain_box(home_root_);
  lv_obj_set_pos(counts_, t::kSideInset, t::kCountsY - t::kPanelY);
  lv_obj_set_size(counts_, t::kWidth - 2 * t::kSideInset, 62);

  today_label_ = text(counts_, &elma_font_body_16, t::muted());
  lv_label_set_text(today_label_, ELMA_ICON_APPLE " PICKED TODAY");
  lv_obj_align(today_label_, LV_ALIGN_TOP_LEFT, 0, 0);
  today_value_ = text(counts_, &elma_font_count_56, t::text());
  lv_obj_align(today_value_, LV_ALIGN_TOP_LEFT, 0, 21);

  lv_obj_t* divider = plain_box(counts_);
  lv_obj_set_size(divider, 2, 52);
  lv_obj_set_style_bg_color(divider, t::border(), 0);
  lv_obj_set_style_bg_opa(divider, LV_OPA_COVER, 0);
  lv_obj_align(divider, LV_ALIGN_TOP_RIGHT, -78, 4);

  session_label_ = text(counts_, &elma_font_body_16, t::muted());
  lv_label_set_text(session_label_, "SESSION");
  lv_obj_align(session_label_, LV_ALIGN_TOP_RIGHT, 0, 0);
  session_value_ = text(counts_, &elma_font_title_30, t::text());
  lv_obj_align(session_value_, LV_ALIGN_TOP_RIGHT, 0, 24);

  // Footer: synchronisation status ------------------------------------------
  footer_ = plain_box(home_root_);
  lv_obj_set_pos(footer_, 12, t::kFooterY - t::kPanelY);
  lv_obj_set_size(footer_, t::kWidth - 24, t::kFooterH);
  lv_obj_set_style_radius(footer_, t::kFooterH / 2, 0);
  lv_obj_set_style_bg_opa(footer_, LV_OPA_COVER, 0);
  footer_label_ = text(footer_, &elma_font_body_16, t::text());
  lv_label_set_long_mode(footer_label_, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_width(footer_label_, t::kWidth - 24 - 12);
  lv_obj_set_style_text_align(footer_label_, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_center(footer_label_);
}

void WatchUi::build_list() {
  list_ = plain_box(scr_);
  lv_obj_set_size(list_, t::kWidth - 2 * t::kSideInset, t::kHeight - t::kPanelY - 6);
  lv_obj_set_pos(list_, t::kSideInset, t::kPanelY);

  list_title_ = text(list_, &elma_font_title_30, t::text());
  lv_obj_align(list_title_, LV_ALIGN_TOP_LEFT, 0, 0);
  list_subtitle_ = text(list_, &elma_font_body_16, t::muted());
  lv_label_set_long_mode(list_subtitle_, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_width(list_subtitle_, t::kWidth - 2 * t::kSideInset);
  lv_obj_align(list_subtitle_, LV_ALIGN_TOP_LEFT, 0, 32);

  for (int i = 0; i < 8; ++i) {
    int32_t y = 56 + i * 20;
    row_label_[i] = text(list_, &elma_font_body_16, t::muted());
    lv_obj_set_pos(row_label_[i], 0, y);
    row_value_[i] = text(list_, &elma_font_body_16, t::text());
    lv_label_set_long_mode(row_value_[i], LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_width(row_value_[i], 124);
    lv_obj_set_style_text_align(row_value_[i], LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_align(row_value_[i], LV_ALIGN_TOP_RIGHT, 0, y);
  }
  list_hint_ = text(list_, &elma_font_body_16, t::muted());
  lv_obj_set_width(list_hint_, t::kWidth - 2 * t::kSideInset);
  lv_obj_set_style_text_align(list_hint_, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(list_hint_, LV_ALIGN_BOTTOM_MID, 0, -6);

  // Page position dots (top right of the list page)
  for (int i = 0; i < 3; ++i) {
    page_dots_[i] = plain_box(list_);
    lv_obj_set_size(page_dots_[i], 8, 8);
    lv_obj_set_style_radius(page_dots_[i], LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(page_dots_[i], LV_OPA_COVER, 0);
    lv_obj_align(page_dots_[i], LV_ALIGN_TOP_RIGHT, -(2 - i) * 14, 12);
  }
}

// ------------------------------------------------------------------ input

void WatchUi::set_page(Page p) {
  page_ = p;
  page_since_ = lv_tick_get();
  confirm_until_ = 0;
  if (p == Page::Home) {
    lv_obj_remove_flag(home_root_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(list_, LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_add_flag(home_root_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(list_, LV_OBJ_FLAG_HIDDEN);
  }
  dirty_ = true;
}

void WatchUi::on_button(hal::ButtonEvent ev) {
  page_since_ = lv_tick_get();
  if (ev.button == hal::Button::Secondary) {
    set_page(Page::Home);
  } else if (ev.press == hal::Press::Short) {
    set_page(page_ == Page::Home ? Page::Summary : (page_ == Page::Summary ? Page::Info : Page::Home));
  } else if (page_ == Page::Summary) {
    // Two deliberate long presses (glove friendly, no accidental session end).
    if (confirm_until_ && lv_tick_get() < confirm_until_) {
      confirm_until_ = 0;
      core_.toggle_session_from_ui();
    } else {
      confirm_until_ = lv_tick_get() + kConfirmWindowMs;
    }
    dirty_ = true;
  }
  update();
}

// ------------------------------------------------------------------ render

void WatchUi::update() {
  uint32_t now = lv_tick_get();
  bool booting = !boot_done_ || now < boot_until_;
  Snapshot s = core_.snapshot();

  // A fresh actionable decision always brings the farmer back to the home page.
  if (s.decision_active && s.decision.decision_id != last_decision_id_) {
    last_decision_id_ = s.decision.decision_id;
    if (page_ != Page::Home) set_page(Page::Home);
  }
  if (page_ != Page::Home && now - page_since_ > kPageIdleMs) set_page(Page::Home);
  if (confirm_until_ && now >= confirm_until_) {
    confirm_until_ = 0;
    dirty_ = true;
  }

  bool forced = page_ != Page::Home && now - last_render_tick_ > kForcedRenderMs;
  if (!dirty_ && !forced && s.revision == last_revision_ && home_.screen != Screen::Boot && !booting &&
      !(home_.screen == Screen::Ready && s.clear_age_ms < 7000))
    return;
  last_revision_ = s.revision;
  last_render_tick_ = now;
  dirty_ = false;

  Screen prev = home_.screen;
  home_ = make_home(s, booting);
  render_status(home_);
  if (page_ == Page::Home) {
    render_home(home_, prev != home_.screen);
  } else if (page_ == Page::Summary) {
    render_list(make_summary(s, confirm_until_ != 0));
  } else {
    render_list(make_info(s, api_address_));
  }
  if (board_) {
    DisplayInfo d;
    d.page = page_ == Page::Home ? "home" : (page_ == Page::Summary ? "summary" : "info");
    d.screen = screen_name(home_.screen);
    d.title = home_.title;
    d.detail = home_.detail;
    d.footer = home_.footer_text;
    d.today = home_.today;
    d.session = home_.session;
    board_->publish(d);
  }
}

void WatchUi::render_status(const HomeModel& m) {
  set_text_if_changed(cam_, std::string("CAM ") + m.camera.glyph);
  lv_obj_set_style_text_color(cam_, tone_color(m.camera.tone), 0);
  if (m.battery_visible) {
    lv_obj_remove_flag(battery_, LV_OBJ_FLAG_HIDDEN);
    // Simulated readings say "SIM" instead of showing a battery glyph.
    std::string b = m.battery_text.compare(0, 4, "SIM ") == 0 ? m.battery_text : m.battery_icon + " " + m.battery_text;
    set_text_if_changed(battery_, b);
  } else {
    lv_obj_add_flag(battery_, LV_OBJ_FLAG_HIDDEN);
  }
}

void WatchUi::render_home(const HomeModel& m, bool screen_changed) {
  // Panel colours by tone.
  lv_color_t fg = t::text();
  lv_color_t icon = t::muted();
  if (m.panel_filled) {
    lv_color_t fill = m.panel_tone == Tone::Good ? t::good() : t::bad();
    fg = m.panel_tone == Tone::Good ? t::on_good() : t::on_bad();
    icon = fg;
    lv_obj_set_style_bg_color(panel_, fill, 0);
    lv_obj_set_style_border_width(panel_, 0, 0);
  } else {
    lv_color_t edge = t::border();
    lv_color_t fill = t::surface();
    if (m.panel_tone == Tone::Good) {
      edge = t::good();
      fill = t::good_tint();
      icon = t::good();
    } else if (m.panel_tone == Tone::Warn) {
      edge = t::warn();
      fill = t::warn_tint();
      icon = t::warn();
    }
    lv_obj_set_style_bg_color(panel_, fill, 0);
    lv_obj_set_style_border_color(panel_, edge, 0);
    lv_obj_set_style_border_width(panel_, m.panel_tone == Tone::Neutral ? 2 : 3, 0);
  }
  // Big type only for the one-word actionable decisions.
  bool huge = m.screen == Screen::Pick || m.screen == Screen::Skip;
  lv_obj_set_style_text_font(panel_title_, huge ? &elma_font_decision_64 : &elma_font_title_30, 0);
  lv_obj_set_style_text_color(panel_title_, m.screen == Screen::Confirmed ? t::good() : fg, 0);
  lv_obj_set_style_text_color(panel_icon_, icon, 0);
  lv_obj_set_style_text_color(panel_detail_, fg, 0);
  lv_obj_set_style_text_color(panel_caption_, m.panel_filled ? fg : t::muted(), 0);
  lv_obj_set_style_text_opa(panel_caption_, m.panel_filled ? LV_OPA_80 : LV_OPA_COVER, 0);
  set_text_if_changed(panel_icon_, m.panel_icon);
  set_text_if_changed(panel_title_, m.title);
  set_text_if_changed(panel_detail_, m.detail);
  set_text_if_changed(panel_caption_, m.caption);
  if (m.caption.empty())
    lv_obj_add_flag(panel_caption_, LV_OBJ_FLAG_HIDDEN);
  else
    lv_obj_remove_flag(panel_caption_, LV_OBJ_FLAG_HIDDEN);
  if (screen_changed && (huge || m.screen == Screen::Confirmed)) fade_in(panel_);

  // Counts
  if (m.today != last_today_) {
    if (!last_today_.empty() && m.screen == Screen::Confirmed) bump(today_value_);
    last_today_ = m.today;
  }
  set_text_if_changed(today_value_, m.today);
  set_text_if_changed(session_value_, m.session);
  lv_obj_set_style_text_color(session_value_, m.session == "--" ? t::dim() : t::text(), 0);

  // Footer
  lv_color_t fbg = t::surface();
  lv_color_t ffg = t::text();
  if (m.footer_tone == Tone::Warn) {
    fbg = t::warn();
    ffg = t::on_warn();
  } else if (m.footer_tone == Tone::Bad) {
    fbg = t::bad();
    ffg = t::on_bad();
  } else if (m.footer_tone == Tone::Good) {
    ffg = t::good();
  } else if (m.footer_tone == Tone::Muted) {
    ffg = t::muted();
  }
  lv_obj_set_style_bg_color(footer_, fbg, 0);
  lv_obj_set_style_text_color(footer_label_, ffg, 0);
  set_text_if_changed(footer_label_, m.footer_icon + " " + m.footer_text);
}

void WatchUi::render_list(const ListModel& l) {
  set_text_if_changed(list_title_, l.title);
  set_text_if_changed(list_subtitle_, l.subtitle);
  for (int i = 0; i < 8; ++i) {
    bool on = i < l.row_count;
    if (on) {
      lv_obj_remove_flag(row_label_[i], LV_OBJ_FLAG_HIDDEN);
      lv_obj_remove_flag(row_value_[i], LV_OBJ_FLAG_HIDDEN);
      set_text_if_changed(row_label_[i], l.rows[i].label);
      set_text_if_changed(row_value_[i], l.rows[i].value);
    } else {
      lv_obj_add_flag(row_label_[i], LV_OBJ_FLAG_HIDDEN);
      lv_obj_add_flag(row_value_[i], LV_OBJ_FLAG_HIDDEN);
    }
  }
  set_text_if_changed(list_hint_, l.hint);
  lv_obj_set_style_text_color(list_hint_, tone_color(l.hint_tone), 0);
  int active = page_ == Page::Summary ? 1 : 2;
  for (int i = 0; i < 3; ++i)
    lv_obj_set_style_bg_color(page_dots_[i], i == active ? t::brand() : t::border(), 0);
}

}  // namespace elma::ui
