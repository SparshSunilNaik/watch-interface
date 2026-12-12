// Real loopback sockets: the desktop HTTP server/client adapters.
#include <doctest.h>

#include <httplib.h>

#include <ArduinoJson.h>

#include <chrono>
#include <thread>

#include "platform/desktop_platform.h"
#include "protocol/api_router.h"
#include "support.h"
#include "sync/sync_service.h"

using namespace elma;
using namespace elma::test;

TEST_CASE("network: camera request over loopback returns the watch decision") {
  Rig r("net-camera");
  // Real clock for this test (the server timestamps are compared).
  desktop::DesktopClock real;
  r.clock.wall = real.now_utc_ms();
  ApiRouter api(*r.core);
  desktop::HttplibServer server(api, 4096);
  REQUIRE(server.start("127.0.0.1", 18791));
  httplib::Client cli("http://127.0.0.1:18791");
  std::string body = R"({"schema_version":"1.0","event_id":"evt-n1","camera_id":"camera-001","apple_id":"apple-n1","observed_at":")" +
                     r.clock.iso() + R"(","attributes":{"ripeness_score":0.4,"detection_confidence":0.97,"damage_detected":false}})";
  auto res = cli.Post("/api/v1/camera/detections", body, "application/json");
  REQUIRE(res);
  CHECK(res->status == 200);
  JsonDocument d;
  deserializeJson(d, res->body);
  CHECK(d["decision"] == "SKIP");
  CHECK(d["reason_code"] == "BELOW_RIPENESS_THRESHOLD");
  // Oversized body is refused by the transport with the JSON error envelope.
  auto big = cli.Post("/api/v1/camera/detections", std::string(10000, 'x'), "application/json");
  REQUIRE(big);
  CHECK(big->status == 413);
  CHECK(big->body.find("PAYLOAD_TOO_LARGE") != std::string::npos);
  // Duplicate network request returns the same decision.
  auto again = cli.Post("/api/v1/camera/detections", body, "application/json");
  JsonDocument d2;
  deserializeJson(d2, again->body);
  CHECK(d2["decision_id"] == d["decision_id"]);
  CHECK(d2["replayed"] == true);
  server.stop();
}

TEST_CASE("network: client honours timeouts") {
  httplib::Server slow;
  slow.Post("/api/v1/devices/heartbeat", [](const httplib::Request&, httplib::Response& res) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1500));
    res.set_content("{}", "application/json");
  });
  REQUIRE(slow.bind_to_port("127.0.0.1", 18792));
  std::thread t([&] { slow.listen_after_bind(); });
  desktop::HttplibClient client;
  auto t0 = std::chrono::steady_clock::now();
  auto r = client.post_json("http://127.0.0.1:18792/api/v1/devices/heartbeat", "{}", {}, 300, 4096);
  auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
  CHECK_FALSE(r.transport_ok);
  CHECK(ms < 1200);
  // Connection refused is a transport failure too.
  auto refused = client.post_json("http://127.0.0.1:18799/x", "{}", {}, 300, 4096);
  CHECK_FALSE(refused.transport_ok);
  slow.stop();
  t.join();
}

TEST_CASE("network: watch sync against a real HTTP control-center stub") {
  int batches = 0;
  httplib::Server hub;
  hub.Post("/api/v1/devices/heartbeat", [](const httplib::Request&, httplib::Response& res) {
    res.set_content(R"({"status":"ok"})", "application/json");
  });
  hub.Post("/api/v1/harvest/batches", [&](const httplib::Request& req, httplib::Response& res) {
    ++batches;
    JsonDocument in, out;
    deserializeJson(in, req.body);
    out["batch_id"] = in["batch_id"];
    JsonArray acc = out["accepted"].to<JsonArray>();
    for (JsonVariant rec : in["records"].as<JsonArray>()) acc.add(rec["record_id"]);
    std::string s;
    serializeJson(out, s);
    res.set_content(s, "application/json");
  });
  REQUIRE(hub.bind_to_port("127.0.0.1", 18793));
  std::thread t([&] { hub.listen_after_bind(); });
  WatchConfig cfg;
  cfg.hub_base_url = "http://127.0.0.1:18793";
  Rig r("net-sync", cfg);
  for (int i = 0; i < 5; ++i) r.core->on_harvest(r.picked("h" + std::to_string(i), "a" + std::to_string(i), ""));
  desktop::HttplibClient client;
  SyncService sync(*r.core, client, r.clock);
  for (int i = 0; i < 5; ++i) {
    sync.step();
    r.clock.advance(2000);
  }
  CHECK(r.core->snapshot().pending == 0);
  CHECK(batches >= 1);
  hub.stop();
  t.join();
}
