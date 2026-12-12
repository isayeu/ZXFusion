#ifndef ZX_SSH_PACKET_H
#define ZX_SSH_PACKET_H

#include "hmac_drbg.h"
#include "aes128.h"

#define ZX_SSH_MAC_SIZE 32u
#define ZX_SSH_MAC_SHA256 1u
#define ZX_SSH_MAC_SHA512 2u
#define ZX_SSH_MAC_SHA256_ETM 3u
#define ZX_SSH_MAC_SHA512_ETM 4u
#define ZX_SSH_MAC_MAX_SIZE 64u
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

/* SSH transport packet with an AES-CTR context (AES-128/192/256) and
   classic hmac-sha2-256. The MAC covers sequence_number || plaintext packet;
   the packet bytes, including
   packet_length, are encrypted. Cipher state advances only for a complete
   frame. A bad MAC consumes cipher state; callers must close that connection. */
int zx_ssh_packet_encode_aes128_ctr(unsigned int sequence_number,
                                    zx_aes128_ctr_ctx *cipher,
                                    const unsigned char mac_key[32],
                                    zx_hmac_drbg_ctx *random,
                                    const unsigned char *payload,
                                    unsigned long payload_length,
                                    unsigned char *frame,
                                    unsigned long frame_capacity);
int zx_ssh_packet_decode_aes128_ctr(unsigned int sequence_number,
                                    zx_aes128_ctr_ctx *cipher,
                                    const unsigned char mac_key[32],
                                    unsigned char *frame,
                                    unsigned long frame_length,
                                    unsigned char *payload,
                                    unsigned long payload_capacity,
                                    unsigned long *payload_length);

/* Return the total encrypted frame length once a full first cipher block is
   buffered; 0 means more bytes are needed, negative means invalid framing. */
int zx_ssh_packet_aes128_ctr_frame_size(const zx_aes128_ctr_ctx *cipher,
                                        const unsigned char *frame,
                                        unsigned long frame_length);

/* Algorithm-selectable HMAC transport variants used by the SSH daemon.
   ETM variants authenticate sequence_number || clear packet_length ||
   ciphertext, and verify that MAC before decrypting. */
int zx_ssh_packet_encode_aes_ctr(unsigned int sequence_number,
                                zx_aes128_ctr_ctx *cipher,
                                unsigned int mac_algorithm,
                                const unsigned char *mac_key,
                                zx_hmac_drbg_ctx *random,
                                const unsigned char *payload,
                                unsigned long payload_length,
                                unsigned char *frame,
                                unsigned long frame_capacity);
int zx_ssh_packet_decode_aes_ctr(unsigned int sequence_number,
                                zx_aes128_ctr_ctx *cipher,
                                unsigned int mac_algorithm,
                                const unsigned char *mac_key,
                                unsigned char *frame,
                                unsigned long frame_length,
                                unsigned char *payload,
                                unsigned long payload_capacity,
                                unsigned long *payload_length);
int zx_ssh_packet_aes_ctr_frame_size(const zx_aes128_ctr_ctx *cipher,
                                    unsigned int mac_algorithm,
                                    const unsigned char *frame,
                                    unsigned long frame_length);

#endif
