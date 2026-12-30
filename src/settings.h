#ifndef SETTINGS_H
#define SETTINGS_H

#include <Arduino.h>

// Semantic version string (replaced by GitHub Action during release builds)
#ifndef FIRMWARE_VERSION_STRING
#define FIRMWARE_VERSION_STRING "dev"
#endif

// A new setting needs a default here, a line in toJson() and a line in fromJson() (settings.cpp). Clocks that do
// not have it yet get the default and keep their other settings.
struct Settings {
    int brightness = 70;
    int theme = 0;
    long gmtOffset = 3600; // Seconds. CET
};

extern Settings appSettings;

void settingsLoad();
void settingsSave(); // Does nothing when nothing changed
void settingsReset();

// Factory reset by the user: switching the power on five times, each time for less than ten seconds
void powerCycleCount(); // Call when the power was switched on
bool powerCycleCheckReset();
void powerCycleWindowCheck(); // Call often: clears the counter once the clock has been on for 10 seconds

#endif
