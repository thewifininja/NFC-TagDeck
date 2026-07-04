#pragma once

#include <stdbool.h>
#include <stdint.h>

#define TAGDECK_AMIIBO_SIZE 520
#define TAGDECK_AMIIBO_KEY_FILE_SIZE 160

typedef struct {
    uint8_t hmac_key[16];
    char type_string[14];
    uint8_t rfu;
    uint8_t magic_bytes_size;
    uint8_t magic_bytes[16];
    uint8_t xor_pad[32];
} __attribute__((packed)) TagDeckAmiiboMasterKey;

typedef struct {
    TagDeckAmiiboMasterKey data;
    TagDeckAmiiboMasterKey tag;
} __attribute__((packed)) TagDeckAmiiboKeys;

bool tagdeck_amiibo_keys_valid(const TagDeckAmiiboKeys* keys);
bool tagdeck_amiibo_unpack(
    const TagDeckAmiiboKeys* keys,
    const uint8_t encrypted[TAGDECK_AMIIBO_SIZE],
    uint8_t plain[TAGDECK_AMIIBO_SIZE]);
bool tagdeck_amiibo_pack(
    const TagDeckAmiiboKeys* keys,
    const uint8_t plain[TAGDECK_AMIIBO_SIZE],
    uint8_t encrypted[TAGDECK_AMIIBO_SIZE]);
