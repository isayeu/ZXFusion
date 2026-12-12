#ifndef ZX_SSH_PACKET_H
#define ZX_SSH_PACKET_H

#include "hmac_drbg.h"

#define ZX_SSH_MAC_SIZE 32u
#define ZX_SSH_PACKET_MAX_PAYLOAD 32768u
#define ZX_SSH_PACKET_MAX_FRAME 35000u

#define ZX_SSH_PACKET_INVALID (-1)
#define ZX_SSH_PACKET_NO_SPACE (-2)

/*
 * SSH binary packet framing with hmac-sha2-256 and no encryption.
 * block_size is the negotiated cipher block size (8 for the unencrypted
 * framing used before NEWKEYS); valid values are 8..128.
 * Encode returns frame bytes, or ZX_SSH_PACKET_INVALID.
 * Decode returns consumed frame bytes, 0 for an incomplete frame, or a
 * negative error. Output payload is copied only after the MAC is verified.
 */
int zx_ssh_packet_encode(unsigned int sequence_number,
                         const unsigned char mac_key[32],
                         unsigned int block_size,
                         zx_hmac_drbg_ctx *random,
                         const unsigned char *payload,
                         unsigned long payload_length,
                         unsigned char *frame,
                         unsigned long frame_capacity);

int zx_ssh_packet_decode(unsigned int sequence_number,
                         const unsigned char mac_key[32],
                         unsigned int block_size,
                         const unsigned char *frame,
                         unsigned long frame_length,
                         unsigned char *payload,
                         unsigned long payload_capacity,
                         unsigned long *payload_length);

/* Unauthenticated framing for the initial SSH exchange, before NEWKEYS. */
int zx_ssh_packet_encode_clear(unsigned int block_size,
                               zx_hmac_drbg_ctx *random,
                               const unsigned char *payload,
                               unsigned long payload_length,
                               unsigned char *frame,
                               unsigned long frame_capacity);
int zx_ssh_packet_decode_clear(unsigned int block_size,
                               const unsigned char *frame,
                               unsigned long frame_length,
                               unsigned char *payload,
                               unsigned long payload_capacity,
                               unsigned long *payload_length);

#endif
