"""Makes the emulator of the ESP8266 core behave like the chip. Used by build.sh: patch_core.py <directory of the core>.

What is removed here is in host.cpp.
"""

import re
import sys
from pathlib import Path

MOCK = Path(sys.argv[1]) / "tests" / "host" / "common"


def patch(name, *changes):
    path = MOCK / name
    text = path.read_text()
    for pattern, replacement in changes:
        text, count = re.subn(pattern, replacement, text, flags=re.MULTILINE)
        if not count:
            raise SystemExit(f"{name}: nothing matches {pattern}")
    path.write_text(text)


def function(signature):
    """A function that starts at the beginning of a line, with its body."""
    return rf"^{signature}\([^)]*\)\n\{{\n(?:[^}}].*\n|\n)*\}}\n"


# glibc 2.38 and later have these functions themselves
patch("mock.h", (r"^.*size_t strlc(at|py)\(.*\n", ""))
(MOCK / "strl.cpp").write_text("")

# A connection closed by the other side was never noticed: "read nothing" was the same as "nothing yet"
patch("ClientContextSocket.cpp", (r"(^ssize_t mockFillInBuf(?:.*\n)*?)        return 0;", r"\1        return ccinbufsize ? 0 : -1;"))

# Flash, resets and the installation of firmware
patch(
    "MockEsp.cpp",
    (function(r"bool EspClass::flash(?:EraseSector|Write|Read)"), ""),
    (function(r"void eboot_command_write"), ""),
    (function(r"String EspClass::getResetReason"), ""),
    (function(r"uint32_t EspClass::getFreeSketchSpace"), ""),
)
patch("flash_hal.h", (r"^#define FS_start 0$", "#define FS_start 0x40500000"), (r"^#define FS_end 0$", "#define FS_end 0x405FA000"))
patch(
    "flash_hal_mock.cpp",
    (r'^#include "flash_hal.h"$', '#include "flash_hal.h"\n\nbool hostStorageBroken();'),
    (r"^(int32_t flash_hal_(?:read|write|erase)\(.*\n\{)$", r"\1\n    if (hostStorageBroken()) return -1;"),
)

# Time can run faster, see SPEED in host.cpp
patch(
    "Arduino.cpp",
    (r"^static struct timeval gtod0.*$", r"\g<0>\nunsigned hostSpeed();"),
    (r"return (\(\(time.tv_sec.*);$", r"return (\1) * hostSpeed();"),
    (r"usleep\((ms \* 1000|us)\)", r"usleep((\1) / hostSpeed())"),
)

# WiFi can be out of reach
patch(
    "user_interface.cpp",
    (r'^extern "C"$', '\nbool hostWiFiDown();\n\nextern "C"'),
    (r"return STATION_GOT_IP;", "return hostWiFiDown() ? STATION_NO_AP_FOUND : STATION_GOT_IP;"),
    (r"(wifi_softap_get_station_num\(void\)\n    \{\n        return) 2;", r"\1 0;"),
)

# Every clock needs its own port for updates with ArduinoOTA too
patch(
    "UdpContextSocket.cpp",
    (r"mockport < 1024 &&", "(mockport < 1024 || mockport == 8266) &&"),
    # Without a network there is no multicast, but ArduinoOTA does not need it
    (r"(can't join multicast group addr .*\n)            return false;", r"\1"),
)

# Deleting a UdpContext did not close it, so a later packet called a function of a deleted object
patch(
    "include/UdpContext.h",
    (r"~UdpContext\(\) \{ \}", "~UdpContext() { disconnect(); }"),
    (r"(return mockUDPPeekBytes\(_sock, &c,.*\)) \?: -1;", r"\1 ? c : -1;"),  # Was the number of bytes
)

# lwIP allows one server for each port. A second one gets no connections, without an error.
patch(
    "MockWiFiServerSocket.cpp",
    (r"SO_REUSEPORT", "SO_REUSEADDR"),
    (
        r'(perror\(MOCK "bind\(\)"\);\n        )exit\(EXIT_FAILURE\);',
        r"\1::close(sock);\n        _listen_pcb = int2pcb(-1);\n        return;",
    ),
)

# Writing to a connection that the other side had closed waited forever
patch("ClientContextSocket.cpp", (r"(^ssize_t mockWrite\(.*\n\{\n)", r"\1    if (sock < 0)\n        return -1;\n"))
