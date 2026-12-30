#ifndef CONFIG_H
#define CONFIG_H

// Pin definitions
#define PIN_BACKLIGHT 5
#define PIN_BUTTON 4

// Display settings
#define DISPLAY_WIDTH 240
#define DISPLAY_HEIGHT 240

// WiFi settings
#define WIFI_AP_NAME "SmartClock-Setup"
// AP password is auto-generated (8-digit numeric) at runtime
#define WIFI_TIMEOUT 180
#define WIFI_RETRY_ATTEMPTS 5
#define WIFI_RETRY_DELAY_MS 2000
#define WIFI_CONNECTION_TIMEOUT 30000  // 30 seconds per attempt
#define WIFI_MONITOR_INTERVAL 60000    // Check WiFi every 60 seconds
#define WIFI_RECONNECT_INTERVAL 300000 // Try to reconnect every 5 minutes in AP mode

// mDNS settings
#define MDNS_HOSTNAME "smartclock"

// OTA settings
#define OTA_HOSTNAME "smartclock"
#ifndef OTA_PASSWORD // Set your own with a build flag, see CONTRIBUTING.md
#define OTA_PASSWORD "admin"
#endif

// Time
#define NTP_SERVER "pool.ntp.org"
#define GMT_OFFSET_MIN -43200 // Seconds
#define GMT_OFFSET_MAX 50400

// Web server
#define WEB_SERVER_PORT 80
#define UPLOAD_TIMEOUT_MS 10000 // An upload that is silent for longer has failed

// Update intervals
#define DISPLAY_UPDATE_INTERVAL 1000

// Button settings
#define BUTTON_DEBOUNCE_MS 50
#define BUTTON_SHORT_PRESS_MAX_MS 800
#define BUTTON_LONG_PRESS_MIN_MS 2000

// Settings: two sectors of 4096 bytes between the file system and the WiFi data of the SDK, in every layout for
// 4 MB of flash (eagle.flash.4m*.ld). The first is where the EEPROM library, and so older firmware, keeps its data.
#define SETTINGS_SECTOR 0x3FB
#define SETTINGS_SECTOR_2 0x3FA

// Starting
#define SAFE_MODE_THRESHOLD 5 // After this many unfinished starts in a row the next one is in safe mode
#define STABLE_AFTER_MS 60000 // The start is finished when the main loop has run for this long

// Filesystem
#define IMAGE_DIR "/image/"

// Highest theme number that is accepted (only stored, for the GeekMagic integration)
#define THEME_MAX 10

#endif
