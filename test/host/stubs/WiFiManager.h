// Stand-in for the WiFi setup portal: only a page to see whether its web server can be reached.
#pragma once
#include <Arduino.h>
#include <ESP8266WebServer.h>
#include <ESP8266WiFi.h>
#include <functional>
#include <memory>

class WiFiManager {
public:
    std::unique_ptr<ESP8266WebServer> server;

    void setConfigPortalTimeout(unsigned long seconds) { timeout = seconds * 1000; }
    void setMenu(const char *[], uint8_t) {}
    void setShowInfoUpdate(bool) {}
    void setWebServerCallback(std::function<void()> function) { callback = function; }
    void resetSettings() {
        puts("[wifimanager] reset");
        fflush(stdout);
    }
    bool autoConnect(const char *name, const char *password) {
        return WiFi.status() == WL_CONNECTED || startConfigPortal(name, password);
    }
    bool startConfigPortal(const char *, const char *) {
        puts("[wifimanager] portal");
        fflush(stdout);
        server.reset(new ESP8266WebServer(80));
        if (callback) {
            callback(); // Before the pages of the portal: the first handler for an address is used
        }
        server->on("/", [this]() { server->send(200, "text/plain", "portal"); });
        server->on("/update", [this]() { server->send(200, "text/plain", "portal update"); });
        server->on("/u", HTTP_POST, [this]() { server->send(200, "text/plain", "portal updated"); });
        server->begin();
        for (unsigned long start = millis(); millis() - start < timeout; delay(10)) {
            server->handleClient();
        }
        server->stop();
        server.reset();
        return false;
    }

private:
    unsigned long timeout = 0;
    std::function<void()> callback;
};
