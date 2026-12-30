#ifndef STARTUP_H
#define STARTUP_H

#include <Arduino.h>

extern bool safeMode;       // True after several starts in a row that ended in a crash: only WiFi and the updater run
extern bool startedByPower; // True when the power was switched on, false after a crash or a restart

void startupBegin();    // First thing at every start: counts it as unfinished
void startupLoop();     // Call often from loop(): a clock that keeps running has started properly
void startupFinished(); // Forgets the unfinished starts
void restartClock();    // Restarts on purpose. ESP.restart() alone would count as an unfinished start.

#endif
