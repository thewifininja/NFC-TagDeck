/*
 * Amiibo cryptography adapted from amiitool:
 * https://github.com/socram8888/amiitool
 *
 * Copyright (c) 2015-2017 Marcos Del Sol Vives
 * Copyright (c) 2016 javiMaD
 * Copyright (c) 2016 Michael Armbruster
 * SPDX-License-Identifier: MIT
 */

#include "tagdeck_amiibo.h"

#include <mbedtls/aes.h>
#include <mbedtls/md.h>
#include <string.h>

#define TAGDECK_HMAC_DATA_OFFSET 0x008
#define TAGDECK_HMAC_TAG_OFFSET  0x1B4
#define TAGDECK_SEED_SIZE        64
#define TAGDECK_DRBG_MAX_SEED    80

typedef struct {
    uint8_t aes_key[16];
    uint8_t aes_iv[16];
    uint8_t hmac_key[16];
} TagDeckDerivedKeys;

static bool tagdeck_type_string_valid(const char value[14]) {
    for(size_t i = 0; i < 14; i++) {
        if(value[i] == '\0') return true;
    }
    return false;
}

bool tagdeck_amiibo_keys_valid(const TagDeckAmiiboKeys* keys) {
    return keys && (sizeof(TagDeckAmiiboKeys) == TAGDECK_AMIIBO_KEY_FILE_SIZE) &&
           (keys->data.magic_bytes_size <= sizeof(keys->data.magic_bytes)) &&
           (keys->tag.magic_bytes_size <= sizeof(keys->tag.magic_bytes)) &&
           tagdeck_type_string_valid(keys->data.type_string) &&
           tagdeck_type_string_valid(keys->tag.type_string);
}

static size_t tagdeck_prepare_seed(
    const TagDeckAmiiboMasterKey* master,
    const uint8_t seed[TAGDECK_SEED_SIZE],
    uint8_t output[TAGDECK_DRBG_MAX_SEED]) {
    size_t position = 0;
    for(size_t i = 0; i < sizeof(master->type_string); i++) {
        output[position++] = master->type_string[i];
        if(master->type_string[i] == '\0') break;
    }

    const size_t leading = sizeof(master->magic_bytes) - master->magic_bytes_size;
    memcpy(output + position, seed, leading);
    position += leading;
    memcpy(output + position, master->magic_bytes, master->magic_bytes_size);
    position += master->magic_bytes_size;
    memcpy(output + position, seed + 0x10, 16);
    position += 16;
    for(size_t i = 0; i < 32; i++) {
        output[position++] = seed[0x20 + i] ^ master->xor_pad[i];
    }
    return position;
}

static bool tagdeck_derive_keys(
    const TagDeckAmiiboMasterKey* master,
    const uint8_t internal[TAGDECK_AMIIBO_SIZE],
    TagDeckDerivedKeys* derived) {
    uint8_t seed[TAGDECK_SEED_SIZE];
    memcpy(seed + 0x00, internal + 0x029, 0x02);
    memset(seed + 0x02, 0, 0x0E);
    memcpy(seed + 0x10, internal + 0x1D4, 0x08);
    memcpy(seed + 0x18, internal + 0x1D4, 0x08);
    memcpy(seed + 0x20, internal + 0x1E8, 0x20);

    uint8_t prepared[TAGDECK_DRBG_MAX_SEED];
    const size_t prepared_size = tagdeck_prepare_seed(master, seed, prepared);
    const mbedtls_md_info_t* sha256 = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    if(!sha256) return false;

    uint8_t output[64];
    size_t output_position = 0;
    uint16_t iteration = 0;
    while(output_position < sizeof(TagDeckDerivedKeys)) {
        uint8_t input[2 + TAGDECK_DRBG_MAX_SEED];
        input[0] = iteration >> 8;
        input[1] = iteration;
        memcpy(input + 2, prepared, prepared_size);
        if(mbedtls_md_hmac(
               sha256,
               master->hmac_key,
               sizeof(master->hmac_key),
               input,
               prepared_size + 2,
               output + output_position) != 0) {
            return false;
        }
        output_position += 32;
        iteration++;
    }
    memcpy(derived, output, sizeof(TagDeckDerivedKeys));
    return true;
}

static bool tagdeck_cipher(
    const TagDeckDerivedKeys* keys,
    const uint8_t* input,
    uint8_t* output) {
    mbedtls_aes_context aes;
    mbedtls_aes_init(&aes);
    if(mbedtls_aes_setkey_enc(&aes, keys->aes_key, 128) != 0) {
        mbedtls_aes_free(&aes);
        return false;
    }

    size_t offset = 0;
    uint8_t counter[16];
    uint8_t stream[16] = {0};
    memcpy(counter, keys->aes_iv, sizeof(counter));
    const int result = mbedtls_aes_crypt_ctr(
        &aes, 0x188, &offset, counter, stream, input + 0x02C, output + 0x02C);
    mbedtls_aes_free(&aes);
    if(result != 0) return false;

    memcpy(output + 0x000, input + 0x000, 0x008);
    memcpy(output + 0x028, input + 0x028, 0x004);
    memcpy(output + 0x1D4, input + 0x1D4, 0x034);
    return true;
}

static void tagdeck_tag_to_internal(const uint8_t* tag, uint8_t* internal) {
    memcpy(internal + 0x000, tag + 0x008, 0x008);
    memcpy(internal + 0x008, tag + 0x080, 0x020);
    memcpy(internal + 0x028, tag + 0x010, 0x024);
    memcpy(internal + 0x04C, tag + 0x0A0, 0x168);
    memcpy(internal + 0x1B4, tag + 0x034, 0x020);
    memcpy(internal + 0x1D4, tag + 0x000, 0x008);
    memcpy(internal + 0x1DC, tag + 0x054, 0x02C);
}

static void tagdeck_internal_to_tag(const uint8_t* internal, uint8_t* tag) {
    memcpy(tag + 0x008, internal + 0x000, 0x008);
    memcpy(tag + 0x080, internal + 0x008, 0x020);
    memcpy(tag + 0x010, internal + 0x028, 0x024);
    memcpy(tag + 0x0A0, internal + 0x04C, 0x168);
    memcpy(tag + 0x034, internal + 0x1B4, 0x020);
    memcpy(tag + 0x000, internal + 0x1D4, 0x008);
    memcpy(tag + 0x054, internal + 0x1DC, 0x02C);
}

bool tagdeck_amiibo_unpack(
    const TagDeckAmiiboKeys* keys,
    const uint8_t encrypted[TAGDECK_AMIIBO_SIZE],
    uint8_t plain[TAGDECK_AMIIBO_SIZE]) {
    uint8_t internal[TAGDECK_AMIIBO_SIZE];
    TagDeckDerivedKeys data_keys;
    TagDeckDerivedKeys tag_keys;
    tagdeck_tag_to_internal(encrypted, internal);

    if(!tagdeck_derive_keys(&keys->data, internal, &data_keys) ||
       !tagdeck_derive_keys(&keys->tag, internal, &tag_keys) ||
       !tagdeck_cipher(&data_keys, internal, plain)) {
        return false;
    }

    const mbedtls_md_info_t* sha256 = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    if(mbedtls_md_hmac(
           sha256,
           tag_keys.hmac_key,
           sizeof(tag_keys.hmac_key),
           plain + 0x1D4,
           0x34,
           plain + TAGDECK_HMAC_TAG_OFFSET) != 0 ||
       mbedtls_md_hmac(
           sha256,
           data_keys.hmac_key,
           sizeof(data_keys.hmac_key),
           plain + 0x029,
           0x1DF,
           plain + TAGDECK_HMAC_DATA_OFFSET) != 0) {
        return false;
    }

    return memcmp(
               plain + TAGDECK_HMAC_DATA_OFFSET,
               internal + TAGDECK_HMAC_DATA_OFFSET,
               32) == 0 &&
           memcmp(
               plain + TAGDECK_HMAC_TAG_OFFSET,
               internal + TAGDECK_HMAC_TAG_OFFSET,
               32) == 0;
}

bool tagdeck_amiibo_pack(
    const TagDeckAmiiboKeys* keys,
    const uint8_t plain[TAGDECK_AMIIBO_SIZE],
    uint8_t encrypted[TAGDECK_AMIIBO_SIZE]) {
    uint8_t cipher[TAGDECK_AMIIBO_SIZE];
    TagDeckDerivedKeys data_keys;
    TagDeckDerivedKeys tag_keys;
    if(!tagdeck_derive_keys(&keys->data, plain, &data_keys) ||
       !tagdeck_derive_keys(&keys->tag, plain, &tag_keys)) {
        return false;
    }

    const mbedtls_md_info_t* sha256 = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    if(mbedtls_md_hmac(
           sha256,
           tag_keys.hmac_key,
           sizeof(tag_keys.hmac_key),
           plain + 0x1D4,
           0x34,
           cipher + TAGDECK_HMAC_TAG_OFFSET) != 0) {
        return false;
    }

    mbedtls_md_context_t context;
    mbedtls_md_init(&context);
    bool success = mbedtls_md_setup(&context, sha256, 1) == 0 &&
                   mbedtls_md_hmac_starts(
                       &context, data_keys.hmac_key, sizeof(data_keys.hmac_key)) == 0 &&
                   mbedtls_md_hmac_update(&context, plain + 0x029, 0x18B) == 0 &&
                   mbedtls_md_hmac_update(
                       &context, cipher + TAGDECK_HMAC_TAG_OFFSET, 0x20) == 0 &&
                   mbedtls_md_hmac_update(&context, plain + 0x1D4, 0x34) == 0 &&
                   mbedtls_md_hmac_finish(
                       &context, cipher + TAGDECK_HMAC_DATA_OFFSET) == 0;
    mbedtls_md_free(&context);
    if(!success || !tagdeck_cipher(&data_keys, plain, cipher)) return false;

    tagdeck_internal_to_tag(cipher, encrypted);
    return true;
}
