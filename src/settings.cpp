#include <ArduinoJson.h>
#include <coredecls.h>
#include <memory>

#include "settings.h"
#include "config.h"
#include "logger.h"

// Two flash sectors hold a record each: a header and the settings as JSON. A save writes the sector with the older
// record, so when the power fails meanwhile the other one is still there.
#define FLASH_SECTOR_BYTES 4096
#define RECORD_MAGIC 0x5E771265
#define RECORD_TEXT_SIZE 1024

#define POWER_CYCLE_THRESHOLD 5 // Factory reset after 5 quick power cycles
#define POWER_CYCLE_WINDOW_MS 10000

// Up to 2.2.4 and in early dev builds: a magic number, then this structure
#define OLD_MAGIC 0xCAFE
#define OLD_VERSION 2
struct OldSettings {
    uint16_t magic;
    uint16_t version;
    uint16_t padding;
    uint16_t brightness[2]; // 32-bit numbers, but not aligned
    uint16_t theme[2];
    uint8_t lastImage[64];
    uint16_t gmtOffset[2];
    uint16_t valid[2];
    uint16_t crc[2];
};
static_assert(sizeof(OldSettings) == 90, "must be as old firmware wrote it");

struct RecordHeader {
    uint32_t magic;
    uint32_t sequence; // The highest is the newest
    uint32_t length;
    uint32_t crc; // Of the sequence, the length and the text
};

struct Record {
    RecordHeader header;
    char text[RECORD_TEXT_SIZE];
};

Settings appSettings;

static const uint32_t sectors[2] = {SETTINGS_SECTOR, SETTINGS_SECTOR_2};
static int newest = 0; // Index in sectors
static uint32_t newestSequence = 0;
static uint8_t powerCycles = 0;

static uint32_t recordCrc(const Record &record) {
    uint32_t crc = crc32(&record.header.sequence, sizeof(uint32_t) * 2);
    return crc32(record.text, record.header.length, crc);
}

static bool readRecord(int index, Record &record) {
    uint32_t address = sectors[index] * FLASH_SECTOR_BYTES;
    return ESP.flashRead(address, reinterpret_cast<uint32_t *>(&record), sizeof(record)) &&
           record.header.magic == RECORD_MAGIC && record.header.length < sizeof(record.text) &&
           record.header.crc == recordCrc(record);
}

static void toJson(JsonDocument &doc) {
    doc["brightness"] = appSettings.brightness;
    doc["theme"] = appSettings.theme;
    doc["gmtOffset"] = appSettings.gmtOffset;
    doc["powerCycles"] = powerCycles;
}

// Takes a number that is there and in range; otherwise the default stays
template <typename T>
static void take(JsonVariantConst value, T &setting, T lowest, T highest) {
    if (value.is<T>() && value.as<T>() >= lowest && value.as<T>() <= highest) {
        setting = value.as<T>();
    }
}

static void fromJson(const JsonDocument &doc) {
    take(doc["brightness"], appSettings.brightness, 0, 100);
    take(doc["theme"], appSettings.theme, 0, THEME_MAX);
    take(doc["gmtOffset"], appSettings.gmtOffset, (long)GMT_OFFSET_MIN, (long)GMT_OFFSET_MAX);
    take(doc["powerCycles"], powerCycles, (uint8_t)0, (uint8_t)255);
}

static int32_t oldNumber(const uint16_t *halves) {
    return (int32_t)(halves[0] | (uint32_t)halves[1] << 16);
}

// The checksum of old firmware: the usual CRC-32, over everything between the magic number and the checksum
static uint32_t oldCrc(const uint8_t *data, size_t length) {
    uint32_t crc = 0xFFFFFFFF;
    while (length--) {
        crc ^= *data++;
        for (int bit = 0; bit < 8; bit++) {
            crc = crc & 1 ? crc >> 1 ^ 0xEDB88320 : crc >> 1;
        }
    }
    return ~crc;
}

static bool loadOldSettings() {
    alignas(4) uint8_t raw[92];
    OldSettings old;
    if (!ESP.flashRead(SETTINGS_SECTOR * FLASH_SECTOR_BYTES, reinterpret_cast<uint32_t *>(raw), sizeof(raw))) {
        return false;
    }
    memcpy(&old, raw, sizeof(old));
    if (old.magic != OLD_MAGIC || old.version != OLD_VERSION ||
        (uint32_t)oldNumber(old.crc) != oldCrc(raw + 2, sizeof(old) - 2 - sizeof(uint32_t))) {
        return false;
    }
    JsonDocument doc;
    doc["brightness"] = oldNumber(old.brightness);
    doc["theme"] = oldNumber(old.theme);
    doc["gmtOffset"] = oldNumber(old.gmtOffset);
    fromJson(doc);
    return true;
}

void settingsLoad() {
    settingsReset();
    powerCycles = 0;
    newest = 0; // Without a record the first save goes to the second sector, so settings of old firmware stay
    newestSequence = 0;

    auto record = std::unique_ptr<Record>(new Record);
    JsonDocument doc;
    bool found = false;
    for (int index = 0; index < 2; index++) {
        if (readRecord(index, *record) &&
            (!found || (int32_t)(record->header.sequence - newestSequence) > 0) &&
            !deserializeJson(doc, record->text, record->header.length)) {
            found = true;
            newest = index;
            newestSequence = record->header.sequence;
        }
    }
    if (found) {
        // The loop may have ended with the older or a damaged record
        readRecord(newest, *record);
        deserializeJson(doc, record->text, record->header.length);
        fromJson(doc);
        Serial.println(F("Settings loaded"));
    } else if (loadOldSettings()) {
        logPrint(F("Settings taken over from the previous firmware"));
        settingsSave();
    } else {
        logPrint(F("No settings found, using the defaults"));
        settingsSave();
    }
}

void settingsSave() {
    auto record = std::unique_ptr<Record>(new Record);
    JsonDocument doc;
    toJson(doc);
    String text;
    serializeJson(doc, text);
    if (text.length() >= sizeof(record->text)) {
        logPrint(F("Settings NOT saved: too long"));
        return;
    }
    if (readRecord(newest, *record) && record->header.length == text.length() &&
        memcmp(record->text, text.c_str(), text.length()) == 0) {
        return; // Saves wear of the flash memory
    }

    memset(record.get(), 0, sizeof(Record));
    memcpy(record->text, text.c_str(), text.length());
    record->header.magic = RECORD_MAGIC;
    record->header.sequence = newestSequence + 1;
    record->header.length = text.length();
    record->header.crc = recordCrc(*record);

    int target = 1 - newest;
    if (!ESP.flashEraseSector(sectors[target]) ||
        !ESP.flashWrite(sectors[target] * FLASH_SECTOR_BYTES, reinterpret_cast<uint32_t *>(record.get()), sizeof(Record)) ||
        !readRecord(target, *record)) {
        logPrint(F("Settings NOT saved: the flash memory does not work"));
        return;
    }
    newest = target;
    newestSequence++;
}

void settingsReset() {
    appSettings = Settings();
}

void powerCycleCount() {
    powerCycles++;
    settingsSave();
    Serial.printf("Power cycle count: %d/%d\n", powerCycles, POWER_CYCLE_THRESHOLD);
}

bool powerCycleCheckReset() {
    if (powerCycles < POWER_CYCLE_THRESHOLD) {
        return false;
    }
    logPrint(F("Switched on five times in a row: factory reset"));
    powerCycles = 0; // factoryReset saves it
    return true;
}

void powerCycleWindowCheck() {
    if (powerCycles && millis() > POWER_CYCLE_WINDOW_MS) {
        powerCycles = 0;
        settingsSave();
    }
}
