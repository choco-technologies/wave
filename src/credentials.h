#ifndef WAVE_CREDENTIALS_H
#define WAVE_CREDENTIALS_H

#include "library.h"

struct wave_identity {
    char server[WAVE_FIELD_SIZE];
    char username[WAVE_FIELD_SIZE];
};

int wave_credentials_identity(struct wave_identity *identity);
int wave_credentials_password(const char *server, const char *username, char password[WAVE_FIELD_SIZE]);
int wave_credentials_save(const char *server, const char *username, const char *password);
int wave_credentials_forget(void);

#endif
