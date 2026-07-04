#include "tagdeck_emulator.h"
#include "tagdeck_amiibo.h"

#include <furi_hal_random.h>
#include <nfc/protocols/mf_ultralight/mf_ultralight.h>

#define TAGDECK_KEY_PATH APP_DATA_PATH("key_retail.bin")

struct TagDeckEmulator {
    Nfc* nfc;
    NfcDevice* device;
    NfcListener* listener;
    NfcProtocol listener_protocol;
};

static NfcProtocol tagdeck_listener_protocol(NfcProtocol protocol) {
    switch(protocol) {
    case NfcProtocolIso14443_3a:
    case NfcProtocolIso14443_4a:
    case NfcProtocolIso15693_3:
    case NfcProtocolMfUltralight:
    case NfcProtocolMfClassic:
    case NfcProtocolSlix:
    case NfcProtocolFelica:
        return protocol;
    case NfcProtocolMfPlus:
    case NfcProtocolMfDesfire:
        /* Stock NFC app provides UID-only emulation through the parent protocol. */
        return NfcProtocolIso14443_4a;
    default:
        return NfcProtocolInvalid;
    }
}

TagDeckEmulator* tagdeck_emulator_alloc(void) {
    TagDeckEmulator* emulator = malloc(sizeof(TagDeckEmulator));
    emulator->nfc = nfc_alloc();
    emulator->device = nfc_device_alloc();
    emulator->listener = NULL;
    emulator->listener_protocol = NfcProtocolInvalid;
    return emulator;
}

void tagdeck_emulator_stop(TagDeckEmulator* emulator) {
    furi_assert(emulator);
    if(emulator->listener) {
        nfc_listener_stop(emulator->listener);
        nfc_listener_free(emulator->listener);
        emulator->listener = NULL;
    }
}

void tagdeck_emulator_free(TagDeckEmulator* emulator) {
    if(!emulator) return;
    tagdeck_emulator_stop(emulator);
    nfc_device_free(emulator->device);
    nfc_free(emulator->nfc);
    free(emulator);
}

bool tagdeck_emulator_resume(TagDeckEmulator* emulator) {
    furi_assert(emulator);
    if(emulator->listener || (emulator->listener_protocol == NfcProtocolInvalid)) return false;

    const NfcDeviceData* data =
        nfc_device_get_data(emulator->device, emulator->listener_protocol);
    emulator->listener =
        nfc_listener_alloc(emulator->nfc, emulator->listener_protocol, data);
    nfc_listener_start(emulator->listener, NULL, NULL);
    return true;
}

TagDeckEmulatorResult tagdeck_emulator_load_and_start(
    TagDeckEmulator* emulator,
    const char* path) {
    furi_assert(emulator);
    tagdeck_emulator_stop(emulator);
    emulator->listener_protocol = NfcProtocolInvalid;
    nfc_device_clear(emulator->device);

    if(!nfc_device_load(emulator->device, path)) return TagDeckEmulatorResultLoadFailed;

    emulator->listener_protocol =
        tagdeck_listener_protocol(nfc_device_get_protocol(emulator->device));
    if(emulator->listener_protocol == NfcProtocolInvalid) {
        return TagDeckEmulatorResultUnsupported;
    }

    tagdeck_emulator_resume(emulator);
    return TagDeckEmulatorResultOk;
}

bool tagdeck_emulator_is_running(const TagDeckEmulator* emulator) {
    return emulator->listener != NULL;
}

const char* tagdeck_emulator_protocol_name(const TagDeckEmulator* emulator) {
    const NfcProtocol protocol = nfc_device_get_protocol(emulator->device);
    return protocol == NfcProtocolInvalid ? "" : nfc_device_get_protocol_name(protocol);
}

static TagDeckRandomizeResult
    tagdeck_load_amiibo_keys(Storage* storage, TagDeckAmiiboKeys* keys) {
    File* file = storage_file_alloc(storage);
    if(!storage_file_open(file, TAGDECK_KEY_PATH, FSAM_READ, FSOM_OPEN_EXISTING)) {
        storage_file_close(file);
        storage_file_free(file);
        return TagDeckRandomizeResultKeyMissing;
    }
    const size_t bytes_read = storage_file_read(file, keys, sizeof(*keys));
    storage_file_close(file);
    storage_file_free(file);
    if((bytes_read != sizeof(*keys)) || !tagdeck_amiibo_keys_valid(keys)) {
        return TagDeckRandomizeResultKeyInvalid;
    }
    return TagDeckRandomizeResultOk;
}

TagDeckRandomizeResult
    tagdeck_emulator_randomize_amiibo(TagDeckEmulator* emulator, Storage* storage) {
    furi_assert(emulator);
    furi_assert(storage);

    if(nfc_device_get_protocol(emulator->device) != NfcProtocolMfUltralight) {
        return TagDeckRandomizeResultUnsupported;
    }

    MfUltralightData* data = (MfUltralightData*)nfc_device_get_data(
        emulator->device, NfcProtocolMfUltralight);
    if((data->type != MfUltralightTypeNTAG215) ||
       (data->pages_total * sizeof(MfUltralightPage) < TAGDECK_AMIIBO_SIZE)) {
        return TagDeckRandomizeResultUnsupported;
    }

    TagDeckAmiiboKeys keys;
    TagDeckRandomizeResult result = tagdeck_load_amiibo_keys(storage, &keys);
    if(result != TagDeckRandomizeResultOk) return result;

    tagdeck_emulator_stop(emulator);
    uint8_t encrypted[TAGDECK_AMIIBO_SIZE];
    uint8_t plain[TAGDECK_AMIIBO_SIZE];
    memcpy(encrypted, data->page, sizeof(encrypted));
    if(!tagdeck_amiibo_unpack(&keys, encrypted, plain)) {
        tagdeck_emulator_resume(emulator);
        return TagDeckRandomizeResultAuthenticationFailed;
    }

    uint8_t uid[7];
    uid[0] = 0x04; /* NXP manufacturer byte */
    furi_hal_random_fill_buf(&uid[1], sizeof(uid) - 1);

    /* Internal format stores BCC1 at byte 0 and pages 0-1 at 0x1D4. */
    plain[0] = uid[3] ^ uid[4] ^ uid[5] ^ uid[6];
    plain[0x1D4] = uid[0];
    plain[0x1D5] = uid[1];
    plain[0x1D6] = uid[2];
    plain[0x1D7] = 0x88 ^ uid[0] ^ uid[1] ^ uid[2];
    memcpy(plain + 0x1D8, uid + 3, 4);

    if(!tagdeck_amiibo_pack(&keys, plain, encrypted)) {
        tagdeck_emulator_resume(emulator);
        return TagDeckRandomizeResultAuthenticationFailed;
    }
    memcpy(data->page, encrypted, sizeof(encrypted));
    if(!nfc_device_set_uid(emulator->device, uid, sizeof(uid))) {
        tagdeck_emulator_resume(emulator);
        return TagDeckRandomizeResultAuthenticationFailed;
    }

    MfUltralightConfigPages* config = NULL;
    if(mf_ultralight_get_config_page(data, &config)) {
        config->password.data[0] = 0xAA ^ uid[1] ^ uid[3];
        config->password.data[1] = 0x55 ^ uid[2] ^ uid[4];
        config->password.data[2] = 0xAA ^ uid[3] ^ uid[5];
        config->password.data[3] = 0x55 ^ uid[4] ^ uid[6];
    }

    if(!tagdeck_emulator_resume(emulator)) {
        return TagDeckRandomizeResultAuthenticationFailed;
    }
    return TagDeckRandomizeResultOk;
}
