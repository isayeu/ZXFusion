#ifndef ZX_SSH_TRANSPORT_H
#define ZX_SSH_TRANSPORT_H

#include "hmac_drbg.h"

#define ZX_SSH_MSG_KEXINIT 20u
#define ZX_SSH_KEXINIT_LIST_COUNT 10u
#define ZX_SSH_KEXINIT_REQUIRED_LISTS 8u
#define ZX_SSH_IDENT_MAX_LINE 255u

#define ZX_SSH_IDENT_INCOMPLETE 0
#define ZX_SSH_IDENT_BANNER 1
#define ZX_SSH_IDENT_VERSION_2 2
#define ZX_SSH_IDENT_UNSUPPORTED (-2)
#define ZX_SSH_TRANSPORT_INVALID (-1)
#define ZX_SSH_NEGOTIATION_NO_MATCH (-2)

typedef struct {
    const unsigned char *data;
    unsigned long length;
} zx_ssh_name_list;

typedef struct {
    unsigned char cookie[16];
    zx_ssh_name_list lists[ZX_SSH_KEXINIT_LIST_COUNT];
    unsigned int first_kex_packet_follows;
} zx_ssh_kexinit;

typedef struct {
    /* kex, host key, ciphers c2s/s2c, MACs c2s/s2c, compression c2s/s2c */
    zx_ssh_name_list algorithms[ZX_SSH_KEXINIT_REQUIRED_LISTS];
    unsigned int discard_peer_guess;
} zx_ssh_kex_selection;

/*
 * Consume one CRLF-terminated identification/banner line. Returns 0 when
 * incomplete, BANNER for a pre-identification line, VERSION_2 for SSH-2.0
 * (or compatibility SSH-1.99), UNSUPPORTED for another SSH version, or -1.
 * identifier_length excludes CRLF and is set only for a valid SSH ID line.
 */
int zx_ssh_ident_decode_line(const unsigned char *input,
                             unsigned long input_length,
                             unsigned long *consumed,
                             unsigned long *identifier_length);

/*
 * Encode/decode SSH_MSG_KEXINIT payloads (without packet framing). Decoded
 * name-list spans point into the caller's payload buffer and must not outlive it.
 */
int zx_ssh_kexinit_encode(const zx_ssh_name_list lists[ZX_SSH_KEXINIT_LIST_COUNT],
                          unsigned int first_kex_packet_follows,
                          zx_hmac_drbg_ctx *random,
                          unsigned char *output,
                          unsigned long output_capacity);
int zx_ssh_kexinit_decode(const unsigned char *payload,
                          unsigned long payload_length,
                          zx_ssh_kexinit *decoded);

/*
 * Select the first common algorithm in client preference order. The result
 * spans refer to the client's KEXINIT storage. discard_peer_guess is set
 * when peer_is_client/server's optimistic first choice was incorrect. The
 * selected KEX implementation must still validate host-key capabilities.
 */
int zx_ssh_kexinit_negotiate(const zx_ssh_kexinit *client,
                             const zx_ssh_kexinit *server,
                             unsigned int peer_is_client,
                             zx_ssh_kex_selection *selection);

#endif
