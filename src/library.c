#include "dmod.h"
#include "library.h"
#include <string.h>

void wave_copy(char *out, size_t capacity, const char *text)
{
    size_t n = strlen(text);
    if (n >= capacity)
    {
        n = capacity - 1;
        while (n && ((unsigned char)text[n] & 0xC0u) == 0x80u)
            --n;
    }
    memmove(out, text, n);
    out[n] = '\0';
}

void wave_erase(void *data, size_t size)
{
    volatile unsigned char *p = data;
    while (size--)
        *p++ = 0;
}

#ifdef WAVE_NETWORK
void wave_read_track(dmjson_t json, const char *path, struct wave_track *track)
{
    char field[96];
    Dmod_SnPrintf(field, sizeof(field), "%s/id", path);
    wave_copy(track->id, sizeof(track->id), dmjson_get_string(json, field, ""));
    Dmod_SnPrintf(field, sizeof(field), "%s/title", path);
    wave_copy(track->title, sizeof(track->title), dmjson_get_string(json, field, "Untitled"));
    Dmod_SnPrintf(field, sizeof(field), "%s/artist", path);
    wave_copy(track->artist, sizeof(track->artist), dmjson_get_string(json, field, ""));
}

bool wave_read_page(dmjson_t json, struct wave_page *page)
{
    memset(page, 0, sizeof(*page));
    if (dmjson_type(json, "/tracks") != DMJSON_ARRAY)
        return false;
    size_t count = dmjson_count(json, "/tracks");
    page->offset = dmjson_get_int(json, "/offset", -1);
    page->total = dmjson_get_int(json, "/total", -1);
    if (count > WAVE_PAGE_SIZE || page->offset < 0 || page->total < 0)
        return false;
    page->count = (int32_t)count;
    for (int32_t i = 0; i < page->count; ++i)
    {
        char path[24];
        Dmod_SnPrintf(path, sizeof(path), "/tracks/%d", (int)i);
        wave_read_track(json, path, &page->tracks[i]);
        if (!page->tracks[i].id[0])
            return false;
    }
    return true;
}

/* The caller provides three bytes per input byte plus a terminator. */
size_t wave_query_encode(char *out, const char *text)
{
    static const char hex[] = "0123456789ABCDEF";
    char *start = out;
    while (*text)
    {
        unsigned char c = (unsigned char)*text++;
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '~' || c == '.')
            *out++ = (char)c;
        else
        {
            *out++ = '%';
            *out++ = hex[c >> 4];
            *out++ = hex[c & 15u];
        }
    }
    *out = '\0';
    return (size_t)(out - start);
}

#endif

bool wave_type(char *text, size_t size, uint32_t cp)
{
    if (cp < 32 || cp == 127 || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
        return false;
    size_t n = strlen(text);
    size_t bytes = cp < 0x80 ? 1 : cp < 0x800 ? 2 : cp < 0x10000 ? 3 : 4;
    if (bytes >= size - n)
        return false;
    static const unsigned char prefix[] = { 0, 0, 0xC0, 0xE0, 0xF0 };
    text[n + bytes] = '\0';
    for (size_t i = bytes; i > 1; --i)
    {
        text[n + i - 1] = (char)(0x80u | (cp & 0x3Fu));
        cp >>= 6;
    }
    text[n] = (char)(prefix[bytes] | cp);
    return true;
}

void wave_backspace(char *text)
{
    size_t n = strlen(text);
    if (!n)
        return;
    do
        --n;
    while (n && ((unsigned char)text[n] & 0xC0u) == 0x80u);
    text[n] = '\0';
}
