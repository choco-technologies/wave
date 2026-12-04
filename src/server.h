#ifndef WAVE_SERVER_H
#define WAVE_SERVER_H

#include "library.h"
#include "credentials.h"
#include <stdatomic.h>

enum wave_operation {
    WAVE_LOGIN,
    WAVE_LOGOUT,
    WAVE_BROWSE,
    WAVE_OUTPUTS,
    WAVE_START,
    WAVE_COMMAND,
    WAVE_RESTORE_ACCOUNT,
    WAVE_FORGET_ACCOUNT
};

#define WAVE_OUTPUTS_MAX 8

struct wave_output {
    char id[WAVE_ID_SIZE];
    char name[96];
};

struct wave_player {
    char id[WAVE_ID_SIZE];
    char device[96];
    char state[32];
    int32_t revision;
    struct wave_track track;
};

struct wave_job {
    enum wave_operation operation;
    bool use_saved_password;
    char server[WAVE_FIELD_SIZE];
    char username[WAVE_FIELD_SIZE];
    char password[WAVE_FIELD_SIZE];
    char query[WAVE_FIELD_SIZE];
    int32_t offset;
    struct wave_page page;
    unsigned selection;
    char device[WAVE_ID_SIZE];
    char action[12];
};

struct wave_reply {
    int result; /* HTTP status or negative local error. */
    struct wave_page page;
    unsigned output_count;
    struct wave_output outputs[WAVE_OUTPUTS_MAX];
    struct wave_player player;
    struct wave_identity saved;
    int vault_result;
};

#ifdef WAVE_NETWORK
#include "net.h"
struct wave_server {
    char base[WAVE_FIELD_SIZE];
    char token[513];
    const char *ca_path;
    struct wave_net net;
};
void wave_server_run(struct wave_server *server, struct wave_job *job,
                     struct wave_reply *reply, const atomic_bool *stopping);
void wave_server_close(struct wave_server *server);
#endif
#endif
