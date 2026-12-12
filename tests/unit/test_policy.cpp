#include <doctest.h>

#include <cmath>
#include <limits>

#include "policy/policy.h"

using namespace elma;

static AppleAttributes attrs(double ripe, double conf, bool damaged) {
  AppleAttributes a;
  a.ripeness_score.set(ripe);
  a.detection_confidence.set(conf);
  a.damage_detected.set(damaged);
  return a;
}

TEST_CASE("policy: valid PICK") {
  DemoThresholdPolicy p{PolicyConfig{}};
  PolicyResult r = p.evaluate(attrs(0.94, 0.97, false));
  CHECK(r.verdict == Verdict::Pick);
  CHECK(std::string(r.reason_code) == "DEMO_POLICY_PASSED");
  CHECK(r.reason == "Apple meets configured picking criteria");
  CHECK(p.version() == "demo-1.0");
}

TEST_CASE("policy: valid SKIP reasons") {
  DemoThresholdPolicy p{PolicyConfig{}};
  CHECK(std::string(p.evaluate(attrs(0.50, 0.97, false)).reason_code) == "BELOW_RIPENESS_THRESHOLD");
  CHECK(std::string(p.evaluate(attrs(0.94, 0.60, false)).reason_code) == "LOW_DETECTION_CONFIDENCE");
  CHECK(std::string(p.evaluate(attrs(0.94, 0.97, true)).reason_code) == "DAMAGE_DETECTED");
  // Deterministic precedence: confidence, then damage, then ripeness.
  CHECK(std::string(p.evaluate(attrs(0.10, 0.10, true)).reason_code) == "LOW_DETECTION_CONFIDENCE");
  CHECK(std::string(p.evaluate(attrs(0.10, 0.99, true)).reason_code) == "DAMAGE_DETECTED");
}

TEST_CASE("policy: threshold boundaries are inclusive") {
  PolicyConfig c;
  c.min_ripeness_score = 0.80;
  c.min_detection_confidence = 0.85;
  DemoThresholdPolicy p{c};
  CHECK(p.evaluate(attrs(0.80, 0.85, false)).verdict == Verdict::Pick);
  CHECK(p.evaluate(attrs(0.7999999, 0.85, false)).verdict == Verdict::Skip);
  CHECK(p.evaluate(attrs(0.80, 0.8499999, false)).verdict == Verdict::Skip);
  CHECK(p.evaluate(attrs(1.0, 1.0, false)).verdict == Verdict::Pick);
}

TEST_CASE("policy: missing attributes never PICK") {
  DemoThresholdPolicy p{PolicyConfig{}};
  AppleAttributes a = attrs(0.95, 0.99, false);
  AppleAttributes no_ripe = a;
  no_ripe.ripeness_score = {};
  AppleAttributes no_conf = a;
  no_conf.detection_confidence = {};
  AppleAttributes no_damage = a;
  no_damage.damage_detected = {};
  for (const AppleAttributes& x : {no_ripe, no_conf, no_damage, AppleAttributes{}}) {
    PolicyResult r = p.evaluate(x);
    CHECK(r.verdict == Verdict::Skip);
    CHECK(std::string(r.reason_code) == "MISSING_OBSERVATION");
  }
  // Damage flag can be made optional by configuration.
  PolicyConfig c;
  c.require_damage_flag = false;
  CHECK(DemoThresholdPolicy{c}.evaluate(no_damage).verdict == Verdict::Pick);
}

TEST_CASE("policy: invalid confidence values never PICK") {
  DemoThresholdPolicy p{PolicyConfig{}};
  double bad[] = {-0.01, 1.01, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()};
  for (double v : bad) {
    CHECK(std::string(p.evaluate(attrs(0.95, v, false)).reason_code) == "INVALID_OBSERVATION");
    CHECK(std::string(p.evaluate(attrs(v, 0.95, false)).reason_code) == "INVALID_OBSERVATION");
  }
}

TEST_CASE("policy: configuration changes alter decisions") {
  PolicyConfig c;
  c.reject_damaged = false;
  c.min_ripeness_score = 0.5;
  c.version = "orchard-x-2";
  DemoThresholdPolicy p{c};
  CHECK(p.evaluate(attrs(0.6, 0.97, true)).verdict == Verdict::Pick);
  CHECK(p.version() == "orchard-x-2");
  CHECK(p.describe().find("ripe>=0.50") != std::string::npos);
}

TEST_CASE("policy: deterministic") {
  DemoThresholdPolicy p{PolicyConfig{}};
  for (int i = 0; i < 200; ++i) {
    double ripe = (i % 21) / 20.0, conf = ((i * 7) % 21) / 20.0;
    PolicyResult a = p.evaluate(attrs(ripe, conf, i % 3 == 0));
    PolicyResult b = p.evaluate(attrs(ripe, conf, i % 3 == 0));
    CHECK(a.verdict == b.verdict);
    CHECK(std::string(a.reason_code) == b.reason_code);
  }
}
