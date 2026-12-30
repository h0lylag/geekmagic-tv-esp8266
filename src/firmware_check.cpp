#include "firmware_check.h"
#include <coredecls.h>

#define STORED_AT 4112 // Where the length and the checksum are. They count as zeros in the checksum.
#define FIRMWARE_MAGIC 0xE9

void FirmwareCheck::begin() {
    size = 0;
    crc = 0xFFFFFFFF;
    firstByte = 0;
    memset(stored, 0, sizeof(stored));
}

void FirmwareCheck::add(const uint8_t *data, size_t length) {
    if (size == 0 && length) {
        firstByte = data[0];
    }
    while (length) {
        size_t part;
        if (size >= STORED_AT && size < STORED_AT + sizeof(stored)) {
            const uint8_t zero = 0;
            stored[size - STORED_AT] = *data;
            crc = crc32(&zero, 1, crc);
            part = 1;
        } else {
            part = size < STORED_AT ? min(length, (size_t)(STORED_AT - size)) : length;
            crc = crc32(data, part, crc);
        }
        data += part;
        length -= part;
        size += part;
    }
}

static uint32_t readWord(const uint8_t *data) {
    return data[0] | data[1] << 8 | data[2] << 16 | (uint32_t)data[3] << 24;
}

const char *FirmwareCheck::error() const {
    if (firstByte != FIRMWARE_MAGIC) {
        return "this is not a firmware file";
    }
    if (size < STORED_AT + sizeof(stored) || readWord(stored) != size || readWord(stored + 4) != crc) {
        return "the file is damaged or incomplete, download it again";
    }
    return nullptr;
}
