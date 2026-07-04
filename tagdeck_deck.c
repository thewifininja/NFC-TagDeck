#include "tagdeck_deck.h"

#include <stdlib.h>
#include <string.h>

#define TAGDECK_NAME_BUFFER 256

static bool tagdeck_has_nfc_extension(const char* name) {
    const size_t length = strlen(name);
    if(length < 4) return false;
    const char* extension = name + length - 4;
    return (extension[0] == '.') &&
           ((extension[1] == 'n') || (extension[1] == 'N')) &&
           ((extension[2] == 'f') || (extension[2] == 'F')) &&
           ((extension[3] == 'c') || (extension[3] == 'C'));
}

static void tagdeck_deck_clear(TagDeckDeck* deck) {
    for(size_t i = 0; i < deck->count; i++) {
        furi_string_free(deck->names[i]);
    }
    free(deck->names);
    deck->names = NULL;
    deck->count = 0;
    deck->capacity = 0;
}

TagDeckDeck* tagdeck_deck_alloc(void) {
    TagDeckDeck* deck = malloc(sizeof(TagDeckDeck));
    deck->folder = furi_string_alloc();
    deck->names = NULL;
    deck->count = 0;
    deck->capacity = 0;
    return deck;
}

void tagdeck_deck_free(TagDeckDeck* deck) {
    if(!deck) return;
    tagdeck_deck_clear(deck);
    furi_string_free(deck->folder);
    free(deck);
}

bool tagdeck_deck_scan(TagDeckDeck* deck, Storage* storage, const char* folder) {
    furi_assert(deck);
    furi_assert(storage);
    furi_assert(folder);

    tagdeck_deck_clear(deck);
    furi_string_set(deck->folder, folder);

    File* directory = storage_file_alloc(storage);
    bool opened = storage_dir_open(directory, folder);
    if(opened) {
        FileInfo info;
        char name[TAGDECK_NAME_BUFFER];
        while(storage_dir_read(directory, &info, name, sizeof(name))) {
            if(file_info_is_dir(&info) || !tagdeck_has_nfc_extension(name)) continue;

            if(deck->count == deck->capacity) {
                const size_t new_capacity = deck->capacity ? deck->capacity * 2 : 16;
                FuriString** resized = realloc(deck->names, new_capacity * sizeof(FuriString*));
                if(!resized) break;
                deck->names = resized;
                deck->capacity = new_capacity;
            }
            deck->names[deck->count++] = furi_string_alloc_set(name);
        }
    }
    storage_dir_close(directory);
    storage_file_free(directory);

    if(deck->count > 1) {
        /* qsort is not exported to FAPs, so use a small in-place insertion sort. */
        for(size_t i = 1; i < deck->count; i++) {
            FuriString* item = deck->names[i];
            size_t j = i;
            while(j && (furi_string_cmpi(deck->names[j - 1], item) > 0)) {
                deck->names[j] = deck->names[j - 1];
                j--;
            }
            deck->names[j] = item;
        }
    }
    return opened && deck->count > 0;
}

const char* tagdeck_deck_name(const TagDeckDeck* deck, size_t index) {
    furi_assert(deck);
    furi_assert(index < deck->count);
    return furi_string_get_cstr(deck->names[index]);
}

void tagdeck_deck_make_path(const TagDeckDeck* deck, size_t index, FuriString* path) {
    furi_assert(deck);
    furi_assert(index < deck->count);
    furi_string_printf(
        path,
        "%s/%s",
        furi_string_get_cstr(deck->folder),
        furi_string_get_cstr(deck->names[index]));
}

size_t tagdeck_deck_find(const TagDeckDeck* deck, const char* filename) {
    for(size_t i = 0; i < deck->count; i++) {
        if(furi_string_cmp_str(deck->names[i], filename) == 0) return i;
    }
    return 0;
}
