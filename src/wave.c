#include "dmod.h"
#include "dmosi.h"
#include "libdmview.h"
#include "server.h"
#include <errno.h>
#include <string.h>

#define EMBEDDED_VIEW "/eviews/wave/wave.dmv"
#define EXTERNAL_VIEW "/ext/views/wave/wave.dmv"
#define DEFAULT_CA "/ext/cfg/wave/ca.pem"
#define DEFAULT_SERVER "/ext/cfg/wave/server"
#define SEARCH_DELAY 280u
#define REFRESH_DELAY 3000u

enum page { LIBRARY, PLAYER, ACCOUNT };
enum field { NO_FIELD, SEARCH, SERVER, USER, PASSWORD };

struct app {
    uint32_t claim;
    enum page page;
    enum field field;
    char address[WAVE_FIELD_SIZE];
    char username[WAVE_FIELD_SIZE];
    char password[WAVE_FIELD_SIZE];
    char query[WAVE_FIELD_SIZE];
    struct wave_page results;
    struct wave_player player;
    struct wave_output outputs[WAVE_OUTPUTS_MAX];
    unsigned output_count;
    unsigned output_index;
    bool signed_in;
#ifdef WAVE_NETWORK
    struct wave_server server;
    struct wave_job job;
    struct wave_reply reply;
    struct wave_identity saved;
    bool saved_password_rejected;
    atomic_bool stopping;
    atomic_uint complete;
    dmosi_semaphore_t wake;
    dmosi_thread_t thread;
    bool busy;
    bool search_pending;
    uint32_t edited_at;
    uint32_t refreshed_at;
#endif
};

static void text(struct app *app, const char *name, const char *value)
{
    char display[64];
    wave_copy(display, sizeof(display), value);
    (void)libdmview_prop_set_string(app->claim, name, display);
}

static const char *field_tail(const char *value)
{
    size_t length = strlen(value);
    if (length <= 50)
        return value;
    value += length - 50;
    while (((unsigned char)*value & 0xC0u) == 0x80u)
        ++value;
    return value;
}

static void number(struct app *app, const char *name, int32_t value)
{
    (void)libdmview_prop_set_int(app->claim, name, value);
}

#ifdef WAVE_NETWORK
static void rows(struct app *app)
{
    const struct wave_page *p = &app->results;
    for (unsigned i = 0; i < WAVE_PAGE_SIZE; ++i)
    {
        char name[32];
        bool visible = (int32_t)i < p->count;
        if (visible)
        {
            Dmod_SnPrintf(name, sizeof(name), "row.%u.title", i);
            text(app, name, p->tracks[i].title);
            Dmod_SnPrintf(name, sizeof(name), "row.%u.artist", i);
            text(app, name, p->tracks[i].artist);
        }
        Dmod_SnPrintf(name, sizeof(name), "row.%u.visible", i);
        number(app, name, visible);
    }
    number(app, "pagination", (p->offset > 0) + 2 * (p->total - p->offset > p->count));
}

#endif

static bool playing(const char *state)
{
    return strcmp(state, "playing") == 0 || strcmp(state, "buffering") == 0;
}

static void player(struct app *app)
{
    struct wave_player *p = &app->player;
    bool selected = p->track.id[0] != '\0';
    text(app, "now.title", selected ? p->track.title : "Select a track");
    text(app, "now.artist", selected ? p->track.artist : "");
    bool active = p->id[0] && playing(p->state);
    text(app, "play.label", active ? "Pause" : "Play");
    number(app, "play.active", active);
    if (p->id[0])
    {
        char status[140];
        Dmod_SnPrintf(status, sizeof(status), "%s · %s", p->device, p->state);
        text(app, "player.status", status);
    }
    else if (app->output_count)
        text(app, "player.status", app->outputs[app->output_index].name);
    else
        text(app, "player.status", app->signed_in ? "No Wave output available" : "Sign in to choose an output");
}

#ifdef WAVE_NETWORK
static bool saved_password_available(const struct app *app)
{
    return app->saved.server[0] && !app->saved_password_rejected &&
           strcmp(app->address, app->saved.server) == 0 &&
           strcmp(app->username, app->saved.username) == 0;
}
#endif

static void typed_labels(struct app *app)
{
    text(app, "query", app->query[0] || app->field == SEARCH ? field_tail(app->query) : "Search tracks or artists");
    text(app, "server", app->address[0] || app->field == SERVER ? field_tail(app->address) : "Server address");
    text(app, "user", app->username[0] || app->field == USER ? field_tail(app->username) : "Username");
    char hidden[WAVE_FIELD_SIZE];
    size_t n = 0;
    for (const unsigned char *p = (const unsigned char *)app->password; *p; ++p)
        n += (*p & 0xC0u) != 0x80u;
    if (n > 50)
        n = 50;
    memset(hidden, '*', n);
    hidden[n] = '\0';
    const char *placeholder = "Password";
#ifdef WAVE_NETWORK
    if (saved_password_available(app))
        placeholder = "Saved in vault";
    number(app, "account.saved", app->saved.server[0] != '\0');
#endif
    text(app, "password", n || app->field == PASSWORD ? hidden : placeholder);
}

static void edit(struct app *app, enum field field)
{
    if (app->field == field)
        return;
    if (field >= SERVER && app->signed_in)
        return;
#ifdef WAVE_NETWORK
    if (field >= SERVER && app->busy)
        return;
#endif
    app->field = field;
    number(app, "focus", field);
    (void)libdmview_rent_request_text(app->claim, field != NO_FIELD);
    typed_labels(app);
}

static void goto_page(struct app *app, enum page page)
{
    edit(app, NO_FIELD);
    app->page = page;
    number(app, "page", page);
    if (page == PLAYER)
        player(app);
}

static char *field_buffer(struct app *app)
{
    switch (app->field)
    {
        case SEARCH: return app->query;
        case SERVER: return app->address;
        case USER: return app->username;
        case PASSWORD: return app->password;
        default: return NULL;
    }
}

static void typed(struct app *app, const libdmview_event_t *event)
{
    char *value = field_buffer(app);
    if (!value)
        return;
    if (strcmp(event->name, "char") == 0)
    {
        if (!wave_type(value, WAVE_FIELD_SIZE, (uint32_t)event->value))
            return;
    }
    else if (event->value == 0x2a)
        wave_backspace(value);
    else if (event->value == 0x28 || event->value == 0x29)
    {
        edit(app, NO_FIELD);
        return;
    }
    else
        return;

    typed_labels(app);
#ifdef WAVE_NETWORK
    if (app->field == SEARCH && app->signed_in)
    {
        app->search_pending = true;
        app->edited_at = dmosi_get_tick_count();
        app->results = (struct wave_page){0};
        rows(app);
        text(app, "status", "Searching…");
    }
#endif
}

#ifdef WAVE_NETWORK
static void run_job(struct app *app)
{
    struct wave_job *job = &app->job;
    struct wave_reply *reply = &app->reply;
    if (job->operation == WAVE_RESTORE_ACCOUNT || job->operation == WAVE_FORGET_ACCOUNT)
    {
        memset(reply, 0, sizeof(*reply));
        reply->result = job->operation == WAVE_RESTORE_ACCOUNT ?
                        wave_credentials_identity(&reply->saved) : wave_credentials_forget();
        return;
    }
    if (job->operation != WAVE_LOGIN)
    {
        wave_server_run(&app->server, job, reply, &app->stopping);
        return;
    }

    char typed_password[WAVE_FIELD_SIZE];
    if (job->use_saved_password)
    {
        int result = wave_credentials_password(job->server, job->username, job->password);
        if (result != 0)
        {
            memset(reply, 0, sizeof(*reply));
            reply->vault_result = result;
            return;
        }
    }
    else
        wave_copy(typed_password, sizeof(typed_password), job->password);

    wave_server_run(&app->server, job, reply, &app->stopping);
    if (!job->use_saved_password && reply->result == 200)
        reply->vault_result = wave_credentials_save(job->server, job->username, typed_password);
    wave_erase(typed_password, sizeof(typed_password));
}

static void worker(void *arg)
{
    struct app *app = arg;
    for (;;)
    {
        (void)dmosi_semaphore_wait(app->wake, 1, -1);
        if (atomic_load_explicit(&app->stopping, memory_order_relaxed))
            break;
        run_job(app);
        atomic_store_explicit(&app->complete, true, memory_order_release);
    }
    wave_server_close(&app->server);
}
static dmosi_thread_entry_t const volatile worker_entry DMOD_GLOBAL_POINTER = worker;

static void submit(struct app *app, enum wave_operation operation)
{
    app->job.operation = operation;
    app->busy = true;
    (void)dmosi_semaphore_post(app->wake, 1);
}

static void browse(struct app *app, int32_t offset)
{
    app->search_pending = false;
    wave_copy(app->job.query, sizeof(app->job.query), app->query);
    app->job.offset = offset;
    text(app, "status", "Loading library…");
    submit(app, WAVE_BROWSE);
}

static void sign(struct app *app)
{
    if (app->busy)
        return;
    edit(app, NO_FIELD);
    if (app->signed_in)
    {
        text(app, "account.status", "Signing out…");
        submit(app, WAVE_LOGOUT);
        return;
    }
    bool use_saved = !app->password[0] && saved_password_available(app);
    if (!app->address[0] || !app->username[0] || (!app->password[0] && !use_saved))
    {
        text(app, "account.status", "Enter the server address, username and password");
        return;
    }
    app->job.use_saved_password = use_saved;
    wave_copy(app->job.server, sizeof(app->job.server), app->address);
    wave_copy(app->job.username, sizeof(app->job.username), app->username);
    wave_copy(app->job.password, sizeof(app->job.password), app->password);
    wave_erase(app->password, sizeof(app->password));
    typed_labels(app);
    text(app, "account.status", "Signing in…");
    submit(app, WAVE_LOGIN);
}

static void start_track(struct app *app, int32_t index)
{
    if (index < 0 || index >= app->results.count)
        return;
    app->player.track = app->results.tracks[index];
    if (!app->output_count)
    {
        goto_page(app, PLAYER);
        text(app, "player.status", "Looking for Wave outputs…");
        submit(app, WAVE_OUTPUTS);
        return;
    }
    app->job.page = app->results;
    app->job.selection = (unsigned)index;
    wave_copy(app->job.device, sizeof(app->job.device), app->outputs[app->output_index].id);
    goto_page(app, PLAYER);
    text(app, "player.status", "Starting playback…");
    submit(app, WAVE_START);
}

static void signed_out(struct app *app, const char *status)
{
    app->signed_in = false;
    app->search_pending = false;
    app->results = (struct wave_page){0};
    app->player = (struct wave_player){0};
    app->output_count = app->output_index = 0;
    rows(app);
    text(app, "sign.label", "Sign in");
    text(app, "status", "Connect to a Wave server");
    text(app, "account.status", status);
    goto_page(app, ACCOUNT);
}

static const char *error_message(int result)
{
    switch (result)
    {
        case 401: return "Check your Wave username and password";
        case 403: return "Your account cannot use this feature";
        case 409: return "Playback changed. Try again";
        case 429: return "Too many sign-in attempts";
        case -EINVAL: return "Enter an HTTP or HTTPS server address";
        case -ENOENT: return "Install the server CA certificate";
        case -ENOTSUP: return "HTTPS is unavailable in this build";
        case -EHOSTUNREACH: return "Server address could not be resolved";
        case DMHTTP_ERR_TLS: return "TLS verification failed. Check the CA and clock";
        case DMHTTP_ERR_TIMEOUT: return "Wave server timed out";
        default: return "Could not complete the Wave request";
    }
}

static void take_reply(struct app *app)
{
    if (!atomic_exchange_explicit(&app->complete, false, memory_order_acquire))
        return;
    app->busy = false;
    enum wave_operation op = app->job.operation;
    const struct wave_reply *r = &app->reply;
    if (op == WAVE_RESTORE_ACCOUNT)
    {
        if (r->result == 0)
        {
            app->saved = r->saved;
            wave_copy(app->address, sizeof(app->address), app->saved.server);
            wave_copy(app->username, sizeof(app->username), app->saved.username);
            typed_labels(app);
        }
        else if (r->result != -ENOENT)
            text(app, "account.status", "Saved account unavailable");
        return;
    }
    if (op == WAVE_FORGET_ACCOUNT)
    {
        if (r->result == 0)
        {
            app->saved = (struct wave_identity){0};
            app->saved_password_rejected = false;
            typed_labels(app);
        }
        text(app, "account.status", r->result == 0 ? "Saved password removed" : "Could not remove saved password");
        return;
    }
    if (op == WAVE_LOGIN && app->job.use_saved_password)
    {
        if (r->vault_result != 0 || r->result == 401)
        {
            app->saved_password_rejected = true;
            typed_labels(app);
            text(app, "account.status", "Enter your password again");
            return;
        }
    }
    if (op == WAVE_LOGOUT)
    {
        signed_out(app, r->result < 0 ? "Signed out here. Server could not be reached" : "Signed out");
        return;
    }
    if (r->result == 401 && op != WAVE_LOGIN)
    {
        signed_out(app, "Session expired. Sign in again");
        return;
    }
    if (op == WAVE_BROWSE && app->search_pending)
        return;
    if (r->result < 200 || r->result >= 300)
    {
        const char *property = op == WAVE_LOGIN ? "account.status" : op == WAVE_BROWSE ? "status" : "player.status";
        text(app, property, error_message(r->result));
        return;
    }
    switch (op)
    {
        case WAVE_LOGIN:
            app->signed_in = true;
            text(app, "sign.label", "Sign out");
            if (r->vault_result == 0)
            {
                wave_copy(app->saved.server, sizeof(app->saved.server), app->job.server);
                wave_copy(app->saved.username, sizeof(app->saved.username), app->job.username);
                app->saved_password_rejected = false;
                typed_labels(app);
            }
            char status[64];
            const char *scheme = strncmp(app->job.server, "http://", 7) == 0 ? "HTTP" : "HTTPS";
            Dmod_SnPrintf(status, sizeof(status), "Connected over %s · %s", scheme,
                          r->vault_result == 0 ? "password saved" : "vault unavailable");
            text(app, "account.status", status);
            goto_page(app, LIBRARY);
            browse(app, 0);
            break;
        case WAVE_BROWSE: {
            app->results = r->page;
            rows(app);
            char status[64];
            if (r->page.count)
                Dmod_SnPrintf(status, sizeof(status), "%d–%d of %d tracks", (int)r->page.offset + 1,
                              (int)(r->page.offset + r->page.count), (int)r->page.total);
            else
                wave_copy(status, sizeof(status), "No matching tracks");
            text(app, "status", status);
            break;
        }
        case WAVE_OUTPUTS: {
            char selected[WAVE_ID_SIZE] = "";
            if (app->output_count)
                wave_copy(selected, sizeof(selected), app->outputs[app->output_index].id);
            memcpy(app->outputs, r->outputs, sizeof(app->outputs));
            app->output_count = r->output_count;
            app->output_index = 0;
            for (unsigned i = 0; i < app->output_count; ++i)
                if (strcmp(app->outputs[i].id, selected) == 0)
                    app->output_index = i;
            if (r->player.id[0] || app->player.id[0])
                app->player = r->player;
            player(app);
            break;
        }
        case WAVE_START:
        case WAVE_COMMAND:
            app->player = r->player;
            player(app);
            break;
        case WAVE_LOGOUT:
        case WAVE_RESTORE_ACCOUNT:
        case WAVE_FORGET_ACCOUNT: break;
    }
}

static void tick(struct app *app)
{
    take_reply(app);
    if (app->busy || !app->signed_in)
        return;
    uint32_t now = dmosi_get_tick_count();
    if (app->search_pending && now - app->edited_at >= SEARCH_DELAY)
        browse(app, 0);
    else if (app->page == PLAYER && now - app->refreshed_at >= REFRESH_DELAY)
    {
        app->refreshed_at = now;
        submit(app, WAVE_OUTPUTS);
    }
}
#endif

static void event_received(struct app *app, const libdmview_event_t *event)
{
    const char *name = event->name;
    int32_t value = event->value;
    if (strcmp(name, "page") == 0 && value >= LIBRARY && value <= ACCOUNT)
        goto_page(app, (enum page)value);
    else if (strcmp(name, "edit") == 0 && value >= SEARCH && value <= PASSWORD &&
             ((value == SEARCH && app->page == LIBRARY) || (value >= SERVER && app->page == ACCOUNT)))
        edit(app, app->field == value ? NO_FIELD : (enum field)value);
    else if (strcmp(name, "char") == 0 || strcmp(name, "key") == 0)
        typed(app, event);
    else if (strcmp(name, "rent.size") == 0)
        number(app, "compact", (uint16_t)value < 635);
#ifdef WAVE_NETWORK
    else if (strcmp(name, "sign") == 0)
        sign(app);
    else if (!app->busy && app->page == ACCOUNT && strcmp(name, "forget") == 0)
    {
        edit(app, NO_FIELD);
        submit(app, WAVE_FORGET_ACCOUNT);
    }
    else if (!app->busy && app->signed_in && strcmp(name, "browse") == 0)
    {
        int32_t offset = app->results.offset;
        if (value < 0 && offset >= WAVE_PAGE_SIZE)
            browse(app, offset - WAVE_PAGE_SIZE);
        if (value > 0 && app->results.total - offset > app->results.count)
            browse(app, offset + app->results.count);
    }
    else if (!app->busy && app->signed_in && strcmp(name, "track") == 0)
        start_track(app, value);
    else if (!app->busy && app->signed_in && strcmp(name, "play") == 0 && app->player.id[0])
    {
        wave_copy(app->job.action, sizeof(app->job.action), value < 0 ? "previous" : value > 0 ? "next" : "toggle");
        submit(app, WAVE_COMMAND);
    }
    else if (!app->busy && app->signed_in && strcmp(name, "output") == 0)
    {
        if (app->output_count > 1)
        {
            app->output_index = (app->output_index + 1) % app->output_count;
            text(app, "player.status", app->outputs[app->output_index].name);
        }
        else
            submit(app, WAVE_OUTPUTS);
    }
#else
    else if (strcmp(name, "sign") == 0 || strcmp(name, "output") == 0)
        text(app, app->page == PLAYER ? "player.status" : "account.status", "Networking is unavailable in this build");
#endif
}

static void load_address(struct app *app)
{
    void *file = Dmod_FileOpen(DEFAULT_SERVER, "r");
    if (!file)
        return;
    size_t size = Dmod_FileRead(app->address, 1, sizeof(app->address) - 1, file);
    Dmod_FileClose(file);
    app->address[size] = '\0';
    for (size_t i = 0; i < size; ++i)
        if (app->address[i] == '\r' || app->address[i] == '\n')
        {
            app->address[i] = '\0';
            break;
        }
}

int main(int argc, char **argv)
{
    const char *display = NULL;
    const char *view = NULL;
    const char *ca = DEFAULT_CA;
    for (int i = 1; i < argc; ++i)
    {
        if (!strcmp(argv[i], "--display") && i + 1 < argc)
            display = argv[++i];
        else if (!strcmp(argv[i], "--view") && i + 1 < argc)
            view = argv[++i];
        else if (!strcmp(argv[i], "--ca") && i + 1 < argc)
            ca = argv[++i];
        else
            return -EINVAL;
    }
    if (!view)
    {
        void *file = Dmod_FileOpen(EXTERNAL_VIEW, "rb");
        view = file ? EXTERNAL_VIEW : EMBEDDED_VIEW;
        if (file)
            Dmod_FileClose(file);
    }
    struct app *app = Dmod_Malloc(sizeof(*app));
    if (!app)
        return -ENOMEM;
    memset(app, 0, sizeof(*app));
    int result = libdmview_claim(display, view, &app->claim);
    if (result != 0)
    {
        Dmod_Free(app);
        return result;
    }

#ifdef WAVE_NETWORK
    app->server.ca_path = ca;
    atomic_init(&app->complete, false);
    atomic_init(&app->stopping, false);
    app->wake = dmosi_semaphore_create(0, 1);
    if (app->wake)
        app->thread = dmosi_thread_create(worker_entry, app, 1, 16384, "wave-api", NULL);
    if (!app->thread)
    {
        result = -ENOMEM;
        goto cleanup;
    }
#else
    (void)ca;
#endif

    load_address(app);
    typed_labels(app);
#ifdef WAVE_NETWORK
    submit(app, WAVE_RESTORE_ACCOUNT);
#endif
    uint16_t width, height;
    if (libdmview_rent_get_size(app->claim, &width, &height) == 0)
        number(app, "compact", height < 635);
    libdmview_event_t event;
    while ((result = libdmview_wait_event(app->claim, &event, 50)) == 0 || result == -ETIMEDOUT)
    {
        if (result == 0)
            event_received(app, &event);
#ifdef WAVE_NETWORK
        tick(app);
#endif
    }

#ifdef WAVE_NETWORK
cleanup:
    if (app->thread)
    {
        atomic_store_explicit(&app->stopping, true, memory_order_relaxed);
        (void)dmosi_semaphore_post(app->wake, 1);
        (void)dmosi_thread_join(app->thread);
        dmosi_thread_destroy(app->thread);
    }
    if (app->wake)
        dmosi_semaphore_destroy(app->wake);
#endif
    wave_erase(app->password, sizeof(app->password));
    (void)libdmview_release(app->claim);
    Dmod_Free(app);
    return result == -ENOENT ? 0 : result;
}
