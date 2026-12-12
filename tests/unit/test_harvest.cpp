// Harvesting business rules, persistence and reliability of WatchCore + ledger.
#include <doctest.h>

#include <fstream>
#include <thread>

#include "support.h"

using namespace elma;
using namespace elma::test;
using S = HarvestOutcome::Status;

TEST_CASE("harvest: detection and PICK do not count; confirmation does") {
  Rig r("count");
  auto d = r.core->on_detection(r.detection("evt-1", "apple-1"));
  CHECK(d.decision.verdict == Verdict::Pick);
  CHECK(r.core->snapshot().counts.day == 0);
  CHECK(r.core->snapshot().counts.lifetime == 0);
  auto h = r.core->on_harvest(r.picked("evt-2", "apple-1", d.decision.decision_id));
  CHECK(h.status == S::Recorded);
  CHECK(h.decision == Verdict::Pick);
  CHECK_FALSE(h.policy_deviation);
  Snapshot s = r.core->snapshot();
  CHECK(s.counts.day == 1);
  CHECK(s.counts.session == 1);
  CHECK(s.counts.lifetime == 1);
  CHECK(s.pending == 1);
  CHECK(s.session.active);
  CHECK(s.session.origin == "auto");
}

TEST_CASE("harvest: duplicate confirmations never double count") {
  Rig r("dup");
  auto d = r.core->on_detection(r.detection("evt-1", "apple-1"));
  REQUIRE(r.core->on_harvest(r.picked("evt-2", "apple-1", d.decision.decision_id)).status == S::Recorded);
  auto again = r.core->on_harvest(r.picked("evt-2", "apple-1", d.decision.decision_id));
  CHECK(again.status == S::Duplicate);
  CHECK(again.duplicate_reason == "DUPLICATE_EVENT");
  auto other_event = r.core->on_harvest(r.picked("evt-3", "apple-1", d.decision.decision_id));
  CHECK(other_event.status == S::Duplicate);
  CHECK(other_event.duplicate_reason == "DUPLICATE_APPLE");
  CHECK(other_event.record_id == again.record_id);
  CHECK(r.core->snapshot().counts.day == 1);
}

TEST_CASE("harvest: repeated observations do not duplicate records") {
  Rig r("repeat");
  auto d1 = r.core->on_detection(r.detection("evt-1", "apple-1"));
  r.clock.advance(300);
  auto d2 = r.core->on_detection(r.detection("evt-2", "apple-1"));
  CHECK(d2.decision.repeat_observation);
  CHECK(d2.decision.decision_id != d1.decision.decision_id);
  // Exact retry of a detection event returns the same decision (idempotent).
  auto retry = r.core->on_detection(r.detection("evt-1", "apple-1"));
  CHECK(retry.replayed);
  CHECK(retry.decision.decision_id == d1.decision.decision_id);
  CHECK(r.core->snapshot().counts.lifetime == 0);
  REQUIRE(r.core->on_harvest(r.picked("evt-3", "apple-1", d2.decision.decision_id)).status == S::Recorded);
  // Seen again after harvest => SKIP, never a second record.
  r.clock.advance(300);
  auto after = r.core->on_detection(r.detection("evt-4", "apple-1"));
  CHECK(after.decision.verdict == Verdict::Skip);
  CHECK(after.decision.reason_code == "ALREADY_HARVESTED");
  CHECK(r.core->snapshot().counts.lifetime == 1);
}

TEST_CASE("harvest: pick after SKIP is recorded as a policy deviation") {
  Rig r("deviation");
  auto d = r.core->on_detection(r.detection("evt-1", "apple-1", 0.3));
  REQUIRE(d.decision.verdict == Verdict::Skip);
  auto h = r.core->on_harvest(r.picked("evt-2", "apple-1", d.decision.decision_id));
  CHECK(h.status == S::Recorded);
  CHECK(h.policy_deviation);
  CHECK(h.decision == Verdict::Skip);
  Snapshot s = r.core->snapshot();
  CHECK(s.counts.day == 1);
  CHECK(s.counts.day_deviations == 1);
  CHECK(s.confirmed_deviation);
}

TEST_CASE("harvest: unknown, inconsistent and low-confidence events") {
  Rig r("explicit");
  // Unknown decision id (e.g. watch restarted): still a physical pick.
  auto h = r.core->on_harvest(r.picked("evt-1", "apple-1", "dec-9999-000001"));
  CHECK(h.status == S::Recorded);
  CHECK_FALSE(h.decision_known);
  CHECK(h.decision == Verdict::Unknown);
  CHECK_FALSE(h.policy_deviation);
  // decision_id belonging to another apple => rejected, not counted.
  auto d = r.core->on_detection(r.detection("evt-2", "apple-2"));
  auto bad = r.core->on_harvest(r.picked("evt-3", "apple-3", d.decision.decision_id));
  CHECK(bad.status == S::Inconsistent);
  // Below the minimum confirmation confidence => acknowledged, not counted.
  auto low = r.core->on_harvest(r.picked("evt-4", "apple-2", d.decision.decision_id, 0.2));
  CHECK(low.status == S::NotCounted);
  CHECK(r.core->snapshot().counts.day == 1);
  // No decision id at all: the latest decision for the apple is used.
  auto implicit = r.core->on_harvest(r.picked("evt-5", "apple-2", ""));
  CHECK(implicit.status == S::Recorded);
  CHECK(implicit.decision_known);
  CHECK(implicit.decision == Verdict::Pick);
}

TEST_CASE("harvest: out-of-order and stale observations do not corrupt state") {
  Rig r("order");
  Detection newer = r.detection("evt-new", "apple-1");
  Detection older = r.detection("evt-old", "apple-1");
  older.observed_at_ms -= 2000;
  older.observed_at = r.clock.iso(-2000);
  auto n = r.core->on_detection(newer);
  REQUIRE(n.displayed);
  auto o = r.core->on_detection(older);  // delayed message arrives late
  CHECK(o.decision.reason_code == "SUPERSEDED_OBSERVATION");
  CHECK_FALSE(o.displayed);
  CHECK(r.core->snapshot().decision.decision_id == n.decision.decision_id);
  // Very old observation => SKIP, not shown.
  Detection stale = r.detection("evt-stale", "apple-2");
  stale.observed_at_ms -= 60000;
  auto st = r.core->on_detection(stale);
  CHECK(st.decision.reason_code == "STALE_OBSERVATION");
  CHECK_FALSE(st.displayed);
  // Confirmation arriving before any detection is still a valid physical pick.
  auto early = r.core->on_harvest(r.picked("evt-h", "apple-9", ""));
  CHECK(early.status == S::Recorded);
  CHECK(early.decision == Verdict::Unknown);
  auto late = r.core->on_detection(r.detection("evt-late", "apple-9"));
  CHECK(late.decision.reason_code == "ALREADY_HARVESTED");
  CHECK(r.core->snapshot().counts.lifetime == 1);
}

TEST_CASE("harvest: stale decision handling (TTL and camera loss)") {
  Rig r("ttl");
  r.core->on_detection(r.detection("evt-1", "apple-1"));
  CHECK(r.core->snapshot().decision_active);
  for (int i = 0; i < 11; ++i) {
    r.clock.advance(1000);
    r.core->on_camera_heartbeat("camera-001", false, "");
  }
  Snapshot s = r.core->snapshot();
  CHECK_FALSE(s.decision_active);
  CHECK(s.last_clear == DecisionClear::Expired);
  CHECK(s.camera == CameraLink::Connected);
  r.core->on_detection(r.detection("evt-2", "apple-2"));
  r.clock.advance(6000);  // camera silent > 5 s
  s = r.core->snapshot();
  CHECK(s.camera == CameraLink::Lost);
  CHECK_FALSE(s.decision_active);
  CHECK(s.last_clear == DecisionClear::CameraLost);
}

TEST_CASE("harvest: session transitions") {
  Rig r("sessions");
  CHECK(r.core->current_session().status == SessionOutcome::Status::NotFound);
  auto s1 = r.core->start_session("block A", "api");
  REQUIRE(s1.status == SessionOutcome::Status::Ok);
  CHECK(r.core->start_session("x", "api").status == SessionOutcome::Status::Conflict);
  auto d = r.core->on_detection(r.detection("e1", "a1"));
  r.core->on_harvest(r.picked("h1", "a1", d.decision.decision_id));
  r.core->on_harvest(r.picked("h2", "a2", ""));
  CHECK(r.core->snapshot().counts.session == 2);
  auto end = r.core->end_session(s1.session.id);
  CHECK(end.status == SessionOutcome::Status::Ok);
  CHECK(end.counts.session == 2);
  CHECK(r.core->end_session(s1.session.id).status == SessionOutcome::Status::NotActive);
  CHECK(r.core->end_session("ses-unknown").status == SessionOutcome::Status::NotFound);
  auto s2 = r.core->start_session("", "button");
  REQUIRE(s2.status == SessionOutcome::Status::Ok);
  CHECK(s2.session.id != s1.session.id);
  CHECK(r.core->snapshot().counts.session == 0);
  r.core->on_harvest(r.picked("h3", "a3", ""));
  CHECK(r.core->snapshot().counts.session == 1);
  CHECK(r.core->snapshot().counts.day == 3);
}

TEST_CASE("harvest: daily totals roll over at the reporting-day boundary") {
  WatchConfig cfg;
  cfg.reporting_utc_offset_min = 60;  // UTC+1
  Rig r("daily", cfg);
  parse_rfc3339_ms("2026-12-12T22:30:00Z", r.clock.wall);  // 23:30 local
  r.core->on_harvest(r.picked("h1", "a1", ""));
  CHECK(r.core->snapshot().reporting_day == "2026-12-12");
  CHECK(r.core->snapshot().counts.day == 1);
  r.clock.advance(60 * 60 * 1000);  // 00:30 local next day
  Snapshot s = r.core->snapshot();
  CHECK(s.reporting_day == "2026-12-13");
  CHECK(s.counts.day == 0);
  CHECK(s.counts.lifetime == 1);
  r.core->on_harvest(r.picked("h2", "a2", ""));
  CHECK(r.core->snapshot().counts.day == 1);
}

TEST_CASE("harvest: totals, queue and session survive restart") {
  Rig r("restart");
  auto d = r.core->on_detection(r.detection("e1", "a1", 0.2));
  r.core->on_harvest(r.picked("h1", "a1", d.decision.decision_id));
  r.core->on_harvest(r.picked("h2", "a2", ""));
  std::string session = r.core->snapshot().session.id;
  std::string first_decision = d.decision.decision_id;
  r.boot();  // simulated power cycle
  Snapshot s = r.core->snapshot();
  CHECK(s.storage_ok);
  CHECK(s.counts.day == 2);
  CHECK(s.counts.lifetime == 2);
  CHECK(s.counts.day_deviations == 1);
  CHECK(s.pending == 2);
  CHECK(s.session.active);
  CHECK(s.session.id == session);
  CHECK(s.counts.session == 2);
  // Duplicates are still detected after restart.
  CHECK(r.core->on_harvest(r.picked("h1", "a1", "")).status == S::Duplicate);
  // Decision ids never repeat across boots.
  auto d2 = r.core->on_detection(r.detection("e9", "a9"));
  CHECK(d2.decision.decision_id != first_decision);
}

TEST_CASE("harvest: torn final line is repaired without losing records") {
  Rig r("torn");
  r.core->on_harvest(r.picked("h1", "a1", ""));
  r.core->on_harvest(r.picked("h2", "a2", ""));
  {
    std::ofstream f(r.dir + "/records.log", std::ios::app | std::ios::binary);
    f << "{\"seq\":3,\"record_id\":\"watch-test-r0000003\",\"apple";  // power cut mid-write
  }
  r.boot();
  Snapshot s = r.core->snapshot();
  CHECK(s.storage_ok);
  CHECK(s.counts.lifetime == 2);
  CHECK(s.boot_diagnostics.find("repaired") != std::string::npos);
  CHECK(r.core->on_harvest(r.picked("h3", "a3", "")).status == S::Recorded);
  r.boot();
  CHECK(r.core->snapshot().counts.lifetime == 3);
}

TEST_CASE("harvest: storage capacity is enforced explicitly, never by dropping records") {
  WatchConfig cfg;
  cfg.max_records = 4;
  cfg.compact_after_acks = 2;
  Rig r("capacity", cfg);
  for (int i = 0; i < 4; ++i)
    CHECK(r.core->on_harvest(r.picked("h" + std::to_string(i), "a" + std::to_string(i), "")).status == S::Recorded);
  auto full = r.core->on_harvest(r.picked("h9", "a9", ""));
  CHECK(full.status == S::StorageFull);
  CHECK(r.core->snapshot().storage_full);
  CHECK(r.core->snapshot().counts.lifetime == 4);
  // Once the control center acknowledges records, compaction frees space.
  SyncBatch b;
  REQUIRE(r.core->sync_take_batch(10, b));
  std::vector<std::string> ids;
  for (auto& rec : b.records) ids.push_back(rec.record_id);
  r.core->sync_complete(ids, {});
  CHECK_FALSE(r.core->snapshot().storage_full);
  CHECK(r.core->on_harvest(r.picked("h9", "a9", "")).status == S::Recorded);
  Snapshot s = r.core->snapshot();
  CHECK(s.counts.lifetime == 5);
  CHECK(s.counts.day == 5);
  CHECK(s.counts.session == 5);
  CHECK(s.pending == 1);
  r.boot();  // archived counters persist
  s = r.core->snapshot();
  CHECK(s.counts.lifetime == 5);
  CHECK(s.counts.day == 5);
  CHECK(s.counts.session == 5);
  CHECK(s.pending == 1);
}

TEST_CASE("harvest: compaction keeps counts across many synced records") {
  WatchConfig cfg;
  cfg.max_records = 50;
  cfg.compact_after_acks = 10;
  cfg.retain_acked_records = 5;
  Rig r("compaction", cfg);
  for (int i = 0; i < 120; ++i) {
    REQUIRE(r.core->on_harvest(r.picked("h" + std::to_string(i), "a" + std::to_string(i), "")).status == S::Recorded);
    if (i % 7 == 6) {
      SyncBatch b;
      while (r.core->sync_take_batch(20, b)) {
        std::vector<std::string> ids;
        for (auto& rec : b.records) ids.push_back(rec.record_id);
        r.core->sync_complete(ids, {});
      }
    }
  }
  Snapshot s = r.core->snapshot();
  CHECK(s.counts.lifetime == 120);
  CHECK(s.records_retained <= 50);
  r.boot();
  s = r.core->snapshot();
  CHECK(s.counts.lifetime == 120);
  CHECK(s.counts.day == 120);
  CHECK(s.counts.session == 120);
}

TEST_CASE("harvest: concurrent events from several threads") {
  Rig r("concurrent");
  std::vector<std::thread> threads;
  for (int t = 0; t < 8; ++t)
    threads.emplace_back([&r, t] {
      for (int i = 0; i < 50; ++i) {
        // Every apple is confirmed by two threads: exactly one must count.
        int apple = (t / 2) * 50 + i;
        HarvestEvent e = r.picked("h-" + std::to_string(apple) + "-" + std::to_string(t % 2),
                                  "a-" + std::to_string(apple), "");
        r.core->on_harvest(e);
        r.core->on_camera_heartbeat("camera-001", false, "");
        (void)r.core->snapshot();
      }
    });
  for (auto& th : threads) th.join();
  CHECK(r.core->snapshot().counts.lifetime == 200);
  r.boot();
  CHECK(r.core->snapshot().counts.lifetime == 200);
}
