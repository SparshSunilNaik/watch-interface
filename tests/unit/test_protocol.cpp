// Codec validation and the HTTP API router (transport independent).
#include <doctest.h>

#include <ArduinoJson.h>

#include "protocol/api_router.h"
#include "protocol/codec.h"
#include "support.h"

using namespace elma;
using namespace elma::test;

namespace {

std::string detection_json(const std::string& extra_attrs = "", const std::string& top = "",
                           const std::string& when = "2026-12-12T09:00:00Z") {
  return std::string(R"({"schema_version":"1.0","event_id":"evt-0001","camera_id":"camera-001","apple_id":"apple-0042",)") +
         "\"observed_at\":\"" + when + "\"," + top +
         R"("attributes":{"ripeness_score":0.94,"detection_confidence":0.97,"damage_detected":false,"variety":"unknown")" +
         extra_attrs + "}}";
}

HttpResponse call(ApiRouter& r, const std::string& method, const std::string& path, const std::string& body = "",
                  const std::string& auth = "") {
  HttpRequest q;
  q.method = method;
  q.path = path;
  q.body = body;
  q.authorization = auth;
  q.content_type = "application/json";
  return r.handle(q);
}

JsonDocument parse(const HttpResponse& r) {
  JsonDocument d;
  deserializeJson(d, r.body);
  return d;
}

}  // namespace

TEST_CASE("codec: valid detection") {
  Detection d;
  codec::ParseError e;
  REQUIRE(codec::parse_detection(detection_json(), d, e));
  CHECK(d.apple_id == "apple-0042");
  CHECK(d.attributes.ripeness_score.value == doctest::Approx(0.94));
  CHECK(d.attributes.damage_detected.has);
  // Unknown ATTRIBUTE keys are allowed (vision model evolution).
  REQUIRE(codec::parse_detection(detection_json(R"(,"stem_present":true)"), d, e));
}

TEST_CASE("codec: invalid detections are rejected with a field path") {
  struct Case {
    std::string body;
    const char* code;
    const char* field;
  };
  std::vector<Case> cases = {
      {"", "EMPTY_BODY", ""},
      {"{not json", "MALFORMED_JSON", ""},
      {"[1,2]", "MALFORMED_JSON", ""},
      {R"({"event_id":"e"})", "VALIDATION_FAILED", "schema_version"},
      {detection_json("", R"("unexpected":1,)"), "UNKNOWN_FIELD", "unexpected"},
      {R"({"schema_version":"2.0"})", "UNSUPPORTED_SCHEMA_VERSION", "schema_version"},
      {detection_json("", "", "yesterday"), "VALIDATION_FAILED", "observed_at"},
      {R"({"schema_version":"1.0","event_id":"has space","camera_id":"c","apple_id":"a","observed_at":"2026-12-12T09:00:00Z","attributes":{}})",
       "VALIDATION_FAILED", "event_id"},
      {R"({"schema_version":"1.0","event_id":"e","camera_id":"c","apple_id":"a","observed_at":"2026-12-12T09:00:00Z"})",
       "VALIDATION_FAILED", "attributes"},
      {R"({"schema_version":"1.0","event_id":"e","camera_id":"c","apple_id":"a","observed_at":"2026-12-12T09:00:00Z","attributes":{"ripeness_score":"high"}})",
       "VALIDATION_FAILED", "attributes.ripeness_score"},
      {R"({"schema_version":"1.0","event_id":"e","camera_id":"c","apple_id":"a","observed_at":"2026-12-12T09:00:00Z","attributes":{"damage_detected":"no"}})",
       "VALIDATION_FAILED", "attributes.damage_detected"},
  };
  for (auto& c : cases) {
    Detection d;
    codec::ParseError e;
    CHECK_FALSE(codec::parse_detection(c.body, d, e));
    CHECK_MESSAGE(e.code == c.code, c.body);
    CHECK_MESSAGE(e.field == c.field, c.body);
  }
}

TEST_CASE("codec: harvest events") {
  HarvestEvent h;
  codec::ParseError e;
  std::string ok = R"({"schema_version":"1.0","event_id":"evt-2","camera_id":"camera-001","apple_id":"apple-0042","decision_id":"dec-1","event_type":"apple.picked","occurred_at":"2026-12-12T09:00:04Z","confirmation_confidence":0.98})";
  REQUIRE(codec::parse_harvest_event(ok, h, e));
  CHECK(h.decision_id == "dec-1");
  std::string null_decision = ok;
  null_decision.replace(null_decision.find("\"dec-1\""), 7, "null");
  REQUIRE(codec::parse_harvest_event(null_decision, h, e));
  CHECK(h.decision_id.empty());
  std::string dropped = ok;
  dropped.replace(dropped.find("apple.picked"), 12, "apple.dropped");
  CHECK_FALSE(codec::parse_harvest_event(dropped, h, e));
  CHECK(e.code == "UNSUPPORTED_EVENT_TYPE");
  std::string conf = ok;
  conf.replace(conf.find("0.98"), 4, "1.50");
  CHECK_FALSE(codec::parse_harvest_event(conf, h, e));
  CHECK(e.field == "confirmation_confidence");
}

TEST_CASE("codec: record round trip and batch acknowledgements") {
  HarvestRecord r;
  r.record_id = "watch-1-r0000007";
  r.harvest_event_id = "evt-2";
  r.camera_id = "camera-001";
  r.apple_id = "apple-0042";
  r.decision_id = "dec-1";
  r.decision = Verdict::Skip;
  r.policy_deviation = true;
  r.occurred_at = "2026-12-12T09:00:04Z";
  r.received_at_ms = 1797066004000;
  r.session_id = "ses-1";
  r.reporting_day = "2026-12-12";
  r.attributes.ripeness_score.set(0.5);
  HarvestRecord back;
  uint32_t seq = 0;
  REQUIRE(codec::parse_record_json(codec::record_json(r, 7), back, seq));
  CHECK(seq == 7);
  CHECK(back.decision == Verdict::Skip);
  CHECK(back.policy_deviation);
  CHECK(back.attributes.ripeness_score.value == doctest::Approx(0.5));
  CHECK_FALSE(back.attributes.detection_confidence.has);
  codec::BatchAck ack;
  std::string err;
  CHECK(codec::parse_batch_ack(R"({"batch_id":"b1","accepted":["x"],"duplicates":["y"],"rejected":[{"record_id":"z","code":"BAD"}]})", ack, err));
  CHECK(ack.rejected[0].code == "BAD");
  CHECK_FALSE(codec::parse_batch_ack(R"({"batch_id":"b1","accepted":[1]})", ack, err));
  CHECK_FALSE(codec::parse_batch_ack("<html>", ack, err));
}

TEST_CASE("router: camera flow over the API") {
  Rig r("router");
  ApiRouter api(*r.core);
  std::string body = detection_json("", "", r.clock.iso());
  HttpResponse d = call(api, "POST", "/api/v1/camera/detections", body);
  REQUIRE(d.status == 200);
  JsonDocument dec = parse(d);
  CHECK(dec["decision"] == "PICK");
  CHECK(dec["reason_code"] == "DEMO_POLICY_PASSED");
  CHECK(dec["policy_version"] == "demo-1.0");
  std::string id = dec["decision_id"].as<std::string>();
  // Retrieval of a previous decision.
  HttpResponse g = call(api, "GET", "/api/v1/camera/decisions/" + id);
  CHECK(g.status == 200);
  CHECK(parse(g)["decision_id"] == id);
  CHECK(call(api, "GET", "/api/v1/camera/decisions/dec-0000-999999").status == 404);
  // Harvest event: 201 first, 200 duplicate.
  std::string h = R"({"schema_version":"1.0","event_id":"evt-2","camera_id":"camera-001","apple_id":"apple-0042","decision_id":")" + id +
                  R"(","event_type":"apple.picked","occurred_at":")" + r.clock.iso() + R"(","confirmation_confidence":0.98})";
  HttpResponse a1 = call(api, "POST", "/api/v1/camera/harvest-events", h);
  CHECK(a1.status == 201);
  CHECK(parse(a1)["counted"] == true);
  CHECK(parse(a1)["totals"]["today"] == 1);
  HttpResponse a2 = call(api, "POST", "/api/v1/camera/harvest-events", h);
  CHECK(a2.status == 200);
  CHECK(parse(a2)["status"] == "duplicate");
  CHECK(parse(a2)["totals"]["today"] == 1);
  // Summary and state.
  CHECK(parse(call(api, "GET", "/api/v1/harvest/summary"))["totals"]["today"] == 1);
  JsonDocument st = parse(call(api, "GET", "/api/v1/watch/state"));
  CHECK(st["camera"]["status"] == "connected");
  CHECK(st["sync"]["pending"] == 1);
}

TEST_CASE("router: error handling") {
  Rig r("router-errors");
  ApiRouter api(*r.core);
  CHECK(call(api, "GET", "/nope").status == 404);
  CHECK(call(api, "GET", "/api/v1/camera/detections").status == 405);
  CHECK(call(api, "POST", "/api/v1/camera/detections", "{").status == 400);
  CHECK(call(api, "POST", "/api/v1/camera/detections", R"({"schema_version":"1.0"})").status == 422);
  HttpResponse big = call(api, "POST", "/api/v1/camera/detections", std::string(5000, ' '));
  CHECK(big.status == 413);
  HttpRequest q;
  q.method = "POST";
  q.path = "/api/v1/camera/detections";
  q.body = detection_json();
  q.content_type = "text/plain";
  CHECK(api.handle(q).status == 415);
  JsonDocument e = parse(call(api, "POST", "/api/v1/camera/detections", "{"));
  CHECK(e["error"]["code"] == "MALFORMED_JSON");
  CHECK(e["schema_version"] == "1.0");
  CHECK(r.core->snapshot().invalid_requests == 3);  // two malformed + one 422
}

TEST_CASE("router: optional bearer token for cameras") {
  WatchConfig cfg;
  cfg.camera_token = "cam-secret";
  Rig r("router-auth", cfg);
  ApiRouter api(*r.core);
  CHECK(call(api, "GET", "/health").status == 200);  // health stays open
  CHECK(call(api, "GET", "/api/v1/watch/state").status == 401);
  CHECK(call(api, "GET", "/api/v1/watch/state", "", "Bearer wrong").status == 401);
  CHECK(call(api, "GET", "/api/v1/watch/state", "", "Bearer cam-secret").status == 200);
}

TEST_CASE("router: sessions and heartbeat") {
  Rig r("router-sessions");
  ApiRouter api(*r.core);
  HttpResponse s = call(api, "POST", "/api/v1/sessions", R"({"schema_version":"1.0","label":"Block A"})");
  REQUIRE(s.status == 201);
  std::string id = parse(s)["session"]["session_id"].as<std::string>();
  CHECK(call(api, "POST", "/api/v1/sessions", "").status == 409);
  CHECK(call(api, "GET", "/api/v1/sessions/current").status == 200);
  HttpResponse end = call(api, "POST", "/api/v1/sessions/" + id + "/end");
  CHECK(end.status == 200);
  CHECK(parse(end)["session"]["active"] == false);
  CHECK(call(api, "POST", "/api/v1/sessions/" + id + "/end").status == 409);
  CHECK(call(api, "POST", "/api/v1/sessions/ses-nope/end").status == 404);
  std::string hb = R"({"schema_version":"1.0","camera_id":"camera-001","sent_at":")" + r.clock.iso() +
                   R"(","status":"tracking","tracking_apple_id":"apple-7"})";
  HttpResponse h = call(api, "POST", "/api/v1/camera/heartbeat", hb);
  CHECK(h.status == 200);
  CHECK(parse(h)["camera_timeout_ms"] == 5000);
  CHECK(r.core->snapshot().tracking);
  // Heartbeat expiry => camera disconnected.
  r.clock.advance(5100);
  CHECK(parse(call(api, "GET", "/api/v1/watch/state"))["camera"]["status"] == "disconnected");
}
