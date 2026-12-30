#include "startup.h"
#include "config.h"
#include "logger.h"
#include <user_interface.h>

bool safeMode = false;
bool startedByPower = true;

// In the memory of the real-time clock: that survives a crash, is lost without power, and does not wear out.
#define UNFINISHED_STARTS_MAGIC 0x5AFE0001
#define UNFINISHED_STARTS_OFFSET 64 // In words. The first 32 are used by the firmware updater.

struct UnfinishedStarts {
    uint32_t magic;
    uint32_t count;
};

static bool finished = false;

static void writeUnfinishedStarts(uint32_t count) {
    UnfinishedStarts starts = {UNFINISHED_STARTS_MAGIC, count};
    ESP.rtcUserMemoryWrite(UNFINISHED_STARTS_OFFSET, reinterpret_cast<uint32_t *>(&starts), sizeof(starts));
}

void startupBegin() {
    uint32_t reason = ESP.getResetInfoPtr()->reason;
    startedByPower = reason == REASON_DEFAULT_RST || reason == REASON_EXT_SYS_RST; // The second is a reset button

    UnfinishedStarts starts = {0, 0};
    ESP.rtcUserMemoryRead(UNFINISHED_STARTS_OFFSET, reinterpret_cast<uint32_t *>(&starts), sizeof(starts));
    if (startedByPower || starts.magic != UNFINISHED_STARTS_MAGIC) {
        starts.count = 0;
    }
    logPrintf("Reset reason: %s, unfinished starts: %u", ESP.getResetReason().c_str(), (unsigned)starts.count);

    safeMode = starts.count >= SAFE_MODE_THRESHOLD;
    writeUnfinishedStarts(starts.count + 1);
}

void startupFinished() {
    finished = true;
    writeUnfinishedStarts(0);
}

void startupLoop() {
    static unsigned long loopStart = millis();
    // Safe mode proves nothing about the normal start: it ends with a power cycle or restartClock()
    if (!finished && !safeMode && millis() - loopStart > STABLE_AFTER_MS) {
        startupFinished();
    }
}

void restartClock() {
    startupFinished();
    ESP.restart();
}
