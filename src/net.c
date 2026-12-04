/* DMOD TCP adapter based on the transport in dmhttp's httpprobe. */
#include "dmod.h"
#include "net.h"
#include <errno.h>
#include "dmhttp.h"
#include "dmtcp.h"
#include "dmdns.h"
#include "dmcrypto.h"
#include "dmosi.h"
#include <string.h>
#define RX_CAPACITY 32768u
struct adapter
{
    dmip_addr_t ip;
    dmtcp_conn_t conn;
    dmosi_mutex_t lock;
    dmosi_semaphore_t ready;
    atomic_uint pending;
    uint8_t rx[RX_CAPACITY];
    size_t head, count;
    bool started, connected, eof, failed;
};
static void wake(struct adapter *a)
{
    if (atomic_exchange_explicit(&a->pending, 1, memory_order_relaxed) == 0)
        (void)dmosi_semaphore_post(a->ready, 1);
}

static void wait_ready(struct adapter *a)
{
    if (dmosi_semaphore_wait(a->ready, 1, 25) == 0)
        atomic_store_explicit(&a->pending, 0, memory_order_relaxed);
}

static void wait_for_close(struct adapter *a, bool peer_fin, uint32_t timeout)
{
    uint32_t start = dmosi_get_tick_count();
    for (;;)
    {
        dmosi_mutex_lock(a->lock);
        bool done = !a->conn || (peer_fin && a->eof);
        dmosi_mutex_unlock(a->lock);
        if (done || dmosi_get_tick_count() - start >= timeout)
            return;
        wait_ready(a);
    }
}
static void established(dmtcp_conn_t conn, void *user)
{
    (void)conn;
    struct adapter *a = user;
    dmosi_mutex_lock(a->lock);
    a->connected = true;
    wake(a);
    dmosi_mutex_unlock(a->lock);
}
static void data(dmtcp_conn_t conn, const uint8_t *bytes, size_t n, void *user)
{
    (void)conn;
    struct adapter *a = user;
    dmosi_mutex_lock(a->lock);
    if (!n)
        a->eof = true;
    else if (n > RX_CAPACITY - a->count)
        a->failed = true;
    else
        for (size_t i = 0; i < n; ++i)
        {
            a->rx[(a->head + a->count) % RX_CAPACITY] = bytes[i];
            ++a->count;
        }
    wake(a);
    dmosi_mutex_unlock(a->lock);
}
static void writable(dmtcp_conn_t conn, size_t n, void *user)
{
    (void)conn;
    (void)n;
    wake(user);
}
static void closed(dmtcp_conn_t conn, void *user)
{
    (void)conn;
    struct adapter *a = user;
    dmosi_mutex_lock(a->lock);
    a->conn = NULL;
    a->eof = true;
    wake(a);
    dmosi_mutex_unlock(a->lock);
}
static void reset(dmtcp_conn_t conn, void *user)
{
    (void)conn;
    struct adapter *a = user;
    dmosi_mutex_lock(a->lock);
    a->conn = NULL;
    a->failed = true;
    wake(a);
    dmosi_mutex_unlock(a->lock);
}
static void error(dmtcp_conn_t conn, int rc, void *user)
{
    (void)rc;
    reset(conn, user);
}
static dmtcp_established_handler_t const volatile established_cb DMOD_GLOBAL_POINTER = established;
static dmtcp_data_handler_t const volatile data_cb DMOD_GLOBAL_POINTER = data;
static dmtcp_writable_handler_t const volatile writable_cb DMOD_GLOBAL_POINTER = writable;
static dmtcp_closed_handler_t const volatile closed_cb DMOD_GLOBAL_POINTER = closed;
static dmtcp_reset_handler_t const volatile reset_cb DMOD_GLOBAL_POINTER = reset;
static dmtcp_error_handler_t const volatile error_cb DMOD_GLOBAL_POINTER = error;
static dmtls_result_t open_stream(void *user, const char *host, uint16_t port)
{
    (void)host; /* Resolved on the worker before starting HTTP. */
    struct adapter *a = user;
    dmosi_mutex_lock(a->lock);
    if (!a->started)
    {
        a->started = true;
        dmtcp_conn_callbacks_t cb = {0};
        cb.on_established = established_cb;
        cb.on_data = data_cb;
        cb.on_writable = writable_cb;
        cb.on_closed = closed_cb;
        cb.on_reset = reset_cb;
        cb.on_error = error_cb;
        if (dmtcp_connect(&a->ip, port, 0, &cb, a, &a->conn) != 0)
            a->failed = true;
    }
    dmtls_result_t rc = a->failed ? DMTLS_ERR_TRANSPORT : a->connected ? DMTLS_OK : DMTLS_WANT_READ;
    dmosi_mutex_unlock(a->lock);
    return rc;
}
static void close_stream(void *user)
{
    struct adapter *a = user;

    /* HTTP sends Connection: close. Let the peer FIN arrive first so a
     * successful request ends in LAST_ACK and the TCP receive callback can
     * release the connection, including any final payload in the same segment. */
    wait_for_close(a, true, 250);
    dmosi_mutex_lock(a->lock);
    if (a->conn)
        (void)dmtcp_close(a->conn);
    dmosi_mutex_unlock(a->lock);
    wait_for_close(a, false, 5000);

    dmosi_mutex_lock(a->lock);
    if (a->conn)
    {
        (void)dmtcp_conn_set_callbacks(a->conn, NULL, NULL);
        (void)dmtcp_abort(a->conn);
        a->conn = NULL;
    }
    dmosi_mutex_unlock(a->lock);
}
static dmtls_result_t send_stream(void *user, const uint8_t *bytes, size_t n, size_t *sent)
{
    struct adapter *a = user;
    *sent = 0;
    dmosi_mutex_lock(a->lock);
    int count = a->failed || !a->conn ? -1 : dmtcp_send(a->conn, bytes, n);
    dmosi_mutex_unlock(a->lock);
    if (count < 0)
        return DMTLS_ERR_TRANSPORT;
    if (!count)
        return DMTLS_WANT_WRITE;
    *sent = (size_t)count;
    return DMTLS_OK;
}
static dmtls_result_t recv_stream(void *user, uint8_t *bytes, size_t n, size_t *received)
{
    struct adapter *a = user;
    *received = 0;
    dmosi_mutex_lock(a->lock);
    dmtls_result_t rc = DMTLS_OK;
    if (a->failed)
        rc = DMTLS_ERR_TRANSPORT;
    else if (a->count)
    {
        if (n > a->count)
            n = a->count;
        for (size_t i = 0; i < n; ++i)
            bytes[i] = a->rx[(a->head + i) % RX_CAPACITY];
        a->head = (a->head + n) % RX_CAPACITY;
        a->count -= n;
        *received = n;
    }
    else if (!a->eof)
        rc = DMTLS_WANT_READ;
    dmosi_mutex_unlock(a->lock);
    return rc;
}
#ifdef WAVE_TLS
static int entropy(void *user, uint8_t *bytes, size_t n)
{
    (void)user;
    return dmcrypto_random(bytes, n);
}
#endif
static dmhttp_open_fn const volatile open_cb DMOD_GLOBAL_POINTER = open_stream;
static dmhttp_close_fn const volatile close_cb DMOD_GLOBAL_POINTER = close_stream;
static dmtls_send_fn const volatile send_cb DMOD_GLOBAL_POINTER = send_stream;
static dmtls_recv_fn const volatile recv_cb DMOD_GLOBAL_POINTER = recv_stream;
#ifdef WAVE_TLS
static dmtls_entropy_fn const volatile entropy_cb DMOD_GLOBAL_POINTER = entropy;
#endif

int wave_net_open(struct wave_net *net, const char *ca_path)
{
#ifdef WAVE_TLS
    if (net->tls)
        return 0;
    const size_t limit = 32768;
    void *file = Dmod_FileOpen(ca_path, "rb");
    if (!file)
        return -ENOENT;
    unsigned char *ca = Dmod_Malloc(limit + 1);
    size_t size = ca ? Dmod_FileRead(ca, 1, limit + 1, file) : 0;
    Dmod_FileClose(file);
    int rc = -EINVAL;
    if (size && size <= limit)
    {
        if (!net->owns_tls)
        {
            dmtls_platform_t platform = { .entropy = entropy_cb, .heap_limit = 512 * 1024, .max_connections = 2 };
            rc = dmtls_initialize(&platform);
            if (rc == DMTLS_OK)
                net->owns_tls = true;
        }
        else
            rc = DMTLS_OK;
        if (rc == DMTLS_OK || rc == DMTLS_ERR_BUSY)
            rc = dmtls_config_create(ca, size, &net->tls);
    }
    if (ca)
        Dmod_Free(ca);
    return rc == DMTLS_OK ? 0 : -EIO;
#else
    (void)net;
    (void)ca_path;
    return -ENOTSUP;
#endif
}

void wave_net_close(struct wave_net *net)
{
#ifdef WAVE_TLS
    if (net->tls)
        dmtls_config_destroy(net->tls);
    if (net->owns_tls)
        dmtls_shutdown();
    memset(net, 0, sizeof(*net));
#else
    (void)net;
#endif
}

/* The TLS name is resolved here, and dmhttp still verifies that same name
 * against the certificate when it opens TLS. */
static int resolve(const char *url, dmip_addr_t *ip)
{
    const char *start = url + (strncmp(url, "https://", 8) == 0 ? 8 : 7);
    size_t length = 0;
    while (start[length] && start[length] != ':' && start[length] != '/')
        ++length;
    char host[DMHTTP_HOST_MAX + 1];
    if (!length || length >= sizeof(host))
        return -EINVAL;
    memcpy(host, start, length);
    host[length] = 0;
    if (dmdns_parse_address(host, ip) == 0)
        return 0;
    dmip_addr_t *addresses = NULL;
    size_t count = 0;
    int result = dmdns_resolve(host, dmip_family_v4, &addresses, &count, 600);
    if (result == 0 && count)
        *ip = addresses[0];
    else
        result = -EHOSTUNREACH;
    if (addresses)
        Dmod_Free(addresses);
    return result;
}

int wave_net_json(struct wave_net *net, const char *url, dmhttp_method_t method,
                  const char *token, const char *json, char *out, size_t capacity,
                  const atomic_bool *stopping)
{
    struct adapter *a = Dmod_Malloc(sizeof(*a));
    if (!a)
        return -ENOMEM;
    memset(a, 0, sizeof(*a));
    atomic_init(&a->pending, 0);
    int result = resolve(url, &a->ip);
    dmhttp_t request = NULL;
    if (result)
        goto done;
    a->lock = dmosi_mutex_create(true);
    a->ready = dmosi_semaphore_create(0, 1);
    if (!a->lock || !a->ready)
    {
        result = -ENOMEM;
        goto done;
    }
    dmhttp_options_t options = {
        .transport = { .open = open_cb, .close = close_cb,
                       .stream = { .send = send_cb, .receive = recv_cb, .user = a } },
        .tls_config = net->tls, .method = method, .timeout_ms = 10000,
        .max_body_bytes = capacity - 1
    };
    result = dmhttp_create_api(url, &options, token, json, strncmp(url, "http://", 7) == 0, &request);
    if (result != DMHTTP_OK)
        goto done;
    bool headers = false;
    size_t used = 0;
    do
    {
        if (atomic_load_explicit(stopping, memory_order_relaxed))
        {
            result = -ECANCELED;
            goto done;
        }
        if (!headers)
        {
            result = dmhttp_step(request);
            if (result == DMHTTP_OK)
                headers = true;
        }
        else
        {
            unsigned char chunk[1024];
            size_t received = 0;
            result = dmhttp_read(request, chunk, sizeof(chunk), &received);
            if (received >= capacity - used)
            {
                result = -EOVERFLOW;
                goto done;
            }
            memcpy(out + used, chunk, received);
            used += received;
        }
        if (result == DMHTTP_WANT_READ || result == DMHTTP_WANT_WRITE)
            wait_ready(a);
    } while (result >= 0 && result != DMHTTP_DONE);
    if (result == DMHTTP_DONE)
    {
        dmhttp_response_t response;
        dmhttp_response(request, &response);
        out[used] = '\0';
        result = (int)response.status_code;
    }
done:
    if (request)
        dmhttp_destroy(request);
    if (a->ready)
        dmosi_semaphore_destroy(a->ready);
    if (a->lock)
        dmosi_mutex_destroy(a->lock);
    Dmod_Free(a);
    return result;
}
