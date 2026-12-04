#define DMOD_ENABLE_REGISTRATION ON
#include "dmod_test.h"
#include "library.h"
#include <string.h>

DMOD_TEST_STEP(accepts_typed_unicode_and_removes_whole_character)
{
    char value[8] = "";
    DMOD_TEST_EXPECT_TRUE(wave_type(value, sizeof(value), 'A'));
    DMOD_TEST_EXPECT_TRUE(wave_type(value, sizeof(value), 0x0141));
    DMOD_TEST_EXPECT_TRUE(wave_type(value, sizeof(value), 0x1F3B5));
    DMOD_TEST_EXPECT_EQ(strlen(value), 7);
    DMOD_TEST_EXPECT_FALSE(wave_type(value, sizeof(value), 'Z'));
    wave_backspace(value);
    DMOD_TEST_EXPECT_EQ(strcmp(value, "AŁ"), 0);
    wave_backspace(value);
    DMOD_TEST_EXPECT_EQ(strcmp(value, "A"), 0);
    DMOD_TEST_EXPECT_FALSE(wave_type(value, sizeof(value), 0xD800));
}

DMOD_TEST_STEP(pages_library_and_preserves_flags_in_track_search)
{
    char encoded[48];
    wave_query_encode(encoded, "Ł & +?");
    DMOD_TEST_EXPECT_EQ(strcmp(encoded, "%C5%81%20%26%20%2B%3F"), 0);
    dmjson_t json = dmjson_create();
    DMOD_TEST_EXPECT_NOT_NULL(json);
    if (!json)
        return;
    struct wave_page page;
    DMOD_TEST_EXPECT_EQ(dmjson_parse_string(json,
        "{\"offset\":6,\"total\":7,\"tracks\":[{\"id\":\"abc\",\"title\":\"Ocean\",\"artist\":\"Sol\",\"available\":true}]}"), 0);
    DMOD_TEST_EXPECT_TRUE(wave_read_page(json, &page));
    DMOD_TEST_EXPECT_EQ(page.offset, 6);
    DMOD_TEST_EXPECT_EQ(page.total, 7);
    DMOD_TEST_EXPECT_EQ(page.count, 1);
    DMOD_TEST_EXPECT_EQ(strcmp(page.tracks[0].title, "Ocean"), 0);
    DMOD_TEST_EXPECT_EQ(dmjson_parse_string(json, "{\"total\":1,\"offset\":0,\"tracks\":[{}]}"), 0);
    DMOD_TEST_EXPECT_FALSE(wave_read_page(json, &page));
    dmjson_destroy(json);
}
