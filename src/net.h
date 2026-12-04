#ifndef WAVE_NET_H
#define WAVE_NET_H

#include <dmhttp.h>
#include <stdatomic.h>

struct wave_net {
    dmtls_config_t tls;
    bool owns_tls;
};

int wave_net_open(struct wave_net *net, const char *ca_path);
void wave_net_close(struct wave_net *net);
int wave_net_json(struct wave_net *net, const char *url, dmhttp_method_t method,
                  const char *token, const char *json, char *out, size_t capacity,
                  const atomic_bool *stopping);

#endif
