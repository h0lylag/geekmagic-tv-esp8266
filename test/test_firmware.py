import binascii
import re
import socket
import struct
import subprocess
import sys
from datetime import UTC, datetime, timedelta
from pathlib import Path

import pytest
import requests
from conftest import CRASH, POWER_ON, RESET_BUTTON, RESTART, SETTINGS_SECTORS, WATCHDOG, wait_until
from firmware_file import crc32_msb, make_firmware

JPEG = b"\xff\xd8\xff\xe0 not a real picture"
FIRMWARE = make_firmware()
REAL_FIRMWARE = Path(__file__).parent.parent / ".pio/build/nodemcuv2/firmware.bin"
ESPOTA = Path(__file__).parent / "host/build/core/tools/espota.py"  # What "pio run -e ota -t upload" uses
OTHER_SITE = {"Origin": "http://evil.example", "Referer": "http://evil.example/page"}


def shown_time(clock):
    return next((x for x in reversed(clock.screen()) if re.fullmatch(r"\d\d:\d\d:\d\d", x)), None)


def assert_time(clock, offset):
    expected = datetime.now(UTC) + timedelta(seconds=offset)
    shown = wait_until(lambda: shown_time(clock))
    hours, minutes, seconds = map(int, shown.split(":"))
    difference = (hours * 3600 + minutes * 60 + seconds) - (expected.hour * 3600 + expected.minute * 60 + expected.second)
    assert abs((difference + 43200) % 86400 - 43200) <= 4, f"{shown} instead of {expected:%H:%M:%S}"


def upload(clock, name="photo.jpg", content=JPEG, directory="/image/", **kwargs):
    return clock.post("/doUpload", params={"dir": directory}, files={"file": (name, content)}, **kwargs)


# ---------- settings and time ----------


def test_settings_and_time_survive_a_restart(clock):
    assert clock.get("/app.json").json() == {"theme": 0, "brt": 70, "img": "", "gmtOffset": 3600}
    assert_time(clock, 3600)

    # -9:30 also changes the date for part of the day
    assert clock.get("/set?gmt=-34200&brt=35").text == "OK"
    wait_until(lambda: (datetime.now(UTC) - timedelta(seconds=34200)).strftime("%d-%m-%Y") in clock.screen())
    clock.restart()

    settings = clock.get("/app.json").json()
    assert (settings["brt"], settings["gmtOffset"]) == (35, -34200)
    assert_time(clock, -34200)


@pytest.mark.parametrize("query", ["theme=99", "theme=-1", "gmt=999999", "gmt=1h", "brt=abc", "brt=", "img=/image/" + "x" * 80])
def test_invalid_setting_is_refused_and_changes_nothing(shared_clock, query):
    before = shared_clock.get("/app.json").json()
    assert shared_clock.get(f"/set?{query}").status_code == 400
    assert shared_clock.get("/app.json").json() == before


def test_brightness_is_limited(shared_clock):
    shared_clock.get("/set?brt=250")
    assert shared_clock.get("/brt.json").json() == {"brt": "100"}


def test_set_without_known_parameter(shared_clock):
    assert shared_clock.get("/set?page=1").text == "No action"


# ---------- display ----------


def test_message_stays_until_the_next_update(shared_clock):
    assert shared_clock.post("/api/update", json={"line1": "Hello there"}).text == "OK"
    before = shown_time(shared_clock)
    wait_until(lambda: shown_time(shared_clock) != before)
    assert "Hello there" in shared_clock.screen()
    # The clock draws a changed line only. An image and back draws everything that is still there.
    upload(shared_clock)
    shared_clock.get("/set?img=/image/photo.jpg")
    shared_clock.get("/set?img=")
    wait_until(lambda: "Hello there" in shared_clock.screen())


@pytest.mark.parametrize("value, shown", [(21.5, "21.5"), (True, "true"), ('Quote " and \\', 'Quote " and \\')])
def test_message_that_is_not_plain_text(shared_clock, value, shown):
    assert shared_clock.post("/api/update", json={"line1": value}).status_code == 200
    assert shown in shared_clock.screen()


def test_long_message_is_wrapped(shared_clock):
    lines = ["The washing machine is ready ", "now"]
    assert shared_clock.post("/api/update", json={"line1": "".join(lines)}).text == "OK"
    assert [x for x in shared_clock.screen() if x in lines] == lines


@pytest.mark.parametrize("body", ["", "no json", "[1]", '"text"', '{"line1":'])
def test_update_with_invalid_json(shared_clock, body):
    assert shared_clock.post("/api/update", data=body).status_code == 400
    assert shared_clock.running()


def test_image_is_no_longer_reported_once_a_message_replaced_it(shared_clock):
    upload(shared_clock)
    shared_clock.get("/set?img=/image/photo.jpg")
    assert shared_clock.get("/app.json").json()["img"] == "/image/photo.jpg"
    shared_clock.post("/api/update", json={"line1": "Hello"})
    assert shared_clock.get("/app.json").json()["img"] == ""


def test_no_wrong_time_at_the_start(clock):
    wait_until(lambda: shown_time(clock))
    assert "[tft] text 00:00\n" not in clock.log()


def test_clock_is_complete_again_after_an_image(shared_clock):
    upload(shared_clock)
    assert shared_clock.get("/set?img=/image/photo.jpg").text == "OK"
    shared_clock.post("/api/update", json={})
    today = (datetime.now(UTC) + timedelta(hours=1)).strftime("%d-%m-%Y")
    wait_until(lambda: today in shared_clock.screen() and shown_time(shared_clock))


# ---------- images ----------


def test_image_that_does_not_exist(shared_clock):
    assert shared_clock.get("/set?img=/image/none.jpg").status_code == 404


def test_clear_images(shared_clock):
    assert upload(shared_clock).text == "OK"
    assert shared_clock.get("/set?clear=image").text == "OK"
    assert shared_clock.get("/delete?file=/image/photo.jpg").status_code == 404


def test_images_are_erased_at_start(clock):
    upload(clock)
    clock.restart()
    assert "Cleared 1 files" in clock.log()
    assert clock.get("/delete?file=/image/photo.jpg").status_code == 404


@pytest.mark.parametrize("name, directory", [("a.jpg", "/"), ("a.jpg", "/other/"), ("../a.jpg", "/image/"), ("x" * 70, "/image/")])
def test_upload_outside_the_image_directory(shared_clock, name, directory):
    assert upload(shared_clock, name, directory=directory).status_code == 400
    assert shared_clock.running()


def test_upload_larger_than_the_storage(shared_clock):
    free = shared_clock.get("/space.json").json()["free"]
    response = upload(shared_clock, "large.jpg", b"\xff" * (free + 10000))
    assert (response.status_code, response.text) == (400, "the storage is full")
    assert shared_clock.get("/delete?file=/image/large.jpg").status_code == 404
    assert upload(shared_clock).text == "OK"


# ---------- other websites ----------


@pytest.mark.parametrize(
    "method, path",
    [
        ("get", "/set?brt=1"),
        ("get", "/delete?file=/image/photo.jpg"),
        ("post", "/api/update"),
        ("post", "/factoryreset"),
        ("post", "/reconfigurewifi"),
        ("post", "/connect"),
    ],
)
@pytest.mark.parametrize("headers", [{"Origin": "http://evil.example"}, {"Referer": "http://evil.example/"}, {"Origin": "null"}])
def test_request_from_another_website_is_refused(shared_clock, method, path, headers):
    assert getattr(shared_clock, method)(path, headers=headers).status_code == 403
    assert shared_clock.running()


def test_uploads_from_another_website_are_refused(shared_clock):
    assert upload(shared_clock, "evil.jpg", headers=OTHER_SITE).status_code == 403
    assert shared_clock.get("/delete?file=/image/evil.jpg").status_code == 404
    assert shared_clock.post("/update", files={"update": ("firmware.bin", FIRMWARE)}, headers=OTHER_SITE).status_code == 403
    assert shared_clock.running()


def test_own_page_and_scripts_are_accepted(shared_clock):
    own = {"Origin": shared_clock.url, "Referer": shared_clock.url + "/"}
    assert shared_clock.get("/set?brt=60", headers=own).text == "OK"
    assert shared_clock.get("/set?brt=61").text == "OK"


@pytest.mark.parametrize("path", ["/factoryreset", "/reconfigurewifi", "/connect?ssid=x"])
def test_a_link_cannot_reset_the_clock(shared_clock, path):
    assert shared_clock.get(path).status_code == 405


# ---------- firmware update ----------


def test_update_without_a_file_does_not_restart(shared_clock):
    assert shared_clock.post("/update").status_code == 400
    assert shared_clock.running()


def test_update_with_something_else_than_firmware(shared_clock):
    response = shared_clock.post("/update", files={"update": ("photo.jpg", JPEG * 500)})
    assert (response.status_code, response.text) == (400, "FAIL: this is not a firmware file")
    assert shared_clock.running()


def install(clock, content):
    return clock.post("/update", files={"update": ("firmware.bin", content)})


def test_update_installs_exactly_the_uploaded_file(clock):
    assert install(clock, FIRMWARE).text == "OK - Rebooting..."
    assert clock.restarted_itself()
    assert clock.installed_firmware() == FIRMWARE


@pytest.mark.skipif(not REAL_FIRMWARE.exists(), reason="run pio run first")
def test_update_with_the_real_firmware(clock):
    content = REAL_FIRMWARE.read_bytes()
    damaged = bytearray(content)
    damaged[len(content) // 2] ^= 1
    for wrong in (content[:-1], content[: len(content) // 2], content + b"\0", bytes(damaged)):
        assert install(clock, wrong).status_code == 400
    assert install(clock, content).text == "OK - Rebooting..."
    assert clock.restarted_itself()
    assert clock.installed_firmware() == content


def changed(content, position):
    content = bytearray(content)
    content[position] ^= 0x10
    return bytes(content)


@pytest.mark.parametrize(
    "content",
    [
        FIRMWARE[:-1],
        FIRMWARE[: len(FIRMWARE) // 2],
        FIRMWARE[:4116],
        FIRMWARE[:100],
        FIRMWARE + b"\0",
        FIRMWARE + FIRMWARE,  # What 2.2.4 made of an interrupted and a complete upload
        changed(FIRMWARE, 1),
        changed(FIRMWARE, 4111),
        changed(FIRMWARE, 4112),
        changed(FIRMWARE, 4119),
        changed(FIRMWARE, 4120),
        changed(FIRMWARE, len(FIRMWARE) - 1),
        b"\xe9\x01\x02\x40" + b"\0" * 5000,
    ],
    ids=lambda content: f"{len(content)} bytes",
)
def test_damaged_firmware_is_refused(shared_clock, content):
    response = install(shared_clock, content)
    assert response.status_code == 400
    assert "damaged or incomplete" in response.text
    assert shared_clock.running()
    assert shared_clock.installed_firmware() is None


def test_two_files_in_one_update(clock):
    files = [("update", ("firmware.bin", FIRMWARE)), ("update", ("other.bin", b"\xe9" * 9000))]
    assert clock.post("/update", files=files).status_code == 200
    assert clock.restarted_itself()
    assert clock.installed_firmware() == FIRMWARE


def test_update_after_an_interrupted_update(clock):
    with socket.create_connection(("127.0.0.1", clock.port)) as connection:
        connection.sendall(
            b"POST /update HTTP/1.1\r\nHost: clock\r\nContent-Type: multipart/form-data; boundary=XX\r\n"
            b'Content-Length: 100000\r\n\r\n--XX\r\nContent-Disposition: form-data; name="update"; filename="f.bin"\r\n'
            b"Content-Type: application/octet-stream\r\n\r\n" + FIRMWARE
        )
    wait_until(lambda: "connection lost" in clock.log())
    assert clock.installed_firmware() is None
    assert install(clock, FIRMWARE).text == "OK - Rebooting..."
    assert clock.restarted_itself()
    assert clock.installed_firmware() == FIRMWARE


def file_part(field, content):
    return (
        f'--XX\r\nContent-Disposition: form-data; name="{field}"; filename="first.bin"\r\nContent-Type: application/octet-stream\r\n\r\n'
    ).encode() + content


def send_part_of_upload(clock, path, body):
    """Returns the connection, on which the rest never comes."""
    connection = socket.create_connection(("127.0.0.1", clock.port))
    headers = f"POST {path} HTTP/1.1\r\nHost: clock\r\nContent-Type: multipart/form-data; boundary=XX\r\nContent-Length: 100000\r\n\r\n"
    connection.sendall(headers.encode() + body)
    return connection


CUT_OFF = {
    "before the first part": b"",
    "in the first line": b"--X",
    "in the headers": b"--XX\r\nContent-Disposition: form-",
    "in the file": file_part("update", FIRMWARE[:9000]),
    "in the last line": file_part("update", FIRMWARE) + b"\r\n--X",
    "after the last line": file_part("update", FIRMWARE) + b"\r\n--XX",
    "between two parts": file_part("update", FIRMWARE) + b"\r\n--XX\r\n",
    "in a field": file_part("update", FIRMWARE) + b'\r\n--XX\r\nContent-Disposition: form-data; name="a"\r\n\r\ntext\r\n',
}


@pytest.mark.parametrize("silent", [False, True], ids=["closed", "silent"])
@pytest.mark.parametrize("body", CUT_OFF.values(), ids=CUT_OFF.keys())
def test_upload_cut_off_anywhere(clock, body, silent):
    """The clock keeps working, forgets the file, and installs the next one."""
    connection = send_part_of_upload(clock, "/update", body)
    if not silent:
        connection.close()
    with connection:
        assert clock.get("/version.json").status_code == 200
    assert clock.installed_firmware() is None
    other = make_firmware(24000)
    assert install(clock, other).text == "OK - Rebooting..."
    assert clock.restarted_itself()
    assert clock.installed_firmware() == other


def test_image_upload_cut_off_between_two_parts(clock):
    send_part_of_upload(clock, "/doUpload", file_part("file", JPEG) + b"\r\n--XX\r\n").close()
    wait_until(lambda: "Upload failed: connection lost" in clock.log())
    assert clock.get("/delete?file=/image/first.bin").status_code == 404
    assert upload(clock).text == "OK"


def test_form_with_fields_and_a_file(shared_clock):
    """The order of the parts does not matter, and a file may contain almost the end of a part."""
    content = b"\r\n--X\r\r\n--\r\n" * 300
    fields = {"text": "one\r\ntwo", "other": ""}
    assert shared_clock.post("/doUpload", data=fields, files={"file": ("mixed.jpg", content)}).text == "OK"
    assert f"Uploaded /image/mixed.jpg ({len(content)} bytes)" in shared_clock.log()
    assert shared_clock.get("/delete?file=/image/mixed.jpg").status_code == 200


@pytest.mark.parametrize("end", [b"\r\n", b""])
@pytest.mark.parametrize("field_last", [False, True])
def test_form_as_other_programs_send_it(shared_clock, field_last, end):
    """aiohttp, and so Home Assistant, sends Content-Type first. Not everything ends with a line break."""
    file = b'--XX\r\nContent-Type: image/jpeg\r\nContent-Disposition: form-data; name="file"; filename="ha.jpg"\r\n\r\n' + JPEG
    field = b'--XX\r\nContent-Disposition: form-data; name="a"\r\n\r\ntext'
    parts = [file, field] if field_last else [field, file]
    body = b"\r\n".join([*parts, b"--XX--"]) + end
    assert shared_clock.post("/doUpload", data=body, headers={"Content-Type": "multipart/form-data; boundary=XX"}).text == "OK"
    assert f"Uploaded /image/ha.jpg ({len(JPEG)} bytes)" in shared_clock.log()
    assert shared_clock.get("/delete?file=/image/ha.jpg").status_code == 200


def test_form_with_too_many_fields(shared_clock):
    with pytest.raises(requests.ConnectionError):
        shared_clock.post("/doUpload", files={f"field{i}": (None, "x") for i in range(40)})
    assert upload(shared_clock).text == "OK"


# ---------- updates over port 8266 ----------


def install_over_wifi(clock, file, password="admin"):
    command = [sys.executable, ESPOTA, "-i", "127.0.0.1", "-p", str(clock.port_shift + 8266), "-a", password, "-f", file]
    return subprocess.run(command, check=False, capture_output=True, text=True, timeout=60)


def test_update_over_wifi(clock, tmp_path):
    file = tmp_path / "new.bin"
    file.write_bytes(FIRMWARE)
    assert "Authentication Failed" in install_over_wifi(clock, file, password="wrong").stderr
    assert clock.running() and clock.installed_firmware() is None

    result = install_over_wifi(clock, file)
    assert result.returncode == 0, result.stderr + clock.log()
    assert clock.restarted_itself()
    assert clock.installed_firmware() == FIRMWARE
    # The restart does not count as a crash
    clock.start(RESTART)
    assert "unfinished starts: 0" in clock.log()


# ---------- crashes and safe mode ----------


def crash_at_start(clock, times, reason=CRASH):
    for _ in range(times):
        clock.start(reason, ready="Reset reason")
        clock.kill()


@pytest.mark.parametrize("reason", [CRASH, WATCHDOG, RESTART])
def test_repeated_crashes_lead_to_safe_mode_and_keep_the_settings(clock, reason):
    clock.get("/set?brt=20&gmt=-28800")
    clock.kill()
    crash_at_start(clock, 4, reason)
    clock.start(reason, ready="Safe mode ready")
    assert "Safe mode" in clock.screen()
    assert "eraseConfig" not in clock.log()
    assert "Safe mode" in clock.get("/").text
    assert clock.get("/version.json").json() == {"version": "dev"}
    assert "safe mode" in clock.get("/log").text
    assert clock.get("/set?brt=1").status_code == 404

    # Other firmware can be installed, and starts normally
    assert install(clock, FIRMWARE[:-1]).status_code == 400
    assert install(clock, FIRMWARE).text == "OK - Rebooting..."
    assert clock.restarted_itself()
    assert clock.installed_firmware() == FIRMWARE
    clock.start(RESTART)
    settings = clock.get("/app.json").json()
    assert (settings["brt"], settings["gmtOffset"]) == (20, -28800)


def test_crash_after_the_setup_counts_too(clock):
    for _ in range(4):
        clock.kill()
        clock.start(CRASH)
    clock.kill()
    clock.start(CRASH, ready="Safe mode ready")


def test_crashes_after_a_minute_do_not_count(clock):
    for _ in range(4):
        clock.kill()
        clock.start(CRASH)
    before = clock.read_file("rtc.bin")
    wait_until(lambda: clock.read_file("rtc.bin") != before, 30)
    clock.kill()
    clock.start(CRASH)


def test_leaving_safe_mode(new_clock):
    clock = new_clock
    crash_at_start(clock, 1, POWER_ON)
    crash_at_start(clock, 4)
    clock.start(CRASH, ready="Safe mode ready")
    assert clock.post("/restart", headers=OTHER_SITE).status_code == 403
    assert clock.post("/restart").status_code == 200
    assert clock.restarted_itself()
    clock.start(RESTART)

    clock.kill()
    crash_at_start(clock, 4)
    clock.start(CRASH, ready="Safe mode ready")
    clock.kill()
    clock.start(POWER_ON)


def test_reset_button_leaves_safe_mode(new_clock):
    clock = new_clock
    crash_at_start(clock, 1, POWER_ON)
    crash_at_start(clock, 4)
    clock.start(CRASH, ready="Safe mode ready")
    clock.kill()
    clock.start(RESET_BUTTON)
    assert "unfinished starts: 0" in clock.log()


@pytest.mark.parametrize("storage_works", [True, False])
def test_factory_reset_in_safe_mode_erases_the_storage(clock, storage_works):
    clock.get("/set?brt=20")
    upload(clock)
    clock.stop()  # Saves the image; kill() does not
    crash_at_start(clock, 5)
    clock.storage(storage_works)
    clock.start(CRASH, ready="Safe mode ready")
    assert clock.post("/factoryreset").status_code == 200
    assert clock.restarted_itself()
    clock.start(RESTART)
    if storage_works:  # A normal start erases the images, and says how many
        assert "Cleared 0 files" in clock.log()
    assert clock.get("/app.json").json()["brt"] == 70


def test_safe_mode_without_wifi(new_clock):
    clock = new_clock
    clock.wifi(False)
    crash_at_start(clock, 1, POWER_ON)
    crash_at_start(clock, 4)
    clock.start(CRASH, ready="Safe mode ready", speed=50)
    assert "SmartClock-Setup" in clock.screen()
    assert "[wifimanager] portal" not in clock.log()
    assert "Safe mode" in clock.get("/").text
    clock.wifi(True)
    assert clock.restarted_itself()
    clock.start(RESTART, ready="Safe mode ready")
    assert "SmartClock-Setup" not in clock.screen()


# ---------- WiFi ----------


def test_setup_portal_can_be_reached(new_clock):
    clock = new_clock.start(speed=20)  # The portal stays open for three minutes
    assert clock.post("/reconfigurewifi").status_code == 200
    wait_until(lambda: "[wifimanager] portal" in clock.log())
    assert clock.get("/").text == "portal"
    # Its own firmware page does not check the file
    assert clock.get("/update").status_code == 404
    assert clock.post("/u").status_code == 404
    assert clock.restarted_itself()


def test_start_without_wifi(new_clock):
    clock = new_clock
    clock.wifi(False)
    clock.start(speed=50)
    assert "[wifimanager] portal" in clock.log()
    assert "SmartClock-Setup" in clock.screen()
    assert clock.get("/version.json").status_code == 200  # On its own network
    clock.wifi(True)
    assert clock.restarted_itself()


def test_wifi_lost_and_back(new_clock):
    clock = new_clock.start(speed=20)
    clock.wifi(False)
    wait_until(lambda: "SmartClock-Setup" in clock.screen(), 30)
    clock.wifi(True)
    assert clock.restarted_itself()
    clock.start(RESTART)
    assert "unfinished starts: 0" in clock.log()


# ---------- broken storage ----------


def test_clock_runs_without_storage(new_clock):
    clock = new_clock
    clock.storage(False)
    clock.start()
    assert_time(clock, 3600)
    assert clock.get("/space.json").json() == {"total": 0, "free": 0}
    response = upload(clock)
    assert (response.status_code, response.text) == (400, "the image storage does not work")
    assert clock.get("/set?img=/image/photo.jpg").status_code == 404
    assert clock.get("/delete?file=/image/photo.jpg").status_code == 404
    assert clock.get("/set?clear=image").text == "OK"
    assert clock.get("/set?brt=30").text == "OK"
    clock.restart()
    assert clock.get("/app.json").json()["brt"] == 30


# ---------- saved settings ----------


def old_settings(brightness=35, theme=2, offset=-28800):
    """As firmware 2.2.4 stored them."""
    data = struct.pack("<HHii64sii", 2, 0, brightness, theme, b"/image/a.jpg", offset, 1)
    return struct.pack("<H", 0xCAFE) + data + struct.pack("<I", binascii.crc32(data))


def test_settings_of_older_firmware_are_kept(new_clock):
    clock = new_clock
    clock.write_flash(SETTINGS_SECTORS[0], old_settings())
    clock.start()
    assert clock.get("/app.json").json() == {"theme": 2, "brt": 35, "img": "", "gmtOffset": -28800}
    clock.get("/set?brt=36")
    clock.restart()
    assert clock.get("/app.json").json() == {"theme": 2, "brt": 36, "img": "", "gmtOffset": -28800}


def test_damaged_settings_of_older_firmware(new_clock):
    new_clock.write_flash(SETTINGS_SECTORS[0], changed(old_settings(), 6))
    new_clock.start()
    assert new_clock.get("/app.json").json()["brt"] == 70


def record(text, sequence=1):
    """As src/settings.cpp stores them."""
    body = struct.pack("<II", sequence, len(text)) + text
    return struct.pack("<III", 0x5E771265, sequence, len(text)) + struct.pack("<I", crc32_msb(body)) + text


def test_settings_of_newer_or_older_versions(new_clock):
    """A missing setting gets its default, one that is out of range too, and an unknown one does no harm."""
    clock = new_clock
    clock.write_flash(SETTINGS_SECTORS[1], record(b'{"brightness":12,"gmtOffset":999999,"later":"x"}'))
    clock.start()
    assert clock.get("/app.json").json() == {"theme": 0, "brt": 12, "img": "", "gmtOffset": 3600}


def test_the_newest_settings_are_used_unless_they_are_damaged(new_clock):
    clock = new_clock
    newest = record(b'{"brightness":13}', sequence=8)
    clock.write_flash(SETTINGS_SECTORS[0], newest)
    clock.write_flash(SETTINGS_SECTORS[1], record(b'{"brightness":12}', sequence=7))
    clock.start(ready="Reset reason")
    wait_until(lambda: "Brightness: 13%" in clock.log())
    clock.kill()
    clock.write_flash(SETTINGS_SECTORS[0], changed(newest, 20))
    clock.write_flash(SETTINGS_SECTORS[1], record(b'{"brightness":12}', sequence=7))
    clock.start()
    assert clock.get("/app.json").json()["brt"] == 12


@pytest.mark.parametrize("old", [False, True], ids=["current", "from 2.2.4"])
@pytest.mark.parametrize("power_cut", range(1, 9))
def test_power_cut_while_saving(new_clock, power_cut, old):
    """At every erase and every write of a start and of a new setting, the settings are the old or the new ones."""
    clock = new_clock
    if old:
        clock.write_flash(SETTINGS_SECTORS[0], old_settings(brightness=20))
    else:
        clock.write_flash(SETTINGS_SECTORS[0], record(b'{"brightness":20,"theme":2,"gmtOffset":-28800}'))
    clock.start(ready=None, power_cut=power_cut)
    wait_until(lambda: not clock.running() or "Setup complete" in clock.log(), 30)
    if clock.running():
        try:
            clock.get("/set?brt=21")
            clock.get("/set?brt=22")
        except requests.ConnectionError:
            pass
        wait_until(lambda: not clock.running())
    assert clock.process.returncode == 99
    clock.start()
    settings = clock.get("/app.json").json()
    assert settings["brt"] in (20, 21, 22)
    assert (settings["theme"], settings["gmtOffset"]) == (2, -28800)


def test_settings_are_written_only_when_they_change(clock):
    wait_until(lambda: b'"powerCycles":0' in clock.settings())
    before = clock.settings()
    clock.get("/set?brt=70")
    upload(clock)
    clock.get("/set?img=/image/photo.jpg")
    assert clock.settings() == before
    clock.get("/set?brt=71")
    assert clock.settings() != before


# ---------- reset ----------


def test_factory_reset(clock):
    clock.get("/set?brt=20")
    assert clock.post("/factoryreset").status_code == 200
    assert clock.restarted_itself()
    assert "[wifimanager] reset" in clock.log() and "[esp] eraseConfig" in clock.log()
    clock.start()
    assert clock.get("/app.json").json()["brt"] == 70


@pytest.mark.parametrize("reason", [POWER_ON, RESET_BUTTON])
def test_five_quick_power_cycles_reset_the_settings(clock, reason):
    clock.get("/set?brt=20")
    clock.kill()
    # A start before this one was longer than ten seconds, or not: the counter says so
    clock.start()
    wait_until(lambda: b'"powerCycles":0' in clock.settings())
    clock.kill()
    for _ in range(4):
        clock.start(reason, ready="Power cycle count")
        clock.kill()
    clock.start(reason, ready=None)
    assert clock.restarted_itself()
    assert "Factory Reset" in clock.screen()
    clock.start(RESTART)
    assert clock.get("/app.json").json()["brt"] == 70


def test_log_has_no_line_for_every_second(shared_clock):
    before = shared_clock.get("/log").text
    time = shown_time(shared_clock)
    wait_until(lambda: shown_time(shared_clock) != time)
    assert "Setup complete" in shared_clock.log()
    assert shared_clock.get("/log").text == before
