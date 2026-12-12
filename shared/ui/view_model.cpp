#include "ui/view_model.h"

#include <cstdio>

#include "core/time_util.h"
#include "core/util.h"
#include "ui/icons.h"

namespace elma::ui {

const char* screen_name(Screen s) {
  switch (s) {
    case Screen::Boot: return "BOOTING";
    case Screen::WaitingForCamera: return "WAITING_FOR_CAMERA";
    case Screen::Ready: return "READY";
    case Screen::Evaluating: return "EVALUATING";
    case Screen::Pick: return "PICK";
    case Screen::Skip: return "SKIP";
    case Screen::Confirmed: return "PICK_CONFIRMED";
    case Screen::CameraLost: return "CAMERA_DISCONNECTED";
    case Screen::Fault: return "FAULT";
  }
  return "UNKNOWN";
}

std::string format_duration(int64_t ms) {
  if (ms < 0) ms = 0;
  int64_t m = ms / 60000;
  char buf[24];
  if (m >= 60)
    std::snprintf(buf, sizeof buf, "%lldh %02lldm", static_cast<long long>(m / 60), static_cast<long long>(m % 60));
  else
    std::snprintf(buf, sizeof buf, "%lldm %02llds", static_cast<long long>(m), static_cast<long long>((ms / 1000) % 60));
  return buf;
}

static std::string num(uint64_t v) { return std::to_string(v); }

static void set_footer(HomeModel& m, const Snapshot& s) {
  // The footer is the control-center ("hub") indicator: icon + words + queue.
  char buf[64];
  unsigned q = static_cast<unsigned>(s.pending);
  if (s.hub == HubLink::NotConfigured) {
    m.footer_tone = Tone::Muted;
    m.footer_icon = ELMA_ICON_MINUS;
    std::snprintf(buf, sizeof buf, "Hub not configured");
  } else if (s.hub == HubLink::AuthError) {
    m.footer_tone = Tone::Bad;
    m.footer_icon = ELMA_ICON_CLOSE;
    std::snprintf(buf, sizeof buf, "Hub login failed \xC2\xB7 %u", q);
  } else if (s.hub == HubLink::Offline) {
    m.footer_tone = Tone::Warn;
    m.footer_icon = ELMA_ICON_WARNING;
    std::snprintf(buf, sizeof buf, "Hub offline \xC2\xB7 %u queued", q);
  } else if (s.sync_in_progress || q > 0) {
    m.footer_tone = Tone::Neutral;
    m.footer_icon = ELMA_ICON_UPLOAD;
    std::snprintf(buf, sizeof buf, "Hub syncing \xC2\xB7 %u left", q);
  } else if (s.hub == HubLink::Unknown) {
    m.footer_tone = Tone::Muted;
    m.footer_icon = ELMA_ICON_REFRESH;
    std::snprintf(buf, sizeof buf, "Hub connecting");
  } else {
    m.footer_tone = Tone::Good;
    m.footer_icon = ELMA_ICON_CHECK;
    std::snprintf(buf, sizeof buf, "Hub OK \xC2\xB7 all synced");
  }
  m.footer_text = buf;
  if (s.rejected > 0 && s.hub == HubLink::Connected) {
    std::snprintf(buf, sizeof buf, "Hub rejected %u records", static_cast<unsigned>(s.rejected));
    m.footer_text = buf;
    m.footer_tone = Tone::Warn;
    m.footer_icon = ELMA_ICON_WARNING;
  }
}

HomeModel make_home(const Snapshot& s, bool booting) {
  HomeModel m;
  // ---- status bar
  switch (s.camera) {
    case CameraLink::Connected: m.camera = {Tone::Good, ELMA_ICON_CHECK}; break;
    case CameraLink::Lost: m.camera = {Tone::Warn, ELMA_ICON_CLOSE}; break;
    default: m.camera = {Tone::Muted, ELMA_ICON_MINUS}; break;
  }
  switch (s.hub) {
    case HubLink::Connected: m.hub = {Tone::Good, ELMA_ICON_CHECK}; break;
    case HubLink::Offline: m.hub = {Tone::Warn, ELMA_ICON_WARNING}; break;
    case HubLink::AuthError: m.hub = {Tone::Bad, ELMA_ICON_CLOSE}; break;
    default: m.hub = {Tone::Muted, ELMA_ICON_MINUS}; break;
  }
  if (s.battery.available) {
    m.battery_visible = true;
    int p = s.battery.percent;
    m.battery_icon = s.battery.charging ? ELMA_ICON_BOLT
                     : p > 80          ? ELMA_ICON_BATTERY_FULL
                     : p > 55          ? ELMA_ICON_BATTERY_3
                     : p > 30          ? ELMA_ICON_BATTERY_2
                     : p > 10          ? ELMA_ICON_BATTERY_1
                                       : ELMA_ICON_BATTERY_EMPTY;
    m.battery_text = (s.battery.simulated ? "SIM " : "") + num(static_cast<uint64_t>(p)) + "%";
  }
  // ---- counts
  m.today = num(s.counts.day);
  m.session = s.session.active ? num(s.counts.session) : "--";
  set_footer(m, s);

  // ---- main panel, in priority order
  if (booting) {
    m.screen = Screen::Boot;
    m.panel_tone = Tone::Neutral;
    m.panel_icon = ELMA_ICON_HOURGLASS;
    m.title = "STARTING";
    m.detail = "Loading harvest records";
    return m;
  }
  if (!s.storage_ok || s.storage_full) {
    m.screen = Screen::Fault;
    m.panel_tone = Tone::Bad;
    m.panel_filled = true;
    m.panel_icon = ELMA_ICON_DATABASE;
    if (!s.storage_ok) {
      m.title = "STORAGE FAULT";
      m.detail = "Picks not saved. Stop and call supervisor";
    } else {
      m.title = "STORAGE FULL";
      m.detail = "Queue full. Connect to hub to sync";
    }
    return m;
  }
  if (s.confirmation_active) {
    m.screen = Screen::Confirmed;
    m.panel_tone = Tone::Good;
    m.panel_icon = ELMA_ICON_APPLE;
    m.title = "+1 PICKED";
    m.detail = s.confirmed_deviation ? "Recorded. Watch said SKIP" : "Harvest recorded";
    m.caption = short_id(s.confirmed_apple_id, 18);
    return m;
  }
  if (s.decision_active) {
    bool pick = s.decision.verdict == Verdict::Pick;
    m.screen = pick ? Screen::Pick : Screen::Skip;
    m.panel_tone = pick ? Tone::Good : Tone::Bad;
    m.panel_filled = true;
    m.panel_icon = pick ? ELMA_ICON_CHECK_CIRCLE : ELMA_ICON_TIMES_CIRCLE;
    m.title = pick ? "PICK" : "SKIP";
    m.detail = s.decision.short_reason;
    m.caption = short_id(s.decision.apple_id, 18);
    return m;
  }
  if (s.camera == CameraLink::Lost) {
    m.screen = Screen::CameraLost;
    m.panel_tone = Tone::Warn;
    m.panel_icon = ELMA_ICON_EYE_SLASH;
    m.title = "NO CAMERA";
    m.detail = "Check headset. Wait for new apple";
    return m;
  }
  if (s.camera == CameraLink::NeverSeen) {
    m.screen = Screen::WaitingForCamera;
    m.panel_tone = Tone::Neutral;
    m.panel_icon = ELMA_ICON_CAMERA;
    m.title = "WAITING";
    m.detail = "Connecting to camera";
    return m;
  }
  if (s.tracking) {
    m.screen = Screen::Evaluating;
    m.panel_tone = Tone::Neutral;
    m.panel_icon = ELMA_ICON_SEARCH;
    m.title = "CHECKING";
    m.detail = "Apple detected. Hold steady";
    return m;
  }
  m.screen = Screen::Ready;
  m.panel_tone = Tone::Neutral;
  m.panel_icon = ELMA_ICON_EYE;
  m.title = "READY";
  if (s.last_clear == DecisionClear::Expired && s.clear_age_ms < 6000)
    m.detail = "Decision expired. Look at next apple";
  else if (s.last_clear == DecisionClear::CameraLost && s.clear_age_ms < 6000)
    m.detail = "Camera back. Look at next apple";
  else
    m.detail = "Look at the next apple";
  return m;
}

ListModel make_summary(const Snapshot& s, bool confirm_pending) {
  ListModel l;
  l.title = "SESSION";
  if (!s.session.valid) {
    l.subtitle = "No session yet";
    l.rows[l.row_count++] = {"Picked today", num(s.counts.day)};
    l.hint = "Hold: start session";
    l.hint_tone = Tone::Neutral;
    return l;
  }
  l.subtitle = (s.session.active ? "Active " : "Ended ") + short_id(s.session.id, 20);
  int64_t end = s.session.active ? s.now_ms : s.session.ended_ms;
  l.rows[l.row_count++] = {"Picked", num(s.counts.session)};
  l.rows[l.row_count++] = {"Started", format_local_hhmm(s.session.started_ms, s.tz_offset_min)};
  l.rows[l.row_count++] = {"Duration", format_duration(end - s.session.started_ms)};
  l.rows[l.row_count++] = {"Pick / Skip", num(s.session_pick_decisions) + " / " + num(s.session_skip_decisions)};
  l.rows[l.row_count++] = {"Deviations", num(s.counts.session_deviations)};
  l.rows[l.row_count++] = {"Unsynced", num(s.pending)};
  if (confirm_pending) {
    l.hint = s.session.active ? "Hold again to END" : "Hold again to START";
    l.hint_tone = Tone::Warn;
  } else {
    l.hint = s.session.active ? "Hold: end session" : "Hold: start new session";
    l.hint_tone = Tone::Muted;
  }
  return l;
}

ListModel make_info(const Snapshot& s, const std::string& api_address) {
  ListModel l;
  l.title = "DEVICE";
  l.subtitle = s.device_id;
  std::string hub = s.hub_url.empty() ? "not set" : s.hub_url;
  if (hub.compare(0, 7, "http://") == 0) hub = hub.substr(7);
  if (hub.compare(0, 8, "https://") == 0) hub = hub.substr(8);
  l.rows[l.row_count++] = {"Firmware", s.firmware_version};
  l.rows[l.row_count++] = {"Watch API", api_address.empty() ? "--" : api_address};
  l.rows[l.row_count++] = {"Hub", hub};
  l.rows[l.row_count++] = {"Camera", s.camera_id.empty() ? "--" : short_id(s.camera_id, 14)};
  l.rows[l.row_count++] = {"Policy", s.policy_version};
  l.rows[l.row_count++] = {"Clock", s.clock_valid ? "UTC synced" : "NOT SYNCED"};
  char buf[32];
  std::snprintf(buf, sizeof buf, "%u / %u", static_cast<unsigned>(s.records_retained),
                static_cast<unsigned>(s.records_capacity));
  l.rows[l.row_count++] = {"Records", buf};
  std::string bat = !s.battery.available ? "n/a" : (s.battery.simulated ? "SIM " : "") + num(s.battery.percent) + "%";
  l.rows[l.row_count++] = {"Battery", bat};
  l.hint = "Press: next page";
  l.hint_tone = Tone::Muted;
  return l;
}

}  // namespace elma::ui
