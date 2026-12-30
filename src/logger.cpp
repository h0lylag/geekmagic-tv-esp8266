#include "logger.h"

#define LOG_LINES 20
#define LOG_LINE_LENGTH 128

static char logLines[LOG_LINES][LOG_LINE_LENGTH]; // A ring: when it is full, a new line replaces the oldest one
static int nextLine = 0;
static int lineCount = 0;

void logPrint(const String &msg) {
    Serial.println(msg);

    strlcpy(logLines[nextLine], msg.c_str(), LOG_LINE_LENGTH);
    nextLine = (nextLine + 1) % LOG_LINES;
    lineCount = min(lineCount + 1, LOG_LINES);
}

void logPrintf(const char *format, ...) {
    char buffer[LOG_LINE_LENGTH];
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);

    logPrint(buffer);
}

String logGetAll() {
    String result;
    result.reserve(LOG_LINES * LOG_LINE_LENGTH);

    int oldest = lineCount < LOG_LINES ? 0 : nextLine;
    for (int i = 0; i < lineCount; i++) {
        result += logLines[(oldest + i) % LOG_LINES];
        result += '\n';
    }
    return result;
}
