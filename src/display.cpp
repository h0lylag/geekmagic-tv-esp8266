// The other libraries first: TFT_eSPI switches off names that they need (FS_NO_GLOBALS)
#include <ESP8266WiFi.h>
#include <LittleFS.h>

#include <TFT_eSPI.h>
#include <TJpg_Decoder.h>
#include <vector>

#include "display.h"
#include "config.h"
#include "logger.h"

#define FONT_SMALL 1
#define FONT_LABEL 2
#define FONT_TEXT 4
#define FONT_TIME 6 // Has digits and a few signs only

#define MARGIN_TOP 5

enum Screen {
    CLOCK,
    SETUP,
    IMAGE,
};

DisplayState displayState;

static TFT_eSPI tft;

// True after something else was drawn over the clock: the next clock is drawn completely
static bool screenOverwritten = true;

static bool drawJpegBlock(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t *bitmap) {
    if (y >= tft.height()) {
        return false;
    }
    tft.pushImage(x, y, w, h, bitmap);
    return true;
}

static int lineHeight(int font) {
    tft.setTextFont(font);
    return tft.fontHeight();
}

// Breaks a text at its spaces into lines that fit. A word that is too long gets a line of its own.
static std::vector<String> wrapText(const String &text, int font, int maxWidth) {
    std::vector<String> lines;
    String line;
    tft.setTextFont(font);
    for (unsigned start = 0; start < text.length();) {
        int space = text.indexOf(' ', start);
        unsigned end = space < 0 ? text.length() : space;
        if (line.length() && tft.textWidth(line + text.substring(start, end)) > maxWidth) {
            lines.push_back(line);
            line = "";
        }
        line += text.substring(start, end + 1); // With the space
        start = end + 1;
    }
    lines.push_back(line);
    return lines;
}

static void drawLines(const std::vector<String> &lines, int y, int font) {
    int height = lineHeight(font);
    for (const String &line : lines) {
        tft.drawString(line, tft.width() / 2, y, font);
        y += height;
    }
}

static void blankScreen() {
    tft.fillScreen(TFT_BLACK);
    screenOverwritten = true;
}

void displayInit() {
    logPrint(F("Display init..."));

    tft.init();
    tft.setRotation(0);
    tft.invertDisplay(true);

    // Shows broken pixels and wires
    for (uint32_t color : {TFT_RED, TFT_GREEN, TFT_BLUE, TFT_WHITE}) {
        tft.fillScreen(color);
        delay(500);
    }
    tft.fillScreen(TFT_BLACK);
    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.setTextDatum(MC_DATUM);
    tft.drawString("INIT", 120, 120, FONT_TEXT);

    TJpgDec.setJpgScale(1);
    TJpgDec.setSwapBytes(true);
    TJpgDec.setCallback(drawJpegBlock);

    displayState = {};
    strlcpy(displayState.time, "00:00", sizeof(displayState.time));

    pinMode(PIN_BACKLIGHT, OUTPUT);
    analogWriteFreq(1000);
    analogWriteRange(1023);
    analogWrite(PIN_BACKLIGHT, 0); // Full brightness, see writeBacklight
    delay(500);

    logPrint(F("Display init complete"));
}

static int backlightBrightness = 100; // Last brightness set, kept while the button has the backlight off
static bool backlightOn = true;

// Hardware is inverted: PWM 0 is bright, 1023 is off
static void writeBacklight(int brightness) {
    analogWrite(PIN_BACKLIGHT, map(brightness, 0, 100, 1023, 0));
}

void displaySetBrightness(int brightness) {
    backlightBrightness = constrain(brightness, 0, 100);
    backlightOn = true;
    writeBacklight(backlightBrightness);
    logPrintf("Brightness: %d%%", backlightBrightness);
}

void displayToggleBacklight() {
    backlightOn = !backlightOn;
    writeBacklight(backlightOn ? backlightBrightness : 0);
    logPrintf("Backlight %s", backlightOn ? "on" : "off");
}

// Draws a line that changed over the previous one. The background of the text covers the old text, so nothing flickers;
// only what sticks out on the right when the new text is narrower has to be erased.
static void drawOver(const char *text, int y, int font, int &previousWidth) {
    int height = lineHeight(font);
    int width = tft.textWidth(text);
    if (width < previousWidth) {
        tft.fillRect((tft.width() + width) / 2 + 2, y, previousWidth - width, height, TFT_BLACK);
    }
    previousWidth = width;
    tft.drawString(text, tft.width() / 2, y, font);
}

// The address at the top, the time and date in the middle of what is left, and the message below them. Draws only what
// changed: drawing everything every second would flicker.
static void renderClock() {
    static DisplayState shown = {};
    static int timeWidth = 0;
    static int dateWidth = 0;

    // When the address appears or disappears, everything moves
    bool hasIp = displayState.ipInfo[0] != '\0';
    if (hasIp != (shown.ipInfo[0] != '\0') && !screenOverwritten) {
        blankScreen();
    }
    if (screenOverwritten) { // The screen is empty: draw everything
        shown = {};
        timeWidth = 0;
        dateWidth = 0;
    }

    int timeHeight = lineHeight(FONT_TIME);
    int dateHeight = lineHeight(FONT_TEXT);
    int gap = timeHeight / 2;
    int top = hasIp ? MARGIN_TOP + lineHeight(FONT_SMALL) + 10 : MARGIN_TOP;
    int timeY = top + (tft.height() - top - (timeHeight + gap + dateHeight)) / 2;
    int dateY = timeY + timeHeight + gap;
    int messageY = dateY + dateHeight + lineHeight(FONT_LABEL) / 2;

    tft.startWrite(); // One transfer for everything is faster
    tft.setTextDatum(TC_DATUM);

    if (hasIp && strcmp(displayState.ipInfo, shown.ipInfo) != 0) {
        tft.setTextColor(TFT_DARKGREY, TFT_BLACK);
        tft.fillRect(0, MARGIN_TOP, tft.width(), lineHeight(FONT_SMALL) + 5, TFT_BLACK);
        tft.drawString(displayState.ipInfo, tft.width() / 2, MARGIN_TOP, FONT_SMALL);
    }

    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    if (strcmp(displayState.time, shown.time) != 0) {
        drawOver(displayState.time, timeY, FONT_TIME, timeWidth);
    }
    if (strcmp(displayState.date, shown.date) != 0) {
        drawOver(displayState.date, dateY, FONT_TEXT, dateWidth);
    }
    if (strcmp(displayState.message, shown.message) != 0) {
        tft.fillRect(0, messageY, tft.width(), tft.height() - messageY, TFT_BLACK);
        if (displayState.message[0] != '\0') {
            drawLines(wrapText(displayState.message, FONT_LABEL, tft.width()), messageY, FONT_LABEL);
        }
    }

    tft.endWrite();
    shown = displayState;
}

static void renderSetupScreen() {
    tft.setTextDatum(TC_DATUM);

    int top = MARGIN_TOP;
    if (displayState.ipInfo[0] != '\0') {
        tft.setTextColor(TFT_DARKGREY, TFT_BLACK);
        tft.drawString(displayState.ipInfo, tft.width() / 2, top, FONT_SMALL);
        top += lineHeight(FONT_SMALL) + 20;
    }

    const struct {
        const char *text;
        int font;
        uint16_t color;
        int space; // Below it
    } lines[] = {
        {"AP Mode", FONT_TEXT, TFT_CYAN, 10},
        {"SSID:", FONT_LABEL, TFT_DARKGREY, 0},
        {displayState.apSSID, FONT_TEXT, TFT_WHITE, 10},
        {"Password:", FONT_LABEL, TFT_DARKGREY, 0},
        {displayState.apPassword, FONT_TEXT, TFT_WHITE, 0},
    };
    int height = 0;
    for (const auto &line : lines) {
        height += lineHeight(line.font) + line.space;
    }
    int y = top + (tft.height() - top - height) / 2;
    for (const auto &line : lines) {
        tft.setTextColor(line.color, TFT_BLACK);
        tft.drawString(line.text, tft.width() / 2, y, line.font);
        y += lineHeight(line.font) + line.space;
    }
}

static void renderImage(const char *path) {
    if (!LittleFS.exists(path)) {
        displayShowMessage(F("Image not found"));
        return;
    }

    File file = LittleFS.open(path, "r");
    if (!file) {
        String error = String(F("Failed to open image file: ")) + path;
        displayShowMessage(error);
        logPrint(error);
        return;
    }
    tft.startWrite(); // One transfer for the whole image is faster
    JRESULT result = TJpgDec.drawFsJpg(0, 0, file);
    tft.endWrite();
    file.close();
    if (result != JDR_OK) {
        String error = String(F("JPEG Decode Failed\nCode: ")) + String(result);
        displayShowMessage(error);
        logPrint(error);
    }
}

void displayUpdate() {
    static Screen lastScreen = CLOCK;
    Screen screen = CLOCK;
    if (displayState.showImage && displayState.imagePath[0] != '\0') {
        screen = IMAGE;
    } else if (displayState.apMode) {
        screen = SETUP;
    }

    // After another screen or a message, start with an empty one. Not between two images: that would flash.
    if (screen != lastScreen || (screenOverwritten && screen != IMAGE)) {
        blankScreen();
        lastScreen = screen;
    }

    switch (screen) {
    case IMAGE:
        renderImage(displayState.imagePath);
        break;
    case SETUP:
        renderSetupScreen();
        screenOverwritten = false;
        break;
    case CLOCK:
        renderClock();
        screenOverwritten = false;
        break;
    }
}

void displayShowMessage(const String &msg) {
    std::vector<String> lines;
    for (int start = 0, end = 0; end >= 0; start = end + 1) {
        end = msg.indexOf('\n', start);
        String part = end < 0 ? msg.substring(start) : msg.substring(start, end);
        for (const String &line : wrapText(part, FONT_TEXT, tft.width())) {
            lines.push_back(line);
        }
    }

    blankScreen();
    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.setTextDatum(MC_DATUM);
    drawLines(lines, (tft.height() - (int)lines.size() * lineHeight(FONT_TEXT)) / 2, FONT_TEXT);
}

void displayShowProgress(int percent) {
    tft.fillRect(20, 130, 200, 20, TFT_BLACK);
    tft.drawRect(20, 130, 200, 20, TFT_WHITE);
    tft.fillRect(22, 132, percent * 196 / 100, 16, TFT_BLUE);
}

void displayShowAPScreen(const char *ssid, const char *password, const char *ip) {
    logPrint(F("Switching to AP screen"));
    displayState.apMode = true;
    displayState.showImage = false;
    strlcpy(displayState.apSSID, ssid, sizeof(displayState.apSSID));
    strlcpy(displayState.apPassword, password, sizeof(displayState.apPassword));
    strlcpy(displayState.ipInfo, ip, sizeof(displayState.ipInfo));
    displayUpdate();
}

void displayShowSafeMode() {
    displayShowMessage("Safe mode\n" + WiFi.localIP().toString());
}

void displayCycleNextPage() {
    if (displayState.apMode) {
        logPrint(F("Page cycling disabled in AP mode"));
        return;
    }

    if (displayState.showImage) {
        logPrint(F("Cycling to clock page"));
        displayState.showImage = false;
    } else if (displayState.imagePath[0] != '\0' && LittleFS.exists(displayState.imagePath)) {
        logPrint(F("Cycling to image page"));
        displayState.showImage = true;
    } else {
        logPrint(F("No image available, staying on clock page"));
    }
    displayUpdate();
}
