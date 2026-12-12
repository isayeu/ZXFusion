#include "ssh_transport.h"
#include "ssh_packet.h"

static unsigned int read_u32(const unsigned char *input)
{
    return ((unsigned int)input[0] << 24) |
           ((unsigned int)input[1] << 16) |
           ((unsigned int)input[2] << 8) |
           (unsigned int)input[3];
}

static void write_u32(unsigned char *output, unsigned int value)
{
    output[0] = (unsigned char)(value >> 24);
    output[1] = (unsigned char)(value >> 16);
    output[2] = (unsigned char)(value >> 8);
    output[3] = (unsigned char)value;
}

static int valid_name_list(const unsigned char *data, unsigned long length,
                           int allow_empty)
{
    unsigned long i;
    unsigned long item_length = 0;

    if (!length)
        return allow_empty;
    if (!data)
        return 0;

    for (i = 0; i < length; ++i) {
        unsigned char ch = data[i];
        if (ch == ',') {
            if (!item_length)
                return 0;
            item_length = 0;
        } else {
            if (ch < 33 || ch > 126)
                return 0;
            ++item_length;
        }
    }
    return item_length != 0;
}

static int is_ssh_prefix(const unsigned char *line, unsigned long length)
{
    return length >= 4 && line[0] == 'S' && line[1] == 'S' &&
           line[2] == 'H' && line[3] == '-';
}

static int valid_ssh_ident(const unsigned char *line, unsigned long length,
                           int *is_version_2)
{
    unsigned long i;
    unsigned long version_start = 4;
    unsigned long software_start;
    unsigned long software_end;
    int supported;

    if (length < 8 || !is_ssh_prefix(line, length))
        return 0;

    while (version_start < length && line[version_start] != '-') {
        unsigned char ch = line[version_start];
        if (!((ch >= '0' && ch <= '9') || ch == '.'))
            return 0;
        ++version_start;
    }
    if (version_start >= length || version_start == 4)
        return 0;
    supported = (version_start == 7 && line[4] == '2' && line[5] == '.' &&
                 line[6] == '0') ||
                (version_start == 8 && line[4] == '1' && line[5] == '.' &&
                 line[6] == '9' && line[7] == '9');

    software_start = version_start + 1;
    software_end = software_start;
    while (software_end < length && line[software_end] != ' ')
        ++software_end;
    if (software_end == software_start)
        return 0;
    for (i = software_start; i < software_end; ++i) {
        unsigned char ch = line[i];
        /* softwareversion is printable US-ASCII with no whitespace; hyphens
           are legal (RFC 4253), including in vendor and product names. */
        if (ch < 33 || ch > 126)
            return 0;
    }
    if (software_end < length) {
        if (software_end + 1 == length)
            return 0;
        for (i = software_end + 1; i < length; ++i) {
            if (line[i] < 32 || line[i] > 126)
                return 0;
        }
    }
    *is_version_2 = supported;
    return 1;
}

int zx_ssh_ident_decode_line(const unsigned char *input,
                             unsigned long input_length,
                             unsigned long *consumed,
                             unsigned long *identifier_length)
{
    unsigned long i;
    unsigned long line_length;
    int is_version_2 = 0;

    if (consumed)
        *consumed = 0;
    if (identifier_length)
        *identifier_length = 0;
    if (!input || !consumed || !identifier_length)
        return ZX_SSH_TRANSPORT_INVALID;

    for (i = 0; i < input_length && i < ZX_SSH_IDENT_MAX_LINE; ++i) {
        if (input[i] == '\n') {
            if (!i || input[i - 1] != '\r')
                return ZX_SSH_TRANSPORT_INVALID;
            line_length = i - 1;
            *consumed = i + 1;
            if (is_ssh_prefix(input, line_length)) {
                if (!valid_ssh_ident(input, line_length, &is_version_2))
                    return ZX_SSH_TRANSPORT_INVALID;
                *identifier_length = line_length;
                return is_version_2 ? ZX_SSH_IDENT_VERSION_2 :
                                      ZX_SSH_IDENT_UNSUPPORTED;
            }
            for (i = 0; i < line_length; ++i) {
                if (input[i] == 0 || input[i] == '\r')
                    return ZX_SSH_TRANSPORT_INVALID;
            }
            return ZX_SSH_IDENT_BANNER;
        }
    }
    if (input_length >= ZX_SSH_IDENT_MAX_LINE)
        return ZX_SSH_TRANSPORT_INVALID;
    return ZX_SSH_IDENT_INCOMPLETE;
}

int zx_ssh_kexinit_encode(const zx_ssh_name_list lists[ZX_SSH_KEXINIT_LIST_COUNT],
                          unsigned int first_kex_packet_follows,
                          zx_hmac_drbg_ctx *random,
                          unsigned char *output,
                          unsigned long output_capacity)
{
    unsigned long required = 1 + 16 + 1 + 4;
    unsigned long cursor = 17;
    unsigned int i;

    if (!lists || !random || !output || first_kex_packet_follows > 1)
        return ZX_SSH_TRANSPORT_INVALID;
    for (i = 0; i < ZX_SSH_KEXINIT_LIST_COUNT; ++i) {
        if (!valid_name_list(lists[i].data, lists[i].length,
                             i >= ZX_SSH_KEXINIT_REQUIRED_LISTS) ||
            lists[i].length > ZX_SSH_PACKET_MAX_PAYLOAD)
            return ZX_SSH_TRANSPORT_INVALID;
        required += 4 + lists[i].length;
    }
    if (required > ZX_SSH_PACKET_MAX_PAYLOAD || required > output_capacity)
        return ZX_SSH_TRANSPORT_INVALID;
    if (zx_hmac_drbg_generate(random, output + 1, 16) != 0)
        return ZX_SSH_TRANSPORT_INVALID;

    output[0] = ZX_SSH_MSG_KEXINIT;
    for (i = 0; i < ZX_SSH_KEXINIT_LIST_COUNT; ++i) {
        write_u32(output + cursor, (unsigned int)lists[i].length);
        cursor += 4;
        {
            unsigned long j;
            for (j = 0; j < lists[i].length; ++j)
                output[cursor + j] = lists[i].data[j];
        }
        cursor += lists[i].length;
    }
    output[cursor++] = (unsigned char)first_kex_packet_follows;
    write_u32(output + cursor, 0);
    cursor += 4;
    return (int)cursor;
}

int zx_ssh_kexinit_decode(const unsigned char *payload,
                          unsigned long payload_length,
                          zx_ssh_kexinit *decoded)
{
    zx_ssh_kexinit candidate;
    unsigned long cursor = 17;
    unsigned int i;

    if (!payload || !decoded || payload_length < 1 + 16 + 10 * 4 + 1 + 4 ||
        payload[0] != ZX_SSH_MSG_KEXINIT)
        return ZX_SSH_TRANSPORT_INVALID;
    for (i = 0; i < 16; ++i)
        candidate.cookie[i] = payload[i + 1];

    for (i = 0; i < ZX_SSH_KEXINIT_LIST_COUNT; ++i) {
        unsigned long list_length;
        if (cursor + 4 > payload_length)
            return ZX_SSH_TRANSPORT_INVALID;
        list_length = read_u32(payload + cursor);
        cursor += 4;
        if (list_length > payload_length - cursor ||
            !valid_name_list(payload + cursor, list_length,
                             i >= ZX_SSH_KEXINIT_REQUIRED_LISTS))
            return ZX_SSH_TRANSPORT_INVALID;
        candidate.lists[i].data = payload + cursor;
        candidate.lists[i].length = list_length;
        cursor += list_length;
    }
    if (cursor + 5 != payload_length || payload[cursor] > 1 ||
        read_u32(payload + cursor + 1) != 0)
        return ZX_SSH_TRANSPORT_INVALID;
    candidate.first_kex_packet_follows = payload[cursor];
    *decoded = candidate;
    return (int)payload_length;
}

static int names_equal(const unsigned char *a, unsigned long a_length,
                       const unsigned char *b, unsigned long b_length)
{
    unsigned long i;
    if (a_length != b_length)
        return 0;
    for (i = 0; i < a_length; ++i) {
        if (a[i] != b[i])
            return 0;
    }
    return 1;
}

static int list_has_name(const zx_ssh_name_list *list,
                         const unsigned char *name, unsigned long name_length)
{
    unsigned long start = 0;
    unsigned long i;

    for (i = 0; i <= list->length; ++i) {
        if (i == list->length || list->data[i] == ',') {
            if (names_equal(list->data + start, i - start,
                            name, name_length))
                return 1;
            start = i + 1;
        }
    }
    return 0;
}

static zx_ssh_name_list first_name(const zx_ssh_name_list *list)
{
    zx_ssh_name_list first;
    unsigned long i;
    first.data = list->data;
    first.length = 0;
    for (i = 0; i < list->length && list->data[i] != ','; ++i)
        ++first.length;
    return first;
}

int zx_ssh_kexinit_negotiate(const zx_ssh_kexinit *client,
                             const zx_ssh_kexinit *server,
                             unsigned int peer_is_client,
                             zx_ssh_kex_selection *selection)
{
    zx_ssh_kex_selection result;
    const zx_ssh_kexinit *peer;
    unsigned int i;

    if (!client || !server || !selection || peer_is_client > 1)
        return ZX_SSH_TRANSPORT_INVALID;
    for (i = 0; i < ZX_SSH_KEXINIT_LIST_COUNT; ++i) {
        if (!valid_name_list(client->lists[i].data, client->lists[i].length,
                             i >= ZX_SSH_KEXINIT_REQUIRED_LISTS) ||
            !valid_name_list(server->lists[i].data, server->lists[i].length,
                             i >= ZX_SSH_KEXINIT_REQUIRED_LISTS))
            return ZX_SSH_TRANSPORT_INVALID;
    }

    for (i = 0; i < ZX_SSH_KEXINIT_REQUIRED_LISTS; ++i) {
        unsigned long start = 0;
        unsigned long j;
        result.algorithms[i].data = 0;
        result.algorithms[i].length = 0;
        for (j = 0; j <= client->lists[i].length; ++j) {
            if (j == client->lists[i].length || client->lists[i].data[j] == ',') {
                unsigned long candidate_length = j - start;
                if (list_has_name(&server->lists[i],
                                  client->lists[i].data + start,
                                  candidate_length)) {
                    result.algorithms[i].data = client->lists[i].data + start;
                    result.algorithms[i].length = candidate_length;
                    break;
                }
                start = j + 1;
            }
        }
        if (!result.algorithms[i].data)
            return ZX_SSH_NEGOTIATION_NO_MATCH;
    }

    peer = peer_is_client ? client : server;
    result.discard_peer_guess = 0;
    if (peer->first_kex_packet_follows) {
        zx_ssh_name_list guess_kex = first_name(&peer->lists[0]);
        zx_ssh_name_list guess_host = first_name(&peer->lists[1]);
        if (!names_equal(guess_kex.data, guess_kex.length,
                         result.algorithms[0].data,
                         result.algorithms[0].length) ||
            !names_equal(guess_host.data, guess_host.length,
                         result.algorithms[1].data,
                         result.algorithms[1].length))
            result.discard_peer_guess = 1;
    }

    *selection = result;
    return 0;
}
