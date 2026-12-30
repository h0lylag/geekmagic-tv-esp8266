"""Makes a firmware file like the build does (tools/elf2bin.py in the ESP8266 core)."""

import random
import struct

STORED_AT = 4112  # Where the length and the checksum are; they count as zeros in the checksum


def crc32_msb(data):
    """CRC-32 with the highest bit first, as the ESP8266 core and its boot loader calculate it."""
    crc = 0xFFFFFFFF
    for byte in data:
        crc ^= byte << 24
        for _ in range(8):
            crc = (crc << 1 ^ 0x04C11DB7 if crc & 0x80000000 else crc << 1) & 0xFFFFFFFF
    return crc


def make_firmware(size=20000):
    content = bytearray(b"\xe9\x02\x02\x40" + random.Random(1).randbytes(size - 4))
    content[STORED_AT : STORED_AT + 8] = bytes(8)
    content[STORED_AT : STORED_AT + 8] = struct.pack("<II", size, crc32_msb(content))
    return bytes(content)
