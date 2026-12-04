/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 28-Oct-2026
 *
 * MicroWAPHttps — https:// over a WiFiClientSecure (ESP32)
 *
 * A separate header so the TLS client (mbedTLS's X.509 and handshake
 * code, ~94 KB of flash) links in only for sketches that use it; the
 * examples do.
 * Include it in one source file:
 *
 *   #include <WiFiClientSecure.h>
 *   #include <MicroWAPHttps.h>
 *   WiFiClientSecure httpsClient;
 *   ...
 *   cfg.https = wapHttps(httpsClient, ca_pem);
 *
 * ca_pem: PEM text of the CA certificates trusted to sign servers (one
 * or more, concatenated; must stay valid).  A server they don't vouch for, or every server
 * with ca_pem = nullptr, gets the browser's Accept / Cancel prompt, and
 * Accept connects without verification.  The handshake takes ~57 KB of
 * heap while it runs (measured on an ESP32).  Dates are checked once the clock is set
 * (configTime).
 */
#ifndef MICROWAP_HTTPS_HPP
#define MICROWAP_HTTPS_HPP

#if !defined(ESP32)
#error "MicroWAPHttps.h: WiFiClientSecure as on ESP32 (arduino-esp32 3.x)"
#endif

#include <WiFiClientSecure.h>
#include <mbedtls/x509.h>
#include "MicroWAP.h"

extern "C" {
#include "net/net.h"
}

namespace wap_https {
    static WiFiClientSecure *g_client;
    static const char       *g_ca;

    /* Trust is set before each connection: setCACert to verify
     * (arduino-esp32 3.x: it also ends a previous setInsecure), or none
     * once the user accepted the server */
    static int connect(const char *host, uint16_t port, int timeout_ms,
                       int verify)
    {
        WiFiClientSecure &c = *g_client;
        if (verify && !g_ca)
            return WAP_TLS_UNTRUSTED;       /* nothing to verify against */
        if (verify)
            c.setCACert(g_ca);
        else
            c.setInsecure();
        c.setHandshakeTimeout((unsigned long)(timeout_ms / 1000));
        if (c.connect(host, port))
            return 0;
        char why[1];
        if (verify && c.lastError(why, sizeof(why)) ==
            MBEDTLS_ERR_X509_CERT_VERIFY_FAILED)
            return WAP_TLS_UNTRUSTED;
        return -1;
    }
}

static inline const wap_https_t *wapHttps(WiFiClientSecure &client,
                                          const char       *ca_pem = nullptr)
{
    static wap_https_t h;
    wap_https::g_client = &client;
    wap_https::g_ca     = ca_pem;
    h.client  = &client;
    h.connect = wap_https::connect;
    return &h;
}

#endif /* MICROWAP_HTTPS_HPP */
