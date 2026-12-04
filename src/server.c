#include "dmod.h"
#include "server.h"
#include <dmcrypto.h>
#include <errno.h>
#include <string.h>

#define WAVE_JSON_LIMIT 65536u

static int request(struct wave_server *server, const char *path, dmhttp_method_t method,
                   const char *body, dmjson_t json, const atomic_bool *stopping)
{
    char url[WAVE_FIELD_SIZE * 4 + 128];
    int length = Dmod_SnPrintf(url, sizeof(url), "%s/api/v1%s", server->base, path);
    if (length <= 0 || (size_t)length >= sizeof(url))
        return -EINVAL;
    char *data = Dmod_Malloc(WAVE_JSON_LIMIT);
    if (!data)
        return -ENOMEM;
    int rc = wave_net_json(&server->net, url, method, server->token[0] ? server->token : NULL,
                           body, data, WAVE_JSON_LIMIT, stopping);
    if (rc >= 200 && rc < 300 && json && dmjson_parse_string(json, data) != 0)
        rc = -EBADMSG;
    if (method == DMHTTP_POST && strcmp(path, "/auth/login") == 0)
        wave_erase(data, WAVE_JSON_LIMIT);
    Dmod_Free(data);
    return rc;
}

static bool valid_base(const char *url)
{
    size_t scheme = strncmp(url, "https://", 8) == 0 ? 8 : strncmp(url, "http://", 7) == 0 ? 7 : 0;
    if (!scheme || url[scheme] == '\0' || url[scheme] == '/')
        return false;
    for (const unsigned char *p = (const unsigned char *)url; *p; ++p)
        if (*p <= 32 || *p >= 127 || strchr("?#@", *p))
            return false;
    return true;
}

static int login(struct wave_server *server, struct wave_job *job, dmjson_t json,
                 const atomic_bool *stopping)
{
    if (!valid_base(job->server))
        return -EINVAL;
    int rc;
    if (strncmp(job->server, "https://", 8) == 0)
    {
        rc = wave_net_open(&server->net, server->ca_path);
        if (rc)
            return rc;
    }
    wave_copy(server->base, sizeof(server->base), job->server);
    size_t size = strlen(server->base);
    while (size && server->base[size - 1] == '/')
        server->base[--size] = 0;
    wave_erase(server->token, sizeof(server->token));

    char body[WAVE_FIELD_SIZE * 12];
    if (dmjson_parse_string(json, "{}") != 0 || dmjson_set_string(json, "/username", job->username) ||
        dmjson_set_string(json, "/password", job->password) ||
        dmjson_set_string(json, "/device_name", "Wave on dmodOS") ||
        dmjson_generate_string(json, body, sizeof(body)) < 0)
        return -ENOMEM;
    wave_erase(job->password, sizeof(job->password));
    rc = request(server, "/auth/login", DMHTTP_POST, body, json, stopping);
    wave_erase(body, sizeof(body));
    if (rc == 200)
    {
        const char *token = dmjson_get_string(json, "/access_token", "");
        size_t n = dmjson_string_length(json, "/access_token");
        if (n == 0 || n >= sizeof(server->token) || strlen(token) != n)
            return -EBADMSG;
        wave_copy(server->token, sizeof(server->token), token);
    }
    return rc;
}

static void read_player(dmjson_t json, const char *base, struct wave_player *player)
{
    char field[96];
    Dmod_SnPrintf(field, sizeof(field), "%s/id", base);
    wave_copy(player->id, sizeof(player->id), dmjson_get_string(json, field, ""));
    Dmod_SnPrintf(field, sizeof(field), "%s/device_name", base);
    wave_copy(player->device, sizeof(player->device), dmjson_get_string(json, field, ""));
    Dmod_SnPrintf(field, sizeof(field), "%s/state", base);
    wave_copy(player->state, sizeof(player->state), dmjson_get_string(json, field, ""));
    Dmod_SnPrintf(field, sizeof(field), "%s/revision", base);
    player->revision = dmjson_get_int(json, field, -1);
    Dmod_SnPrintf(field, sizeof(field), "%s/index", base);
    int index = dmjson_get_int(json, field, -1);
    if (index >= 0 && index < 1000)
    {
        Dmod_SnPrintf(field, sizeof(field), "%s/queue/%d/track", base, index);
        wave_read_track(json, field, &player->track);
    }
}

static int browse(struct wave_server *server, const struct wave_job *job,
                  struct wave_reply *reply, dmjson_t json, const atomic_bool *stopping)
{
    char encoded[WAVE_FIELD_SIZE * 3];
    char path[sizeof(encoded) + 60];
    wave_query_encode(encoded, job->query);
    Dmod_SnPrintf(path, sizeof(path), "/library/tracks?limit=%u&offset=%d&q=%s",
                  WAVE_PAGE_SIZE, (int)job->offset, encoded);
    int rc = request(server, path, DMHTTP_GET, NULL, json, stopping);
    return rc == 200 && !wave_read_page(json, &reply->page) ? -EBADMSG : rc;
}

static int outputs(struct wave_server *server, struct wave_reply *reply, dmjson_t json,
                   const atomic_bool *stopping)
{
    int rc = request(server, "/me/outputs", DMHTTP_GET, NULL, json, stopping);
    if (rc != 200)
        return rc;
    size_t count = dmjson_count(json, "/devices");
    for (size_t i = 0; i < count && reply->output_count < WAVE_OUTPUTS_MAX; ++i)
    {
        char path[40];
        struct wave_output *device = &reply->outputs[reply->output_count];
        Dmod_SnPrintf(path, sizeof(path), "/devices/%u/id", (unsigned)i);
        wave_copy(device->id, sizeof(device->id), dmjson_get_string(json, path, ""));
        if (!device->id[0])
            continue;
        Dmod_SnPrintf(path, sizeof(path), "/devices/%u/name", (unsigned)i);
        wave_copy(device->name, sizeof(device->name), dmjson_get_string(json, path, "Wave output"));
        ++reply->output_count;
    }
    read_player(json, "/session", &reply->player);
    return rc;
}

static int start(struct wave_server *server, const struct wave_job *job, dmjson_t json,
                 struct wave_player *player, const atomic_bool *stopping)
{
    char body[WAVE_PAGE_SIZE * WAVE_ID_SIZE * 6 + 384];
    unsigned char nonce[16];
    if (dmcrypto_random(nonce, sizeof(nonce)) != 0)
        return -EIO;
    char identity[33];
    for (unsigned i = 0; i < sizeof(nonce); ++i)
        Dmod_SnPrintf(identity + i * 2, 3, "%02x", (unsigned)nonce[i]);
    if (dmjson_parse_string(json, "{\"track_ids\":[],\"autoplay\":true,\"radio_enabled\":false}") ||
        dmjson_set_string(json, "/device_id", job->device) ||
        dmjson_set_string(json, "/request_id", identity) ||
        dmjson_set_int(json, "/index", (int32_t)job->selection))
        return -ENOMEM;
    for (int i = 0; i < job->page.count; ++i)
        if (dmjson_set_string(json, "/track_ids/-", job->page.tracks[i].id))
            return -ENOMEM;
    if (dmjson_generate_string(json, body, sizeof(body)) < 0)
        return -ENOMEM;
    int rc = request(server, "/me/output-sessions", DMHTTP_POST, body, json, stopping);
    if (rc == 201)
        read_player(json, "", player);
    return rc;
}

static int command(struct wave_server *server, struct wave_job *job, dmjson_t json,
                   struct wave_reply *reply, const atomic_bool *stopping)
{
    int rc = outputs(server, reply, json, stopping);
    if (rc != 200 || !reply->player.id[0] || reply->player.revision < 0)
        return rc == 200 ? 404 : rc;
    char path[WAVE_ID_SIZE * 3 + 32], id[WAVE_ID_SIZE * 3], body[128];
    wave_query_encode(id, reply->player.id);
    Dmod_SnPrintf(path, sizeof(path), "/me/output-sessions/%s", id);
    const char *action = job->action;
    if (strcmp(action, "toggle") == 0)
        action = strcmp(reply->player.state, "playing") == 0 ||
                 strcmp(reply->player.state, "buffering") == 0 ? "pause" : "play";
    if (dmjson_parse_string(json, "{}") || dmjson_set_int(json, "/revision", reply->player.revision) ||
        dmjson_set_string(json, "/action", action) || dmjson_generate_string(json, body, sizeof(body)) < 0)
        return -ENOMEM;
    rc = request(server, path, DMHTTP_PATCH, body, json, stopping);
    if (rc == 200)
        read_player(json, "", &reply->player);
    return rc;
}

void wave_server_run(struct wave_server *server, struct wave_job *job,
                     struct wave_reply *reply, const atomic_bool *stopping)
{
    memset(reply, 0, sizeof(*reply));
    dmjson_t json = dmjson_create();
    reply->result = -ENOMEM;
    if (!json)
        goto done;
    if (job->operation != WAVE_LOGIN && !server->token[0])
    {
        reply->result = 401;
        goto done;
    }
    switch (job->operation)
    {
        case WAVE_LOGIN:   reply->result = login(server, job, json, stopping); break;
        case WAVE_BROWSE:  reply->result = browse(server, job, reply, json, stopping); break;
        case WAVE_OUTPUTS: reply->result = outputs(server, reply, json, stopping); break;
        case WAVE_START:   reply->result = start(server, job, json, &reply->player, stopping); break;
        case WAVE_COMMAND: reply->result = command(server, job, json, reply, stopping); break;
        case WAVE_LOGOUT:
            reply->result = request(server, "/auth/logout", DMHTTP_POST, "{}", NULL, stopping);
            wave_erase(server->token, sizeof(server->token));
            break;
        case WAVE_RESTORE_ACCOUNT:
        case WAVE_FORGET_ACCOUNT:
            reply->result = -EINVAL;
            break;
    }
    if (reply->result == 401)
        wave_erase(server->token, sizeof(server->token));
done:
    wave_erase(job->password, sizeof(job->password));
    if (json)
        dmjson_destroy(json);
}

void wave_server_close(struct wave_server *server)
{
    wave_erase(server->token, sizeof(server->token));
    wave_net_close(&server->net);
}
