"""Browser tests for the GitHub Pages showcase site.

Run against a local production preview (npm run build && npm run preview) or the
deployed site:

    SITE_URL=http://127.0.0.1:4173/watch-interface/ python -m pytest site/tests -q
    SITE_URL=https://sparshsunilnaik.github.io/watch-interface/ python -m pytest site/tests -q

Uses installed Google Chrome by default (SITE_BROWSER_CHANNEL), because the
H.264 videos need a browser with proprietary codecs.
"""
from __future__ import annotations

import json
import os
import re
from pathlib import Path

import httpx
import pytest

playwright = pytest.importorskip("playwright.sync_api")
expect = playwright.expect

SITE_URL = os.environ.get("SITE_URL", "http://127.0.0.1:4173/watch-interface/")
CHANNEL = os.environ.get("SITE_BROWSER_CHANNEL", "chrome")
CHECK_LINKS = os.environ.get("SITE_CHECK_LINKS", "1") == "1"
SITE = Path(__file__).resolve().parents[1]
ROOT = SITE.parent
SECTIONS = ["top", "workflow", "film", "simulator", "walkthrough", "architecture", "reliability", "handover"]
WIDTHS = [(375, 812), (768, 1024), (1440, 900), (1920, 1080)]


@pytest.fixture(scope="session")
def browser():
    with playwright.sync_playwright() as p:
        b = p.chromium.launch(channel=CHANNEL or None)
        yield b
        b.close()


def open_page(browser, width=1440, height=900, **ctx):
    context = browser.new_context(viewport={"width": width, "height": height}, **ctx)
    page = context.new_page()
    problems: list[str] = []
    page.on("console", lambda m: m.type == "error" and problems.append(f"console: {m.text}"))
    page.on("pageerror", lambda e: problems.append(f"pageerror: {e}"))
    # A media element aborts its range request once it has what it needs (preload="metadata").
    page.on("requestfailed", lambda r: (r.resource_type == "media" and "ERR_ABORTED" in (r.failure or ""))
            or problems.append(f"failed: {r.url} {r.failure}"))
    page.on("response", lambda r: r.status >= 400 and problems.append(f"HTTP {r.status}: {r.url}"))
    page.goto(SITE_URL, wait_until="networkidle")
    return page, problems


def scroll_through(page):
    page.evaluate("""async () => {
        for (let y = 0; y < document.body.scrollHeight; y += Math.round(innerHeight * 0.7)) {
            scrollTo(0, y); await new Promise(r => setTimeout(r, 120)); }
        scrollTo(0, document.body.scrollHeight); await new Promise(r => setTimeout(r, 300)); }""")


# ---------------------------------------------------------------- content

def test_sections_copy_and_metadata(browser):
    page, problems = open_page(browser)
    assert page.title() == "Elma Harvesting Watch · Software demonstration"
    assert page.locator('meta[name="description"]').get_attribute("content")
    og = page.locator('meta[property="og:image"]').get_attribute("content")
    assert og.endswith("/watch-interface/og.png")
    for sid in SECTIONS:
        expect(page.locator(f"#{sid}")).to_have_count(1)
    expect(page.locator("h1")).to_have_text("Every apple. Every decision. Accounted for.")
    expect(page.locator(".hero .eyebrow")).to_have_text("ELMA / FIELD TECHNOLOGY")
    expect(page.get_by_role("link", name="Watch the Demo")).to_have_attribute("href", "#film")
    expect(page.get_by_role("link", name="Explore the System")).to_have_attribute("href", "#workflow")
    expect(page.locator("#film h2")).to_have_text("The Vision")
    expect(page.locator("#walkthrough h2")).to_have_text("See It Working")
    expect(page.get_by_text("Interactive browser simulation")).to_be_visible()
    for step in ["OBSERVE", "DECIDE", "CONFIRM", "SYNC"]:
        expect(page.locator(".flow-steps")).to_contain_text(step)
    arch = page.locator("#architecture")
    for text in ["HTTP / JSON", "Wi-Fi synchronization", "118", "964", "3",
                 "Firmware has been compiled but has not been validated on physical hardware."]:
        expect(arch).to_contain_text(text)
    foot = page.locator("footer")
    expect(foot).to_contain_text("Prepared by Sparsh Naik.")
    expect(foot).to_contain_text("Independent software demonstration prepared for Elma Labs evaluation. "
                                 "Not an official product release. Physical hardware validation pending.")
    # Every image has alt text (decorative ones are explicitly empty and aria-hidden).
    for img in page.locator("img").all():
        alt = img.get_attribute("alt")
        assert alt is not None
        if alt == "":
            assert img.evaluate("e => !!e.closest('[aria-hidden=true]')")
    assert not problems, problems


def test_counts_on_site_match_recorded_results():
    """The engineering figures shown on the site are the ones recorded in docs/TESTING.md."""
    testing = (ROOT / "docs" / "TESTING.md").read_text(encoding="utf-8")
    unit = int(re.search(r"\*\*(\d+) / \1 test cases passed, 964 / 964 assertions", testing).group(1))
    integration = int(re.search(r"\*\*(\d+) passed, 0 failed\*\*", testing).group(1))
    e2e = int(re.search(r"End-to-end.*?\*\*(\d+) passed, 0 failed", testing).group(1))
    assert unit + integration + e2e == 118
    assert "**3 / 3 succeeded**" in testing


# ---------------------------------------------------------------- layout

@pytest.mark.parametrize("size", WIDTHS, ids=[f"{w}px" for w, _ in WIDTHS])
def test_layout_has_no_overflow_errors_or_broken_images(browser, size):
    page, problems = open_page(browser, *size)
    scroll_through(page)
    width = page.evaluate("document.documentElement.clientWidth")
    assert page.evaluate("document.documentElement.scrollWidth") == width
    offenders = page.evaluate("""() => { const W = document.documentElement.clientWidth; const out = [];
        document.querySelectorAll('main *, footer *').forEach(e => { const r = e.getBoundingClientRect();
          if (r.width && (r.right > W + 1 || r.left < -1)) out.push(e.tagName + '.' + e.className); });
        return out.slice(0, 10); }""")
    assert offenders == []
    page.wait_for_function("[...document.images].every(i => i.complete)", timeout=20000)
    broken = page.evaluate("[...document.images].filter(i => i.naturalWidth === 0).map(i => i.src)")
    assert broken == []
    assert not problems, problems
    page.context.close()


def test_reduced_motion_shows_all_content(browser):
    page, problems = open_page(browser, reduced_motion="reduce")
    hidden = page.evaluate("[...document.querySelectorAll('[data-reveal]')].filter(e => getComputedStyle(e).opacity !== '1').length")
    assert hidden == 0
    assert not problems, problems


# ---------------------------------------------------------------- navigation

def test_desktop_navigation_scrolls_to_sections(browser):
    page, problems = open_page(browser)
    for label, sid in [("Architecture", "architecture"), ("Try it", "simulator"), ("Workflow", "workflow")]:
        page.locator(".nav").get_by_role("link", name=label, exact=True).click()
        page.wait_for_function(f"Math.abs(document.getElementById('{sid}').getBoundingClientRect().top) < 120")
    page.get_by_role("link", name="Back to top", exact=True).click()
    page.wait_for_function("scrollY < 5")
    assert not problems, problems


def test_mobile_menu(browser):
    page, problems = open_page(browser, 375, 812)
    menu = page.get_by_role("button", name="Open menu")
    expect(menu).to_be_visible()
    links = page.locator("#nav-links")
    expect(links.get_by_role("link", name="Reliability")).to_be_hidden()
    menu.click()
    expect(page.get_by_role("button", name="Close menu")).to_have_attribute("aria-expanded", "true")
    links.get_by_role("link", name="Reliability").click()
    expect(page.get_by_role("button", name="Open menu")).to_have_attribute("aria-expanded", "false")
    page.wait_for_function("Math.abs(document.getElementById('reliability').getBoundingClientRect().top) < 120")
    page.get_by_role("button", name="Open menu").click()
    page.keyboard.press("Escape")
    expect(page.get_by_role("button", name="Open menu")).to_have_attribute("aria-expanded", "false")
    assert not problems, problems


def test_keyboard_skip_link_and_focus_ring(browser):
    page, _ = open_page(browser)
    page.keyboard.press("Tab")
    skip = page.get_by_role("link", name="Skip to content")
    expect(skip).to_be_focused()
    assert skip.evaluate("e => e.getBoundingClientRect().top >= 0")
    page.keyboard.press("Tab")
    outline = page.evaluate("getComputedStyle(document.activeElement).outlineStyle")
    assert outline != "none"


# ---------------------------------------------------------------- simulator

def test_simulation_counts_only_confirmed_unique_picks(browser):
    page, problems = open_page(browser)
    sim = page.get_by_test_id("sim")
    sim.scroll_into_view_if_needed()
    face, today, queued, cc = (page.get_by_test_id(t) for t in ("watch-face", "lv-today", "stat-queued", "stat-cc"))
    footer, log = page.get_by_test_id("lv-footer"), page.get_by_test_id("sim-log")
    observe = sim.get_by_role("button", name="Observe next apple")
    confirm = sim.get_by_role("button", name="Confirm harvest")
    resend = sim.get_by_role("button", name="Re-send confirmation")
    online = sim.get_by_role("button", name=re.compile("Control center:"))

    expect(face).to_have_attribute("data-screen", "READY")
    expect(confirm).to_be_disabled()

    observe.click()                                     # recorded: PICK, ripe and clean
    expect(face).to_have_attribute("data-screen", "PICK")
    expect(face).to_contain_text("Ripe and clean")
    expect(today).to_have_text("0")                     # a PICK decision is not a harvest
    confirm.click()
    expect(face).to_have_attribute("data-screen", "PICK_CONFIRMED")
    expect(today).to_have_text("1")
    expect(confirm).to_be_disabled()                    # the same apple cannot be counted twice
    resend.click()
    expect(log.locator("li").first).to_contain_text("DUPLICATE_EVENT")
    expect(today).to_have_text("1")
    expect(cc).to_have_text("1", timeout=5000)          # synced while online
    expect(footer).to_have_text("Hub OK · all synced")

    observe.click()                                     # recorded: SKIP, not ripe
    expect(face).to_have_attribute("data-screen", "SKIP")
    expect(face).to_contain_text("Not ripe yet")
    fb, pb = face.bounding_box(), face.locator(".lv-panel").bounding_box()
    assert fb["y"] < pb["y"] < pb["y"] + pb["height"] < fb["y"] + fb["height"]   # panel drawn inside the screen
    expect(confirm).to_be_disabled()
    observe.click()                                     # recorded: SKIP, damaged
    expect(face).to_contain_text("Damaged apple")
    expect(today).to_have_text("1")

    online.click()                                      # control center unreachable
    expect(online).to_have_attribute("aria-pressed", "true")
    expect(footer).to_have_text("Hub offline · 0 queued")
    for expected in ("2", "3"):
        observe.click()
        expect(face).to_have_attribute("data-screen", "PICK")
        confirm.click()
        expect(today).to_have_text(expected)
    expect(queued).to_have_text("2")
    expect(footer).to_have_text("Hub offline · 2 queued")
    page.wait_for_timeout(2000)
    expect(cc).to_have_text("1")                        # nothing reaches the control center while offline

    online.click()                                      # reconnect: the queue drains
    expect(queued).to_have_text("0", timeout=5000)
    expect(cc).to_have_text("3")
    expect(footer).to_have_text("Hub OK · all synced")
    expect(log.locator("li").first).to_contain_text("2 records")

    sim.get_by_role("button", name="Reset").click()
    expect(today).to_have_text("0")
    expect(cc).to_have_text("0")
    expect(face).to_have_attribute("data-screen", "READY")
    assert not problems, problems


def test_simulation_fixtures_agree_with_policy_and_contracts():
    """The replayed decisions are the watch's recorded answers; check them against
    the documented demo-1.0 rules (shared/policy/policy.cpp) and the JSON schemas."""
    data = json.loads((SITE / "src" / "data" / "fixtures.json").read_text(encoding="utf-8"))
    for o in data["observations"]:
        a = o["request"]["attributes"]
        if a["detection_confidence"] < 0.85:
            want = "LOW_DETECTION_CONFIDENCE"
        elif a["damage_detected"]:
            want = "DAMAGE_DETECTED"
        elif a["ripeness_score"] < 0.80:
            want = "BELOW_RIPENESS_THRESHOLD"
        else:
            want = "DEMO_POLICY_PASSED"
        assert o["response"]["reason_code"] == want
        assert o["response"]["decision"] == ("PICK" if want == "DEMO_POLICY_PASSED" else "SKIP")
        assert o["response"]["policy_version"] == "demo-1.0"
    assert data["harvest"]["status"] == 201 and data["harvest"]["response"]["counted"] is True
    assert data["duplicate"]["response"]["counted"] is False
    jsonschema = pytest.importorskip("jsonschema")
    schemas = ROOT / "contracts" / "schemas"
    det = json.loads((schemas / "detection.request.schema.json").read_text(encoding="utf-8"))
    dec = json.loads((schemas / "decision.response.schema.json").read_text(encoding="utf-8"))
    for o in data["observations"]:
        jsonschema.validate(o["request"], det)
        jsonschema.validate(o["response"], dec)


# ---------------------------------------------------------------- videos

@pytest.mark.parametrize("vid,duration", [("film-video", 110), ("walkthrough-video", 152)])
def test_video_loads_plays_seeks_and_goes_fullscreen(browser, vid, duration):
    page, problems = open_page(browser)
    video = page.locator(f"#{vid}")
    video.scroll_into_view_if_needed()
    assert video.get_attribute("preload") == "metadata"
    assert video.get_attribute("autoplay") is None
    assert video.get_attribute("poster")
    assert video.evaluate("v => v.controls")
    page.wait_for_function(f"document.getElementById('{vid}').readyState >= 1", timeout=30000)
    meta = video.evaluate("v => ({d: v.duration, w: v.videoWidth, h: v.videoHeight})")
    assert abs(meta["d"] - duration) < 0.6 and (meta["w"], meta["h"]) == (1920, 1080)
    t0 = video.evaluate("async v => { v.muted = true; await v.play(); await new Promise(r => setTimeout(r, 1500)); return v.currentTime; }")
    assert t0 > 0.3
    seeked = video.evaluate("""v => new Promise(res => { v.addEventListener('seeked', () => res(v.currentTime), {once: true});
                                                         v.currentTime = 60; })""")
    assert abs(seeked - 60) < 1.0
    video.evaluate("async v => { await new Promise(r => setTimeout(r, 1200)); }")
    assert video.evaluate("v => v.currentTime") > 60.2          # keeps playing after the seek
    decoded = video.evaluate("v => v.getVideoPlaybackQuality ? v.getVideoPlaybackQuality().totalVideoFrames : 1")
    assert decoded > 0
    video.click()                                               # user activation for fullscreen
    assert video.evaluate("async v => { await v.requestFullscreen(); return document.fullscreenElement === v; }")
    video.evaluate("async () => { await document.exitFullscreen(); }")
    assert not problems, problems


def test_walkthrough_chapters_seek(browser):
    page, problems = open_page(browser)
    video = page.locator("#walkthrough-video")
    video.scroll_into_view_if_needed()
    page.get_by_role("button", name=re.compile("Offline")).click()
    page.wait_for_function("document.getElementById('walkthrough-video').currentTime >= 66")
    video.evaluate("v => v.pause()")
    assert not problems, problems


# ---------------------------------------------------------------- links

def test_internal_anchors_resolve(browser):
    page, _ = open_page(browser)
    missing = page.evaluate("""[...document.querySelectorAll('a[href^="#"]')].map(a => a.getAttribute('href'))
        .filter(h => h.length > 1 && !document.getElementById(h.slice(1)))""")
    assert missing == []


@pytest.mark.skipif(not CHECK_LINKS, reason="SITE_CHECK_LINKS=0")
def test_repository_and_documentation_links_resolve(browser):
    page, _ = open_page(browser)
    hrefs = sorted(set(page.evaluate("[...document.querySelectorAll('a[href^=\"http\"]')].map(a => a.href)")))
    assert hrefs
    bad = []
    with httpx.Client(follow_redirects=True, timeout=20, headers={"User-Agent": "site-link-check"}) as http:
        for url in hrefs:
            r = http.get(url)
            if r.status_code != 200:
                bad.append((url, r.status_code))
            elif "#" in url and url.split("#", 1)[1] not in r.text:
                bad.append((url, "anchor not found"))
    assert bad == []


def test_not_found_page_and_assets():
    base = SITE_URL.rstrip("/")
    with httpx.Client(timeout=30) as http:
        r = http.get(base + "/404.html")
        assert r.status_code == 200 and "does not exist" in r.text
        for path in ["/favicon.svg", "/og.png", "/videos/elma-harvesting-watch-film.mp4",
                     "/videos/elma-harvesting-watch-walkthrough.mp4"]:
            h = http.head(base + path)
            assert h.status_code == 200, path
        rng = http.get(base + "/videos/elma-harvesting-watch-walkthrough.mp4", headers={"Range": "bytes=0-1023"})
        assert rng.status_code == 206                          # byte ranges, needed for seeking
