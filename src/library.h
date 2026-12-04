#ifndef WAVE_LIBRARY_H
#define WAVE_LIBRARY_H

#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

#define WAVE_PAGE_SIZE 6
#define WAVE_FIELD_SIZE 201
#define WAVE_ID_SIZE 97

struct wave_track {
    char id[WAVE_ID_SIZE];
    char title[112];
    char artist[96];
};

struct wave_page {
    struct wave_track tracks[WAVE_PAGE_SIZE];
    int32_t count;
    int32_t offset;
    int32_t total;
};

#ifdef WAVE_NETWORK
#include <dmjson.h>
void wave_read_track(dmjson_t json, const char *path, struct wave_track *track);
bool wave_read_page(dmjson_t json, struct wave_page *page);
size_t wave_query_encode(char *out, const char *text);
#endif
void wave_copy(char *out, size_t capacity, const char *text);
void wave_erase(void *data, size_t size);
bool wave_type(char *text, size_t size, uint32_t codepoint);
void wave_backspace(char *text);

#endif
