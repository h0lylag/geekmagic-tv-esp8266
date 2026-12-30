// The parts of the ESP8266 that the emulator of the core lacks, or does too simply to test with. A test controls
// them with environment variables and files in the working directory; see Clock in conftest.py.
//
// SPEED          How many times faster than normal the clock runs
// RESET_REASON   Why it starts: a number, REASON_... in user_interface.h
// POWER_CUT      The power fails halfway through this erase or write of the settings (1 is the first)
// flash.bin      The flash memory, except for the file system
// rtc.bin        The memory of the real-time clock. It starts with the command for the boot loader, as on the chip.
// wifi_down      When this file exists, the WiFi network is out of reach
// storage_broken When this file exists, the file system cannot be read or written
#include <Arduino.h>
#include <coredecls.h>
#include <eboot_command.h>
#include <fcntl.h>
#include <random>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <user_interface.h>

#include "../../src/config.h"

static const size_t FLASH_SIZE = 4 * 1024 * 1024;
static const size_t SECTOR = 4096;
static const size_t RTC_SIZE = 512;

static long setting(const char *name, long standard) {
    const char *value = getenv(name);
    return value ? atol(value) : standard;
}

static bool exists(const char *name) {
    struct stat info;
    return stat(name, &info) == 0;
}

unsigned hostSpeed() {
    static unsigned speed = setting("SPEED", 1);
    return speed;
}

bool hostWiFiDown() {
    return exists("wifi_down");
}

bool hostStorageBroken() {
    return exists("storage_broken");
}

// A file as memory: what was written stays there, also when the program is killed
static uint8_t *mapFile(const char *name, size_t size, uint8_t empty) {
    bool isNew = !exists(name);
    int file = open(name, O_CREAT | O_RDWR, 0600);
    if (file < 0 || ftruncate(file, size) != 0) {
        perror(name);
        exit(EXIT_FAILURE);
    }
    auto memory = (uint8_t *)mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, file, 0);
    if (memory == MAP_FAILED) {
        perror(name);
        exit(EXIT_FAILURE);
    }
    close(file);
    if (isNew) {
        memset(memory, empty, size);
    }
    return memory;
}

static uint8_t *flash() {
    static uint8_t *memory = mapFile("flash.bin", FLASH_SIZE, 0xFF);
    return memory;
}

// True when the power fails during this change of the settings
static bool powerFails(uint32_t address) {
    static long left = setting("POWER_CUT", 0);
    uint32_t sector = address / SECTOR;
    return (sector == SETTINGS_SECTOR || sector == SETTINGS_SECTOR_2) && left > 0 && --left == 0;
}

static void checkRange(uint32_t address, size_t size) {
    if (address % 4 || address + size > FLASH_SIZE) {
        fprintf(stderr, "[flash] wrong address %x, size %zx\n", address, size);
        abort();
    }
}

bool EspClass::flashEraseSector(uint32_t sector) {
    checkRange(sector * SECTOR, SECTOR);
    if (powerFails(sector * SECTOR)) {
        memset(flash() + sector * SECTOR, 0xFF, SECTOR / 2);
        _exit(99);
    }
    memset(flash() + sector * SECTOR, 0xFF, SECTOR);
    return true;
}

// Like the real chip, writing can only change ones into zeros
bool EspClass::flashWrite(uint32_t address, const uint8_t *data, size_t size) {
    checkRange(address, size);
    bool fails = powerFails(address);
    for (size_t i = 0; i < (fails ? size / 2 : size); i++) {
        flash()[address + i] &= data[i];
    }
    if (fails) {
        _exit(99);
    }
    return true;
}

bool EspClass::flashWrite(uint32_t address, const uint32_t *data, size_t size) {
    return flashWrite(address, (const uint8_t *)data, size);
}

bool EspClass::flashRead(uint32_t address, uint8_t *data, size_t size) {
    checkRange(address, size);
    memcpy(data, flash() + address, size);
    return true;
}

bool EspClass::flashRead(uint32_t address, uint32_t *data, size_t size) {
    return flashRead(address, (uint8_t *)data, size);
}

uint32_t EspClass::getFreeSketchSpace() {
    return 0x300000 - ((getSketchSize() + SECTOR - 1) & ~(SECTOR - 1));
}

static uint8_t *rtcMemory(uint32_t offset, size_t size) {
    static uint8_t *memory = mapFile("rtc.bin", RTC_SIZE, 0xA5); // Not zero after power on
    return offset * 4 + size <= RTC_SIZE && size ? memory + offset * 4 : nullptr;
}

bool EspClass::rtcUserMemoryRead(uint32_t offset, uint32_t *data, size_t size) {
    uint8_t *memory = rtcMemory(offset, size);
    return memory && memcpy(data, memory, size);
}

bool EspClass::rtcUserMemoryWrite(uint32_t offset, uint32_t *data, size_t size) {
    uint8_t *memory = rtcMemory(offset, size);
    return memory && memcpy(memory, data, size);
}

// Like core_esp8266_eboot_command.cpp
void eboot_command_write(struct eboot_command *command) {
    command->magic = EBOOT_MAGIC;
    command->crc32 = crc32(command, offsetof(struct eboot_command, crc32));
    memcpy(rtcMemory(0, sizeof(*command)), command, sizeof(*command));
}

struct rst_info *EspClass::getResetInfoPtr() {
    static struct rst_info info = {};
    info.reason = setting("RESET_REASON", REASON_DEFAULT_RST);
    return &info;
}

String EspClass::getResetReason() {
    return String(getResetInfoPtr()->reason);
}

bool EspClass::eraseConfig() {
    puts("[esp] eraseConfig");
    fflush(stdout);
    return true;
}

uint32_t EspClass::random() {
    return std::random_device{}();
}

extern "C" void analogWriteFreq(uint32_t) {}
