#include "button.h"
#include "config.h"
#include "display.h"
#include "logger.h"
#include "settings.h"
#include "startup.h"
#include "storage.h"
#include "webserver.h"
#include "wifi_setup.h"
#include <Arduino.h>
#include <ArduinoOTA.h>
#include <ESP8266WiFi.h>
#include <ESP8266mDNS.h>
#include <time.h>

static unsigned long lastDisplayUpdate = 0;

static void setupMDNS() {
    if (!MDNS.begin(MDNS_HOSTNAME)) {
        Serial.println(F("mDNS failed"));
        return;
    }

    MDNS.addService("http", "tcp", WEB_SERVER_PORT);
    MDNS.addServiceTxt("http", "tcp", "model", "SmartClock");
    MDNS.addServiceTxt("http", "tcp", "vendor", "Custom");
    MDNS.addServiceTxt("http", "tcp", "api", "geekmagic");

    Serial.println(F("mDNS started: " MDNS_HOSTNAME ".local"));
}

static void setupOTA() {
    ArduinoOTA.setHostname(OTA_HOSTNAME);
    ArduinoOTA.setPassword(OTA_PASSWORD);

    ArduinoOTA.onStart([]() {
        String type = (ArduinoOTA.getCommand() == U_FLASH) ? "firmware" : "filesystem";
        Serial.println("OTA Start: " + type);
        displayShowMessage(F("OTA Update..."));
    });

    ArduinoOTA.onEnd([]() {
        Serial.println(F("OTA Complete"));
        startupFinished(); // ArduinoOTA restarts the clock
        displayShowMessage(F("Success!"));
    });

    ArduinoOTA.onProgress([](unsigned int progress, unsigned int total) {
        int percent = (progress * 100) / total;
        Serial.printf("Progress: %u%%\n", percent);

        static int lastPercent = -1;
        if (percent != lastPercent) {
            tft.fillRect(20, 130, 200, 20, TFT_BLACK);
            tft.drawRect(20, 130, 200, 20, TFT_WHITE);
            tft.fillRect(22, 132, (percent * 196) / 100, 16, TFT_BLUE);
            lastPercent = percent;
        }
    });

    ArduinoOTA.onError([](ota_error_t error) {
        Serial.printf("OTA Error[%u]: ", error);
        displayShowMessage(F("OTA Failed!"));
    });

    ArduinoOTA.begin();
    Serial.println(F("OTA ready"));
}

// After repeated crashes: only what is needed to install other firmware. Leave new features out of here.
static void setupSafeMode() {
    logPrint(F("Too many crashes: starting in safe mode"));
    displayInit();
    setupWiFi();
    webserverInitSafeMode();
    if (!wifiFailsafeMode) {
        displayShowSafeMode();
    }
    logPrint(F("Safe mode ready"));
}

void setup() {
    Serial.begin(115200);
    delay(100);

    loggerInit();
    logPrint(F("SmartClock starting, firmware " FIRMWARE_VERSION_STRING));

    startupBegin();
    settingsLoad();

    // Only the user switches the power on. A crash must not count, or it would erase the settings and the WiFi network.
    if (startedByPower) {
        powerCycleCount();
        if (powerCycleCheckReset()) {
            displayInit();
            factoryReset();
        }
    }

    if (safeMode) {
        setupSafeMode();
        return;
    }

    displayInit();
    currentBrightness = appSettings.brightness;
    currentTheme = appSettings.theme;
    displaySetBrightness(currentBrightness);
    buttonInit();

    displayShowMessage(F("SmartClock\nInitializing..."));
    delay(2000);

    storageInit();
    setupWiFi();

    if (!wifiFailsafeMode) {
        configTime(0, 0, NTP_SERVER); // The system clock runs in UTC; clockUpdate adds the offset
        setupMDNS();
        setupOTA();
    } else {
        logPrint(F("NTP/mDNS/OTA: Skipped (failsafe mode)"));
    }

    webserverInit();

    if (!displayState.apMode) {
        displayShowMessage(F("Ready!"));
        delay(2000);
    }
    displayUpdate();

    logPrintf("Setup complete. IP: %s",
              (wifiFailsafeMode ? WiFi.softAPIP() : WiFi.localIP()).toString().c_str());
}

// Puts the time, date and address for the clock screen in displayState
static void clockUpdate() {
    time_t now = time(nullptr);
    if (now < 1600000000) { // Not synchronised yet
        strlcpy(displayState.line1, "--:--:--", sizeof(displayState.line1));
        displayState.date[0] = '\0';
    } else {
        now += appSettings.gmtOffset;
        struct tm local;
        gmtime_r(&now, &local);
        strftime(displayState.line1, sizeof(displayState.line1), "%H:%M:%S", &local);
        strftime(displayState.date, sizeof(displayState.date), "%d-%m-%Y", &local);
    }
    strlcpy(displayState.ipInfo, WiFi.localIP().toString().c_str(), sizeof(displayState.ipInfo));
}

void loop() {
    startupLoop();
    powerCycleWindowCheck();
    monitorWiFi();

    if (safeMode) {
        webserverHandle();
        yield();
        return;
    }

    ButtonPress buttonPress = buttonUpdate();
    if (buttonPress == BUTTON_SHORT) {
        displayCycleNextPage();
    } else if (buttonPress == BUTTON_LONG) {
        displayToggleBacklight();
    }

    displayState.apMode = wifiFailsafeMode;
    if (!wifiFailsafeMode) {
        ArduinoOTA.handle();
        MDNS.update();
        clockUpdate();
    }

    webserverHandle();

    if (millis() - lastDisplayUpdate > DISPLAY_UPDATE_INTERVAL) {
        if (!displayState.showImage) {
            displayUpdate();
        }
        lastDisplayUpdate = millis();
    }

    yield();
}
