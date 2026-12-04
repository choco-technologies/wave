#include "dmod.h"
#include "credentials.h"
#include <dmsecrets.h>
#include <errno.h>
#include <string.h>

#define WAVE_VAULT_PATH "/ext/wave.vault"
#define WAVE_VAULT_ENTRY "wave/account"

struct account_record {
    uint8_t version;
    struct wave_identity identity;
    char password[WAVE_FIELD_SIZE];
};

static int open_vault(dmsecrets_t *vault, uint32_t flags)
{
    const char *path = Dmod_GetEnv("DMSECRETS_WAVE_PATH");
    const dmsecrets_config_t config = {
        .path = path && *path ? path : WAVE_VAULT_PATH,
        .domain = "wave",
        .flags = flags | DMSECRETS_OPEN_DEVICE_KEY
    };
    return dmsecrets_open(&config, vault);
}

static bool valid_field(const char field[WAVE_FIELD_SIZE])
{
    return field[0] != '\0' && field[WAVE_FIELD_SIZE - 1] == '\0';
}

static int read_record(struct account_record *record)
{
    dmsecrets_t vault;
    int result = open_vault(&vault, DMSECRETS_OPEN_READONLY);
    if (result != 0)
        return result;
    size_t size = 0;
    result = dmsecrets_get(vault, WAVE_VAULT_ENTRY, record, sizeof(*record), &size);
    dmsecrets_close(vault);
    if (result == 0 && (size != sizeof(*record) || record->version != 1 ||
        !valid_field(record->identity.server) || !valid_field(record->identity.username) ||
        !valid_field(record->password)))
        return -EBADMSG;
    return result;
}

int wave_credentials_identity(struct wave_identity *identity)
{
    struct account_record record;
    int result = read_record(&record);
    if (result == 0)
        *identity = record.identity;
    wave_erase(&record, sizeof(record));
    return result;
}

int wave_credentials_password(const char *server, const char *username, char password[WAVE_FIELD_SIZE])
{
    struct account_record record;
    int result = read_record(&record);
    if (result == 0)
    {
        if (strcmp(server, record.identity.server) == 0 && strcmp(username, record.identity.username) == 0)
            wave_copy(password, WAVE_FIELD_SIZE, record.password);
        else
            result = -ENOENT;
    }
    wave_erase(&record, sizeof(record));
    return result;
}

int wave_credentials_save(const char *server, const char *username, const char *password)
{
    dmsecrets_t vault;
    int result = open_vault(&vault, DMSECRETS_OPEN_CREATE);
    if (result != 0)
        return result;
    struct account_record record = { .version = 1 };
    wave_copy(record.identity.server, sizeof(record.identity.server), server);
    wave_copy(record.identity.username, sizeof(record.identity.username), username);
    wave_copy(record.password, sizeof(record.password), password);
    result = dmsecrets_set(vault, WAVE_VAULT_ENTRY, &record, sizeof(record));
    wave_erase(&record, sizeof(record));
    dmsecrets_close(vault);
    return result;
}

int wave_credentials_forget(void)
{
    dmsecrets_t vault;
    int result = open_vault(&vault, 0);
    if (result != 0)
        return result == -ENOENT ? 0 : result;
    result = dmsecrets_delete(vault, WAVE_VAULT_ENTRY);
    dmsecrets_close(vault);
    return result == -ENOENT ? 0 : result;
}
