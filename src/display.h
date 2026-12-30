#ifndef DISPLAY_H
#define DISPLAY_H

#include <Arduino.h>

struct DisplayState {
    char time[16];
    char date[16];
    char message[64]; // Shown below the date
    char ipInfo[24];
    bool showImage;
    char imagePath[64]; // The last image. Empty: there is none
    bool apMode;        // Shows the name and password of the clock's own network
    char apSSID[36];
    char apPassword[16];
};

extern DisplayState displayState;

void displayInit();
void displayUpdate(); // Draws what changed in displayState

void displayShowMessage(const String &msg); // Until the next displayUpdate()
void displayShowProgress(int percent);
void displayShowAPScreen(const char *ssid, const char *password, const char *ip);
void displayShowSafeMode();
void displayCycleNextPage(); // Between the clock and the image

void displaySetBrightness(int brightness); // 0 to 100
void displayToggleBacklight();

#endif
