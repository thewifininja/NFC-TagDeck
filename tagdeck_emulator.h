#pragma once

#include <furi.h>
#include <nfc.h>
#include <nfc_device.h>
#include <nfc_listener.h>
#include <storage/storage.h>

typedef enum {
    TagDeckEmulatorResultOk,
    TagDeckEmulatorResultLoadFailed,
    TagDeckEmulatorResultUnsupported,
} TagDeckEmulatorResult;

typedef struct TagDeckEmulator TagDeckEmulator;

typedef enum {
    TagDeckRandomizeResultOk,
    TagDeckRandomizeResultUnsupported,
    TagDeckRandomizeResultKeyMissing,
    TagDeckRandomizeResultKeyInvalid,
    TagDeckRandomizeResultAuthenticationFailed,
} TagDeckRandomizeResult;

TagDeckEmulator* tagdeck_emulator_alloc(void);
void tagdeck_emulator_free(TagDeckEmulator* emulator);
TagDeckEmulatorResult tagdeck_emulator_load_and_start(
    TagDeckEmulator* emulator,
    const char* path);
void tagdeck_emulator_stop(TagDeckEmulator* emulator);
bool tagdeck_emulator_resume(TagDeckEmulator* emulator);
bool tagdeck_emulator_is_running(const TagDeckEmulator* emulator);
const char* tagdeck_emulator_protocol_name(const TagDeckEmulator* emulator);
TagDeckRandomizeResult
    tagdeck_emulator_randomize_amiibo(TagDeckEmulator* emulator, Storage* storage);
