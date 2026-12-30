#include "form_parser.h"
#include "config.h"

// The next byte, or -1 when the connection is lost or silent for too long
template <>
int WebServer::_uploadReadByte(WiFiClient &client) {
    int value = client.read();
    for (unsigned long start = millis(); value < 0; value = client.read()) {
        if (!client.available() && (!client.connected() || millis() - start > UPLOAD_TIMEOUT_MS)) {
            return -1;
        }
        yield();
    }
    return value;
}

// Reads a form with files (multipart/form-data). Works like the function in Parsing-impl.h of the library, except that
// it stops when the data stops. A handler that got a complete file then still gets UPLOAD_FILE_ABORTED.
template <>
bool WebServer::_parseForm(WiFiClient &client, const String &boundary, uint32_t length) {
    const String delimiter = "--" + boundary;
    bool fileStarted = false;
    String line;

    auto readLine = [&]() {
        line = "";
        int value;
        while ((value = _uploadReadByte(client)) >= 0) {
            if (value == '\n') {
                if (line.endsWith("\r")) {
                    line.remove(line.length() - 1);
                }
                return true;
            }
            line += (char)value;
        }
        return false;
    };
    auto stop = [&]() { return fileStarted ? _parseFormUploadAborted() : false; };
    auto callHandler = [&](HTTPUploadStatus status) {
        _currentUpload->status = status;
        if (_currentHandler && _currentHandler->canUpload(_currentUri)) {
            _currentHandler->upload(*this, _currentUri, *_currentUpload);
        }
    };

    for (int blank = 0; blank < 3 && line.isEmpty(); blank++) {
        if (!readLine()) {
            return false;
        }
    }
    if (line != delimiter) {
        return false;
    }

    delete[] _postArgs;
    _postArgs = new RequestArgument[WEBSERVER_MAX_POST_ARGS];
    _postArgsLen = 0;

    for (bool lastPart = false; !lastPart;) {
        // The headers of this part, up to an empty line
        String name, filename, type = F("text/plain");
        bool isFile = false;
        do {
            if (!readLine()) {
                return stop();
            }
            String header = line;
            header.toLowerCase();
            if (header.startsWith(F("content-disposition:"))) {
                int start = header.indexOf(F(" name=\""));
                if (start >= 0) {
                    start += 7;
                    name = line.substring(start, line.indexOf('"', start));
                }
                start = header.indexOf(F("filename=\""));
                if (start >= 0) {
                    isFile = true;
                    filename = line.substring(start + 10, line.lastIndexOf('"'));
                }
            } else if (header.startsWith(F("content-type:"))) {
                type = line.substring(13);
                type.trim();
            }
        } while (line.length());

        if (!isFile) {
            String value;
            while (true) {
                if (!readLine() && line != delimiter + "--") {
                    return stop();
                }
                if (line.startsWith(delimiter)) {
                    break;
                }
                if (value.length()) {
                    value += '\n';
                }
                value += line;
            }
            if (_postArgsLen >= WEBSERVER_MAX_POST_ARGS) {
                return stop();
            }
            _postArgs[_postArgsLen].key = name;
            _postArgs[_postArgsLen++].value = value;
            lastPart = line == delimiter + "--";
            continue;
        }

        _currentUpload.reset(new HTTPUpload());
        if (filename == F("blob") && hasArg(F("filename"))) { // A script that sends data instead of a file
            filename = arg(F("filename"));
        }
        _currentUpload->name = name;
        _currentUpload->filename = filename;
        _currentUpload->type = type;
        _currentUpload->totalSize = 0;
        _currentUpload->currentSize = 0;
        _currentUpload->contentLength = length;
        fileStarted = true;
        callHandler(UPLOAD_FILE_START);
        _currentUpload->status = UPLOAD_FILE_WRITE; // _uploadWriteByte calls the handler when its buffer is full

        // The file ends at a line break and the delimiter
        const String end = "\r\n" + delimiter;
        size_t matched = 0;
        while (matched < end.length()) {
            int value = _uploadReadByte(client);
            if (value < 0) {
                return stop();
            }
            if ((char)value == end[matched]) {
                matched++;
                continue;
            }
            for (size_t i = 0; i < matched; i++) {
                _uploadWriteByte(end[i]);
            }
            matched = (char)value == end[0]; // Its first character occurs only once in it
            if (!matched) {
                _uploadWriteByte(value);
            }
        }
        callHandler(UPLOAD_FILE_WRITE);
        _currentUpload->totalSize += _currentUpload->currentSize;
        callHandler(UPLOAD_FILE_END);

        // "--" follows the last part. Some clients leave out the line break after it.
        if (!readLine() && line != "--") {
            return stop();
        }
        lastPart = line == "--";
    }

    // The fields of the form come before the arguments in the address
    int total = min(WEBSERVER_MAX_POST_ARGS - _postArgsLen, _currentArgCount);
    for (int i = 0; i < total; i++) {
        _postArgs[_postArgsLen++] = _currentArgs[i];
    }
    delete[] _currentArgs;
    _currentArgs = new RequestArgument[_postArgsLen];
    for (int i = 0; i < _postArgsLen; i++) {
        _currentArgs[i] = _postArgs[i];
    }
    _currentArgCount = _postArgsLen;
    delete[] _postArgs;
    _postArgs = nullptr;
    _postArgsLen = 0;
    return true;
}
