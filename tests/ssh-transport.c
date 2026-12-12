#include <stdio.h>
#include <string.h>

#include "ssh_transport.h"

int zx_random(unsigned char *buffer, unsigned int length) {
    (void)buffer;
    (void)length;
    return -1;
}

static int check_identification(const char *line, int expected_result,
                                unsigned long expected_length) {
    unsigned long consumed = 99;
    unsigned long identifier_length = 99;
    int result = zx_ssh_ident_decode_line((const unsigned char *)line,
        (unsigned long)strlen(line), &consumed, &identifier_length);
    if (result != expected_result ||
        (expected_result == ZX_SSH_IDENT_INCOMPLETE && consumed != 0) ||
        (expected_result == ZX_SSH_IDENT_VERSION_2 &&
         (consumed != strlen(line) || identifier_length != expected_length))) {
        fprintf(stderr, "identification parse failed: %s (%d, %lu, %lu)\n",
                line, result, consumed, identifier_length);
        return 0;
    }
    return 1;
}

int main(void) {
    static const char openssh[] = "SSH-2.0-OpenSSH_9.6p1\r\n";
    static const char hyphenated[] = "SSH-2.0-ZX-Fusion_Test\r\n";
    static const char compatibility[] = "SSH-1.99-legacy-client\r\n";
    static const char old_version[] = "SSH-1.5-legacy-client\r\n";
    static const char banner[] = "Authorized access only\r\n";
    static const char truncated[] = "SSH-2.0-OpenSSH";
    static const char bad_lf[] = "SSH-2.0-OpenSSH\n";
    static const char empty_software[] = "SSH-2.0-\r\n";
    static const char bad_version[] = "SSH-two-OpenSSH\r\n";
    if (!check_identification(openssh, ZX_SSH_IDENT_VERSION_2,
                              strlen(openssh) - 2) ||
        !check_identification(hyphenated, ZX_SSH_IDENT_VERSION_2,
                              strlen(hyphenated) - 2) ||
        !check_identification(compatibility, ZX_SSH_IDENT_VERSION_2,
                              strlen(compatibility) - 2) ||
        !check_identification(old_version, ZX_SSH_IDENT_UNSUPPORTED, 0) ||
        !check_identification(banner, ZX_SSH_IDENT_BANNER, 0) ||
        !check_identification(truncated, ZX_SSH_IDENT_INCOMPLETE, 0) ||
        !check_identification(bad_lf, ZX_SSH_TRANSPORT_INVALID, 0) ||
        !check_identification(empty_software, ZX_SSH_TRANSPORT_INVALID, 0) ||
        !check_identification(bad_version, ZX_SSH_TRANSPORT_INVALID, 0))
        return 1;
    puts("SSH identification parsing accepts RFC software names and rejects malformed lines");
    return 0;
}
