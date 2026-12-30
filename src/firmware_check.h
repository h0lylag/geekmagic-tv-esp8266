#ifndef FIRMWARE_CHECK_H
#define FIRMWARE_CHECK_H

#include <Arduino.h>

// Checks a firmware file while it comes in. The build writes the length and a checksum of the whole file into it
// (elf2bin.py of the ESP8266 core); the updater of the core looks at the first byte only.
class FirmwareCheck {
public:
    void begin();
    void add(const uint8_t *data, size_t length);
    const char *error() const; // Call after the last byte: why the file must not be installed, or nullptr

private:
    uint32_t size;
    uint32_t crc;
    uint8_t firstByte;
    uint8_t stored[8]; // Length and checksum as found in the file
};

#endif
