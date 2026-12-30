"""Runs the firmware as a Linux program (test/host/build.sh); see CONTRIBUTING.md."""

import itertools
import os
import struct
import subprocess
import time
from pathlib import Path

import pytest
import requests
from firmware_file import crc32_msb

BINARY = Path(__file__).parent / "host" / "build" / "smartclock"
SPEED = 5  # The clock runs this many times faster than normal; the time that it shows is the real time
SETTINGS_SECTORS = (0x3FB * 4096, 0x3FA * 4096)  # In src/config.h
# Why the chip starts, REASON_... in user_interface.h
POWER_ON, WATCHDOG, CRASH, RESTART, RESET_BUTTON = 0, 1, 2, 4, 6
port_shifts = itertools.count(20000, 100)  # The emulator adds this to every port: the web server is on 20080


def wait_until(condition, seconds=10):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        if result := condition():
            return result
        time.sleep(0.1)
    raise AssertionError(f"not true after {seconds} s")


class Clock:
    """One clock. The directory holds its flash memory and files, which survive a restart; see host/host.cpp."""

    def __init__(self, directory):
        self.port_shift = next(port_shifts)
        self.port = self.port_shift + 80
        self.url = f"http://127.0.0.1:{self.port}"
        self.directory = directory
        self.process = None
        self.log_file = directory / "log.txt"

    def start(self, reason=POWER_ON, ready="Setup complete", speed=SPEED, power_cut=0):
        """Returns when the text `ready` is in the log; None does not wait."""
        assert not self.running()
        if reason == POWER_ON:
            (self.directory / "rtc.bin").unlink(missing_ok=True)
        with open(self.log_file, "w") as log:
            self.process = subprocess.Popen(
                # Only on the loopback interface: another clock on the network has the same name
                [BINARY.resolve(), "-i", "lo", "-s", str(self.port_shift), "-P", self.directory],
                cwd=self.directory,
                env=os.environ | {"SPEED": str(speed), "RESET_REASON": str(reason), "POWER_CUT": str(power_cut)},
                stdin=subprocess.DEVNULL,
                stdout=log,
                stderr=log,
            )
        if ready:
            wait_until(lambda: not self.running() or ready in self.log(), 60)
            assert self.running(), self.log()
        return self

    def stop(self):
        if self.running():
            self.process.terminate()
            try:
                self.process.wait(10)
            except subprocess.TimeoutExpired:
                self.process.kill()
                raise

    def kill(self):
        """Ends it at once, like a crash or a power cut. What happens next depends on the reason given to start()."""
        self.process.kill()
        self.process.wait(10)

    def restart(self):
        self.stop()
        return self.start()

    def running(self):
        return self.process is not None and self.process.poll() is None

    def restarted_itself(self):
        """ESP.restart() ends the program."""
        wait_until(lambda: not self.running(), 30)
        return self.process.returncode == 0

    def wifi(self, available):
        self._mark("wifi_down", not available)

    def storage(self, works):
        self._mark("storage_broken", not works)

    def _mark(self, name, present):
        if present:
            (self.directory / name).touch()
        else:
            (self.directory / name).unlink(missing_ok=True)

    def read_flash(self, address, size):
        with open(self.directory / "flash.bin", "rb") as flash:
            flash.seek(address)
            return flash.read(size)

    def write_flash(self, address, content):
        """Before the first start: the rest of the memory is empty."""
        path = self.directory / "flash.bin"
        if not path.exists():
            path.write_bytes(b"\xff" * 4 * 1024 * 1024)
        with open(path, "r+b") as flash:
            flash.seek(address)
            flash.write(content)

    def settings(self):
        return b"".join(self.read_flash(address, 4096) for address in SETTINGS_SECTORS)

    def read_file(self, name):
        return (self.directory / name).read_bytes()

    def installed_firmware(self):
        """What the boot loader would install at the next start, or None (eboot_command.h in the ESP8266 core)."""
        path = self.directory / "rtc.bin"
        if not path.exists():
            return None
        command = path.read_bytes()[:128]
        magic, action, address, target, size = struct.unpack_from("<5I", command)
        if magic != 0xEB001000 or struct.unpack_from("<I", command, 124)[0] != crc32_msb(command[:124]):
            return None
        assert (action, target) == (1, 0)
        return self.read_flash(address, size)

    def log(self):
        return self.log_file.read_text(errors="replace")

    def screen(self):
        """What was drawn since the screen was last empty, without repetitions."""
        lines = [x[6:] for x in self.log().splitlines() if x.startswith("[tft] ")]
        last_clear = max((i for i, x in enumerate(lines) if x.startswith("clear")), default=-1)
        return [x.split(" ", 1)[1] for x in lines[last_clear + 1 :]]

    def get(self, path, **kwargs):
        return requests.get(self.url + path, timeout=10, **kwargs)

    def post(self, path, **kwargs):
        return requests.post(self.url + path, timeout=10, **kwargs)


@pytest.fixture
def new_clock(tmp_path):
    """Not started yet, and its memory is empty."""
    clock = Clock(tmp_path)
    yield clock
    clock.stop()


@pytest.fixture
def clock(tmp_path):
    clock = Clock(tmp_path).start()
    yield clock
    clock.stop()


@pytest.fixture(scope="module")
def shared_clock(tmp_path_factory):
    """For tests that leave the clock usable: a start takes a few seconds."""
    clock = Clock(tmp_path_factory.mktemp("clock")).start()
    yield clock
    clock.stop()
