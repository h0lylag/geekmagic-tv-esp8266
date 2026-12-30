#ifndef LOGGER_H
#define LOGGER_H

#include <Arduino.h>

// To the serial port, and to a buffer with the latest lines for /log
void logPrint(const String &msg);
void logPrintf(const char *format, ...);
String logGetAll();

#endif
