#include "policy/policy.h"

#include <cmath>
#include <cstdio>

namespace elma {

static bool in_unit_range(double v) { return std::isfinite(v) && v >= 0.0 && v <= 1.0; }

static PolicyResult make(Verdict v, const char* code, const char* reason, const char* short_reason) {
  PolicyResult r;
  r.verdict = v;
  r.reason_code = code;
  r.reason = reason;
  r.short_reason = short_reason;
  return r;
}

PolicyResult DemoThresholdPolicy::evaluate(const AppleAttributes& a) const {
  // 1. Required observations present?
  if (!a.detection_confidence.has || !a.ripeness_score.has || (cfg_.require_damage_flag && !a.damage_detected.has)) {
    return make(Verdict::Skip, reason::kMissing, "Required observation missing; cannot approve automatically",
                "Missing camera data");
  }
  // 2. Values valid?
  if (!in_unit_range(a.detection_confidence.value) || !in_unit_range(a.ripeness_score.value)) {
    return make(Verdict::Skip, reason::kInvalid, "Observation value outside 0..1; cannot approve automatically",
                "Invalid camera data");
  }
  // 3. Thresholds, in a fixed order so the reason is deterministic.
  if (a.detection_confidence.value < cfg_.min_detection_confidence) {
    return make(Verdict::Skip, reason::kLowConfidence, "Detection confidence below configured threshold",
                "Unsure detection");
  }
  if (cfg_.reject_damaged && a.damage_detected.has && a.damage_detected.value) {
    return make(Verdict::Skip, reason::kDamaged, "Damage detected on apple", "Damaged apple");
  }
  if (a.ripeness_score.value < cfg_.min_ripeness_score) {
    return make(Verdict::Skip, reason::kUnripe, "Ripeness below configured threshold", "Not ripe yet");
  }
  return make(Verdict::Pick, reason::kPassed, "Apple meets configured picking criteria", "Ripe and clean");
}

std::string DemoThresholdPolicy::describe() const {
  char buf[96];
  std::snprintf(buf, sizeof buf, "ripe>=%.2f conf>=%.2f %s", cfg_.min_ripeness_score, cfg_.min_detection_confidence,
                cfg_.reject_damaged ? "no-damage" : "damage-ok");
  return buf;
}

}  // namespace elma
