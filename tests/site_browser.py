# SPDX-License-Identifier: GPL-2.0-only
"""Check built Pages output with Playwright and installed Chrome."""
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from threading import Thread
from playwright.sync_api import sync_playwright

root = Path(__file__).resolve().parents[1]
handler = partial(SimpleHTTPRequestHandler, directory=str(root / "_site"))
with ThreadingHTTPServer(("127.0.0.1", 0), handler) as server, sync_playwright() as pw:
    Thread(target=server.serve_forever, daemon=True).start()
    browser = pw.chromium.launch(channel="chrome")
    try:
        for width in (320, 390, 768, 1024, 1440):
            page = browser.new_page(viewport={"width": width, "height": 900},
                                    permissions=["clipboard-read", "clipboard-write"])
            errors = []
            page.on("pageerror", lambda exc: errors.append(str(exc)))
            for name in ("architecture.html", "testing.html", "index.html"):
                response = page.goto(f"http://127.0.0.1:{server.server_port}/{name}")
                assert response.ok, name
                assert page.evaluate("document.documentElement.scrollWidth") <= width, (name, width)
                assert page.locator("h1").count() == 1
            for n in (1, 2, 3, 0):
                view = page.locator("[data-view]").nth(n)
                view.click()
                assert view.get_attribute("aria-pressed") == "true"
                assert page.locator("#full").get_attribute("href") == f"assets/scene-{n}.png"
                page.locator("#scene").evaluate("img => img.decode()")
                assert page.locator("#scene").evaluate("img => img.naturalWidth") == 1280
            for profile in ("core", "studio", "developer"):
                page.select_option("#profile", profile)
                for firmware in ("UEFI", "BIOS"):
                    page.select_option("#firmware", firmware)
                    for mode in ("live", "check"):
                        page.select_option("#mode", mode)
                        commands = page.locator("#commands").text_content()
                        assert f"workshop.sh {profile}\n" in commands
                        assert f"media/workshop-{profile} --lite --{mode}" in commands
                        assert ("--uefi --ovmf /usr/share/OVMF" in commands) == (firmware == "UEFI")
            page.locator("#copy").click()
            page.get_by_role("button", name="Copied", exact=True).wait_for(timeout=4000)
            assert page.evaluate("navigator.clipboard.readText()") == page.locator("#commands").text_content()
            assert not errors, errors
            print(f"PASS {width}px, three pages, gallery and clipboard")
            page.close()
    finally:
        browser.close()
        server.shutdown()
