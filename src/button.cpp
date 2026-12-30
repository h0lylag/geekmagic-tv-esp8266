#include "button.h"
#include "config.h"
#include "logger.h"

// The button connects the pin to ground: LOW is pressed
static int lastReading = HIGH;
static int state = HIGH; // The reading once it is stable
static unsigned long lastChange = 0;
static unsigned long pressedAt = 0;
static bool pressed = false; // Stays false for a button that was already down at the start

void buttonInit() {
    pinMode(PIN_BUTTON, INPUT_PULLUP);
    lastReading = state = digitalRead(PIN_BUTTON);
    logPrintf("Button initialized on GPIO%d (INPUT_PULLUP)", PIN_BUTTON);
}

ButtonPress buttonUpdate() {
    int reading = digitalRead(PIN_BUTTON);
    if (reading != lastReading) {
        lastReading = reading;
        lastChange = millis();
    }
    if (reading == state || millis() - lastChange <= BUTTON_DEBOUNCE_MS) {
        return BUTTON_NONE;
    }
    state = reading;

    if (state == LOW) {
        pressed = true;
        pressedAt = millis();
        logPrint(F("Button pressed"));
        return BUTTON_NONE;
    }
    if (!pressed) {
        return BUTTON_NONE;
    }
    pressed = false;

    unsigned long duration = millis() - pressedAt;
    logPrintf("Button released after %lu ms", duration);
    if (duration >= BUTTON_LONG_PRESS_MIN_MS) {
        logPrint(F("Long press detected"));
        return BUTTON_LONG;
    }
    if (duration <= BUTTON_SHORT_PRESS_MAX_MS) {
        logPrint(F("Short press detected"));
        return BUTTON_SHORT;
    }
    return BUTTON_NONE; // Neither short nor long
}
