// Control-center synchronisation: batches, acknowledgements, retries.
#include <doctest.h>

#include <ArduinoJson.h>

#include "support.h"
#include "sync/sync_service.h"

using namespace elma;
using namespace elma::test;

namespace {

hal::HttpClientResult ok(const std::string& body, int status = 200) {
  hal::HttpClientResult r;
  r.transport_ok = true;
  r.status = status;
  r.body = body;
  return r;
}

hal::HttpClientResult down() {
  hal::HttpClientResult r;
  r.error = "connection refused";
  return r;
}

// A responder that behaves like a correct control center.
std::function<hal::HttpClientResult(const FakeHttp::Req&)> good_hub(std::vector<std::string>* received = nullptr) {
  return [received](const FakeHttp::Req& q) {
    if (q.url.find("/heartbeat") != std::string::npos) return ok("{\"status\":\"ok\"}");
    JsonDocument doc;
    deserializeJson(doc, q.body);
    JsonDocument ack;
    ack["schema_version"] = "1.0";
    ack["batch_id"] = doc["batch_id"];
    JsonArray acc = ack["accepted"].to<JsonArray>();
    for (JsonVariant rec : doc["records"].as<JsonArray>()) {
      acc.add(rec["record_id"]);
      if (received) received->push_back(rec["record_id"].as<std::string>());
    }
    std::string out;
    serializeJson(ack, out);
    return ok(out);
  };
}

void pick(Rig& r, int n, int start = 0) {
  for (int i = start; i < start + n; ++i) r.core->on_harvest(r.picked("h" + std::to_string(i), "a" + std::to_string(i), ""));
}

void run(SyncService& s, Rig& r, int steps) {
  for (int i = 0; i < steps; ++i) {
    s.step();
    r.clock.advance(200);
  }
}

}  // namespace

TEST_CASE("sync: batches are delivered and acknowledged") {
  Rig r("sync-basic");
  FakeHttp http;
  std::vector<std::string> received;
  http.responder = good_hub(&received);
  SyncService sync(*r.core, http, r.clock);
  pick(r, 45);
  CHECK(r.core->snapshot().pending == 45);
  run(sync, r, 10);
  Snapshot s = r.core->snapshot();
  CHECK(s.pending == 0);
  CHECK(s.hub == HubLink::Connected);
  CHECK(received.size() == 45);
  // Bounded batches of at most 20 records.
  int batches = 0;
  for (auto& q : http.requests)
    if (q.url.find("/harvest/batches") != std::string::npos) {
      ++batches;
      JsonDocument doc;
      deserializeJson(doc, q.body);
      CHECK(doc["records"].size() <= 20);
      CHECK(doc["device_id"] == "watch-test");
      CHECK(doc["schema_version"] == "1.0");
    }
  CHECK(batches == 3);
  // Auth header sent when a token is configured; absent otherwise.
  bool saw_auth = false;
  for (auto& h : http.requests[0].headers) saw_auth |= h.name == "Authorization";
  CHECK_FALSE(saw_auth);
}

TEST_CASE("sync: partial acknowledgement keeps the rest queued") {
  Rig r("sync-partial");
  FakeHttp http;
  http.responder = [](const FakeHttp::Req& q) {
    if (q.url.find("/heartbeat") != std::string::npos) return ok("{}");
    JsonDocument doc;
    deserializeJson(doc, q.body);
    JsonDocument ack;
    ack["batch_id"] = doc["batch_id"];
    JsonArray acc = ack["accepted"].to<JsonArray>();
    acc.add(doc["records"][0]["record_id"]);  // only the first one
    ack["duplicates"].to<JsonArray>().add(doc["records"][1]["record_id"]);
    JsonObject rej = ack["rejected"].to<JsonArray>().add<JsonObject>();
    rej["record_id"] = doc["records"][2]["record_id"];
    rej["code"] = "SCHEMA";
    ack["rejected"].as<JsonArray>().add<JsonObject>()["record_id"] = "watch-test-r9999999";  // not in batch: ignored
    std::string out;
    serializeJson(ack, out);
    return ok(out);
  };
  SyncService sync(*r.core, http, r.clock);
  pick(r, 4);
  sync.step();  // heartbeat + first batch
  Snapshot s = r.core->snapshot();
  CHECK(s.pending == 1);   // 4 - accepted - duplicate - rejected
  CHECK(s.rejected == 1);  // kept, retried after restart
  r.boot();
  CHECK(r.core->snapshot().pending == 2);  // rejected record is queued again after restart
}

TEST_CASE("sync: malformed acknowledgements never mark records as synced") {
  Rig r("sync-malformed");
  FakeHttp http;
  SyncService sync(*r.core, http, r.clock);
  pick(r, 3);
  http.responses = {ok("{}"), ok("not json"),
                    ok("{}"), ok("{\"batch_id\":\"wrong-batch\",\"accepted\":[]}"),
                    ok("{}"), ok("{\"accepted\":\"nope\"}"),
                    ok("{}"), ok("{\"error\":\"x\"}", 422)};
  for (int i = 0; i < 4; ++i) {
    sync.step();
    CHECK(r.core->snapshot().pending == 3);
    r.clock.advance(60000);
  }
  CHECK(r.core->snapshot().hub == HubLink::Offline);
  CHECK_FALSE(r.core->snapshot().sync_in_progress);
}

TEST_CASE("sync: unreachable hub => bounded exponential backoff; recovery uploads the queue") {
  WatchConfig cfg;
  cfg.backoff_min_ms = 1000;
  cfg.backoff_max_ms = 8000;
  Rig r("sync-backoff", cfg);
  FakeHttp http;
  http.responder = [](const FakeHttp::Req&) { return down(); };
  SyncService sync(*r.core, http, r.clock);
  pick(r, 5);
  std::vector<uint32_t> backoffs;
  for (int i = 0; i < 8; ++i) {
    sync.step();
    backoffs.push_back(sync.current_backoff_ms());
    r.clock.advance(10000);
  }
  CHECK(backoffs[0] == 1000);
  CHECK(backoffs[1] == 2000);
  CHECK(backoffs[2] == 4000);
  CHECK(backoffs[3] == 8000);
  CHECK(backoffs[7] == 8000);  // capped
  Snapshot s = r.core->snapshot();
  CHECK(s.hub == HubLink::Offline);
  CHECK(s.retry_in_ms >= 6400);
  CHECK(s.retry_in_ms <= 9600);
  // Harvesting continues while offline.
  auto d = r.core->on_detection(r.detection("ev", "a-offline"));
  CHECK(d.decision.verdict == Verdict::Pick);
  pick(r, 3, 100);
  CHECK(r.core->snapshot().pending == 8);
  // Hub comes back.
  std::vector<std::string> got;
  http.responder = good_hub(&got);
  run(sync, r, 60);
  CHECK(r.core->snapshot().pending == 0);
  CHECK(got.size() == 8);
  CHECK(r.core->snapshot().hub == HubLink::Connected);
}

TEST_CASE("sync: authentication failure is reported distinctly") {
  WatchConfig cfg;
  cfg.hub_token = "secret-token";
  Rig r("sync-auth", cfg);
  FakeHttp http;
  http.responder = [](const FakeHttp::Req&) { return ok("{\"error\":\"denied\"}", 401); };
  SyncService sync(*r.core, http, r.clock);
  pick(r, 1);
  sync.step();
  CHECK(r.core->snapshot().hub == HubLink::AuthError);
  bool saw = false;
  for (auto& h : http.requests[0].headers) saw |= (h.name == "Authorization" && h.value == "Bearer secret-token");
  CHECK(saw);
}

TEST_CASE("sync: no hub configured => sync disabled, records kept") {
  WatchConfig cfg;
  cfg.hub_base_url = "";
  Rig r("sync-off", cfg);
  r.cfg.hub_base_url = "";
  r.boot();
  FakeHttp http;
  SyncService sync(*r.core, http, r.clock);
  pick(r, 2);
  sync.step();
  CHECK(http.requests.empty());
  CHECK(r.core->snapshot().hub == HubLink::NotConfigured);
  CHECK(r.core->snapshot().pending == 2);
}

TEST_CASE("sync: heartbeat describes the watch") {
  Rig r("sync-hb");
  pick(r, 2);
  r.core->on_camera_heartbeat("camera-007", false, "");
  Snapshot s = r.core->snapshot();
  JsonDocument doc;
  REQUIRE_FALSE(deserializeJson(doc, SyncService::heartbeat_body(s)));
  CHECK(doc["device_id"] == "watch-test");
  CHECK(doc["camera"]["status"] == "connected");
  CHECK(doc["camera"]["camera_id"] == "camera-007");
  CHECK(doc["totals"]["today"] == 2);
  CHECK(doc["sync"]["pending"] == 2);
  CHECK(doc["battery"]["simulated"] == true);
  CHECK(doc["session"]["active"] == true);
}

TEST_CASE("sync: a heartbeat follows promptly once the queue is drained") {
  Rig r("sync-hb-drain");
  FakeHttp http;
  http.responder = good_hub();
  SyncService sync(*r.core, http, r.clock);
  run(sync, r, 3);  // initial heartbeat; queue empty
  pick(r, 2);
  http.requests.clear();
  run(sync, r, 10);  // 2 s: past the 1.5 s batch interval, well inside the 5 s heartbeat interval
  REQUIRE(http.requests.size() >= 2);
  CHECK(http.requests[0].url.find("/harvest/batches") != std::string::npos);
  JsonDocument doc;
  bool found = false;
  for (auto& q : http.requests)
    if (q.url.find("/devices/heartbeat") != std::string::npos) {
      REQUIRE_FALSE(deserializeJson(doc, q.body));
      CHECK(doc["sync"]["pending"].as<int>() == 0);
      found = true;
      break;
    }
  CHECK(found);
}
