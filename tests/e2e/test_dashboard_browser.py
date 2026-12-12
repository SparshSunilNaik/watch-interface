"""Browser test of the control-center dashboard (Playwright + Chromium) against
real processes fed by the camera simulator. Saves a screenshot artifact."""
from __future__ import annotations

import os
from pathlib import Path

import pytest

from elma_camera_sim.client import WatchClient
from elma_camera_sim.scenarios import Camera, run_scenario

from .stack import CAMERA_TOKEN, FRONTEND_DIST, ROOT, WATCH_EXE, Stack, wait_until

os.environ.setdefault("PLAYWRIGHT_BROWSERS_PATH", str(ROOT / ".tools" / "ms-playwright"))
playwright = pytest.importorskip("playwright.sync_api")

pytestmark = [
    pytest.mark.skipif(not WATCH_EXE.exists(), reason="watch simulator not built"),
    pytest.mark.skipif(not (FRONTEND_DIST / "index.html").exists(), reason="dashboard not built (npm run build)"),
]

ARTIFACTS = Path(os.environ.get("ELMA_TEST_ARTIFACTS", ROOT / ".demo" / "test-artifacts"))


def test_dashboard_shows_live_data(tmp_path):
    stack = Stack(tmp_path, frontend=True).start()
    cam = Camera(WatchClient(stack.watch_url, camera_id="camera-001", token=CAMERA_TOKEN), hub_admin_url=stack.cc_url,
                 heartbeat_s=0.5, speed=0.1)
    cam.start_heartbeats()
    try:
        res = run_scenario(cam, "demo", seed=42)
        assert res.counted == 4
        stack.wait_synced()
        wait_until(lambda: stack.cc_http.get("/api/v1/devices").json()["devices"][0]["heartbeat"]["camera"]["status"]
                   == "connected", 15, what="heartbeat with connected camera")
        with playwright.sync_playwright() as p:
            browser = p.chromium.launch()
            page = browser.new_page(viewport={"width": 1440, "height": 1000})
            errors: list[str] = []
            page.on("pageerror", lambda e: errors.append(str(e)))
            page.goto(stack.cc_url + "/")
            page.get_by_test_id("server-status").filter(has_text="Server ok").wait_for(timeout=10_000)
            kpi = page.locator(".kpi").first
            playwright.expect(kpi.locator(".kpi-value")).to_have_text("4", timeout=10_000)
            device = page.get_by_test_id("device-watch-e2e-01")
            playwright.expect(device).to_contain_text("Online")
            playwright.expect(device).to_contain_text("connected")
            playwright.expect(device).to_contain_text("SIMULATED")  # simulated battery is labelled
            playwright.expect(device).to_contain_text("counts match")
            rows = page.get_by_test_id("events-table").locator("tbody tr")
            playwright.expect(rows).to_have_count(4)
            playwright.expect(page.locator(".badge.dev")).to_have_count(1)
            playwright.expect(page.get_by_test_id("request-log")).to_contain_text("/api/v1/harvest/batches")

            ARTIFACTS.mkdir(parents=True, exist_ok=True)
            page.screenshot(path=str(ARTIFACTS / "dashboard.png"), full_page=True)

            # Outage toggle from the dashboard really refuses watch traffic.
            page.get_by_test_id("outage-toggle").click()
            playwright.expect(page.get_by_role("status")).to_contain_text("Simulated outage is ON")
            assert stack.cc_http.get("/admin/outage").json()["enabled"] is True
            wait_until(lambda: stack.watch_state()["control_center"]["status"] == "offline", 15,
                       what="watch sees outage")
            page.get_by_test_id("outage-toggle").click()
            playwright.expect(page.get_by_role("status")).to_have_count(0)
            assert errors == []
            browser.close()
    finally:
        cam.shutdown()
        cam.client.close()
        stack.stop()
