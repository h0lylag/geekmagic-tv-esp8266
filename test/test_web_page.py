"""The control page in a real browser, served by the firmware itself."""

import pytest
from axe_playwright_python.sync_playwright import Axe
from conftest import CRASH
from playwright.sync_api import expect, sync_playwright

JPEG = b"\xff\xd8\xff\xe0 not a real picture"


@pytest.fixture(scope="module")
def browser():
    with sync_playwright() as playwright:
        browser = playwright.chromium.launch()
        yield browser
        browser.close()


@pytest.fixture(params=[(375, 812), (1440, 900)], ids=["phone", "desktop"])
def page(shared_clock, browser, request):
    page = browser.new_page(viewport={"width": request.param[0], "height": request.param[1]})
    errors = []
    page.on("pageerror", lambda error: errors.append(str(error)))
    page.goto(shared_clock.url)
    expect(page.locator("#firmwareVersion")).to_have_text("dev")
    yield page
    page.close()
    assert not errors


def test_layout_and_accessibility(page):
    page.evaluate("document.querySelector('#wifiForm').hidden = false")
    assert page.evaluate("document.documentElement.scrollWidth <= innerWidth")
    for theme in ("dark", "light"):
        assert page.evaluate("getComputedStyle(document.documentElement).colorScheme") == theme
        result = Axe().run(page)
        assert result.violations_count == 0, result.generate_report()
        page.locator("#theme").click()


def test_theme_is_remembered(page, shared_clock):
    scheme = "getComputedStyle(document.documentElement).colorScheme"
    assert page.evaluate(scheme) == "dark"
    page.get_by_role("button", name="Light mode").click()
    page.reload()
    assert page.evaluate(scheme) == "light"
    page.goto(shared_clock.url + "/update")
    assert page.evaluate(scheme) == "light"
    page.go_back()
    page.get_by_role("button", name="Dark mode").click()
    page.reload()
    assert page.evaluate(scheme) == "dark"


def test_settings(page, shared_clock):
    page.get_by_label("Brightness").fill("42")
    page.get_by_role("button", name="Set brightness").click()
    expect(page.get_by_role("status")).to_have_text("Brightness set")
    page.get_by_label("GMT offset").fill("7200")
    page.get_by_role("button", name="Set timezone").click()
    expect(page.get_by_role("status")).to_have_text("Timezone set")
    page.reload()
    expect(page.get_by_label("Brightness")).to_have_value("42")
    assert shared_clock.get("/app.json").json()["gmtOffset"] == 7200


def test_upload_and_show_an_image(page, shared_clock):
    page.get_by_label("JPEG image").set_input_files(
        {"name": "a very long name of a holiday photo.jpg", "mimeType": "image/jpeg", "buffer": JPEG}
    )
    page.get_by_role("button", name="Upload and show").click()
    expect(page.get_by_role("status")).to_have_text("Image shown")
    assert shared_clock.get("/app.json").json()["img"] == "/image/upload.jpg"
    expect(page.locator("#picture")).to_be_visible()
    page.get_by_role("button", name="Show the clock").click()
    expect(page.get_by_role("status")).to_have_text("Clock shown")
    assert shared_clock.get("/app.json").json()["img"] == ""
    expect(page.locator("#time")).to_contain_text(":")
    page.get_by_label("Show an uploaded image").fill("/image/none & other.jpg")
    page.get_by_role("button", name="Show image").click()
    expect(page.get_by_role("status")).to_have_text("Failed: img not found")


def test_drawn_clock_follows_the_fields(page):
    page.get_by_label("GMT offset").fill("0")
    before = page.locator("#time").text_content()
    page.get_by_label("GMT offset").fill("10800")
    after = page.locator("#time").text_content()
    assert (int(after[:2]) - int(before[:2])) % 24 in (3, 4)  # 4 when the hour changes in between
    page.get_by_label("GMT offset").fill("999999")
    page.get_by_label("Brightness").fill("0")
    expect(page.locator("#face")).to_have_css("opacity", "0")


def test_choose_a_network(page):
    # The emulator has no radio, so the answers come from here
    networks = [
        {"ssid": 'Caf\u00e9 "Noord"', "rssi": -70, "encryption": 4},
        {"ssid": "Near", "rssi": -40, "encryption": 7},
        {"ssid": "", "rssi": -30, "encryption": 4},
    ]
    page.route("**/scan", lambda route: route.fulfill(json=networks))
    sent = []
    page.route("**/connect", lambda route: (sent.append((route.request.method, route.request.post_data)), route.fulfill(body="ok")))
    page.get_by_role("button", name="Scan networks").click()
    expect(page.get_by_label("Network", exact=True)).to_have_value("Near")
    page.get_by_label("Network", exact=True).select_option('Caf\u00e9 "Noord"')
    page.get_by_label("Password").fill("a&b=c")
    page.get_by_role("button", name="Connect").click()
    expect(page.get_by_role("status")).to_contain_text("is connecting")
    assert sent == [("POST", "ssid=Caf%C3%A9+%22Noord%22&password=a%26b%3Dc")]


def test_factory_reset_asks_first(page, shared_clock):
    page.once("dialog", lambda dialog: dialog.dismiss())
    page.get_by_role("button", name="Factory reset").click()
    assert shared_clock.running()


def test_safe_mode_page(new_clock, browser):
    for _ in range(5):
        new_clock.start(CRASH, ready="Reset reason")
        new_clock.kill()
    new_clock.start(CRASH, ready="Safe mode ready")
    page = browser.new_page(viewport={"width": 375, "height": 812})
    page.goto(new_clock.url)
    result = Axe().run(page)
    assert result.violations_count == 0, result.generate_report()
    page.get_by_role("link", name="Install other firmware").click()
    expect(page.get_by_label("Firmware file")).to_be_visible()
    page.go_back()
    page.get_by_role("button", name="Try a normal start").click()
    assert new_clock.restarted_itself()
    page.close()


def test_update_page(page, shared_clock):
    page.get_by_role("link", name="Firmware update").click()
    result = Axe().run(page)
    assert result.violations_count == 0, result.generate_report()
    page.get_by_label("Firmware file").set_input_files({"name": "x.bin", "mimeType": "application/octet-stream", "buffer": JPEG * 500})
    page.get_by_role("button", name="Update firmware").click()
    expect(page.locator("body")).to_contain_text("FAIL")
    assert shared_clock.running()
