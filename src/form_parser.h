#ifndef FORM_PARSER_H
#define FORM_PARSER_H

#include <ESP8266WebServer.h>

// The library's web server waits for ever when a connection is lost during an upload: the clock then stands still
// until it is switched off. WebServer is the same server with its two functions that read uploads replaced. It needs
// a class of its own: WiFiManager uses ESP8266WebServer, and the linker would keep only one version of each function.
class ClockWiFiServer : public WiFiServer {
public:
    using WiFiServer::WiFiServer;
};
using WebServer = esp8266webserver::ESP8266WebServerTemplate<ClockWiFiServer>;

template <>
int WebServer::_uploadReadByte(WiFiClient &client);
template <>
bool WebServer::_parseForm(WiFiClient &client, const String &boundary, uint32_t length);

#endif
