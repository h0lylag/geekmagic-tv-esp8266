// The libraries first: display.h includes TFT_eSPI, which switches off names that they need (FS_NO_GLOBALS)
#include <LittleFS.h>

#include "storage.h"
#include "config.h"
#include "logger.h"

bool storageReady = false;

void clearImageDirectory() {
    if (!storageReady) {
        return;
    }
    Dir dir = LittleFS.openDir(IMAGE_DIR);
    int filesDeleted = 0;
    while (dir.next()) {
        String path = String(IMAGE_DIR) + dir.fileName(); // fileName() is without the directory
        if (LittleFS.remove(path)) {
            filesDeleted++;
        } else {
            logPrintf("Failed to delete: %s", path.c_str());
        }
    }
    logPrintf("Cleared %d files from image directory.", filesDeleted);
}

void storageInit() {
    storageReady = LittleFS.begin(); // Formats the storage when it cannot be read
    if (!storageReady) {
        logPrint(F("The image storage does not work: continuing without images"));
        return;
    }

    if (!LittleFS.exists(IMAGE_DIR)) {
        LittleFS.mkdir(IMAGE_DIR);
    }
    clearImageDirectory(); // Images are temporary
}
