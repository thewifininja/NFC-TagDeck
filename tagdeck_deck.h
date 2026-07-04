#pragma once

#include <furi.h>
#include <storage/storage.h>

typedef struct {
    FuriString* folder;
    FuriString** names;
    size_t count;
    size_t capacity;
} TagDeckDeck;

TagDeckDeck* tagdeck_deck_alloc(void);
void tagdeck_deck_free(TagDeckDeck* deck);
bool tagdeck_deck_scan(TagDeckDeck* deck, Storage* storage, const char* folder);
const char* tagdeck_deck_name(const TagDeckDeck* deck, size_t index);
void tagdeck_deck_make_path(const TagDeckDeck* deck, size_t index, FuriString* path);
size_t tagdeck_deck_find(const TagDeckDeck* deck, const char* filename);
