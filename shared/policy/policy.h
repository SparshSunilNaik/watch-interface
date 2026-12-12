// Harvesting decision policy.
//
// IMPORTANT: DemoThresholdPolicy is a DEMONSTRATION policy. Its thresholds are
// placeholders, not validated agricultural guidance. Elma Labs replaces it by
// implementing DecisionPolicy and passing the instance to WatchCore.
#pragma once

#include <string>

#include "core/types.h"

namespace elma {

struct PolicyConfig {
  double min_detection_confidence = 0.85;
  double min_ripeness_score = 0.80;
  bool reject_damaged = true;
  bool require_damage_flag = true;  // missing damage_detected => SKIP
  std::string version = "demo-1.0";
};

struct PolicyResult {
  Verdict verdict = Verdict::Skip;
  const char* reason_code = "";
  std::string reason;
  std::string short_reason;
};

class DecisionPolicy {
 public:
  virtual ~DecisionPolicy() = default;
  // Must be deterministic: same attributes + config => same result.
  // Must never return PICK when required observations are missing/invalid.
  virtual PolicyResult evaluate(const AppleAttributes& a) const = 0;
  virtual std::string version() const = 0;
  virtual std::string describe() const = 0;  // one line, shown on the info page
};

class DemoThresholdPolicy final : public DecisionPolicy {
 public:
  explicit DemoThresholdPolicy(const PolicyConfig& cfg) : cfg_(cfg) {}
  PolicyResult evaluate(const AppleAttributes& a) const override;
  std::string version() const override { return cfg_.version; }
  std::string describe() const override;
  const PolicyConfig& config() const { return cfg_; }

 private:
  PolicyConfig cfg_;
};

// Reason codes (wire values). Policy codes plus codes the core itself emits.
namespace reason {
constexpr const char* kPassed = "DEMO_POLICY_PASSED";
constexpr const char* kLowConfidence = "LOW_DETECTION_CONFIDENCE";
constexpr const char* kUnripe = "BELOW_RIPENESS_THRESHOLD";
constexpr const char* kDamaged = "DAMAGE_DETECTED";
constexpr const char* kMissing = "MISSING_OBSERVATION";
constexpr const char* kInvalid = "INVALID_OBSERVATION";
constexpr const char* kAlreadyHarvested = "ALREADY_HARVESTED";
constexpr const char* kStale = "STALE_OBSERVATION";
constexpr const char* kSuperseded = "SUPERSEDED_OBSERVATION";
}  // namespace reason

}  // namespace elma
