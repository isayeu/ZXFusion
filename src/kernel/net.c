#include "net.h"
#include "interrupts.h"

static void debug_write(const char *text) {
    while (*text) __asm__ __volatile__("outb %0, $0xe9" : : "a"(*text++));
}

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;

#define PCI_CONFIG_ADDRESS 0x0cf8
#define PCI_CONFIG_DATA 0x0cfc
#define E1000_VENDOR 0x8086
#define E1000_DEVICE 0x100e
#define TCP_RECEIVE_CAPACITY 1024u
#define TCP_CONNECTION_LIMIT 16u
#define TCP_CLOSE_RETRY_TICKS 100u
#define TCP_TIME_WAIT_TICKS 200u
#define TCP_IDLE_TIMEOUT_TICKS 60000u

enum {
    REG_CTRL = 0x0000, REG_STATUS = 0x0008,
    REG_IMC = 0x00d8, REG_RCTL = 0x0100, REG_TCTL = 0x0400,
    REG_TIPG = 0x0410, REG_RDBAL = 0x2800, REG_RDBAH = 0x2804,
    REG_RDLEN = 0x2808, REG_RDH = 0x2810, REG_RDT = 0x2818,
    REG_TDBAL = 0x3800, REG_TDBAH = 0x3804, REG_TDLEN = 0x3808,
    REG_TDH = 0x3810, REG_TDT = 0x3818, REG_RAL = 0x5400,
    REG_RAH = 0x5404
};

typedef struct __attribute__((packed, aligned(16))) {
    u64 address;
    u16 length;
    u16 checksum;
    u8 status;
    u8 errors;
    u16 special;
} e1000_rx_descriptor;

typedef struct __attribute__((packed, aligned(16))) {
    u64 address;
    u16 length;
    u8 checksum_offset;
    u8 command;
    u8 status;
    u8 checksum_start;
    u16 special;
} e1000_tx_descriptor;

static volatile u32 *registers;
static int ready;
static u8 mac_address[6];
static e1000_rx_descriptor rx_ring[8] __attribute__((aligned(16)));
static e1000_tx_descriptor tx_ring[8] __attribute__((aligned(16)));
static u8 rx_buffers[8][2048] __attribute__((aligned(16)));
static u8 tx_buffers[8][1518] __attribute__((aligned(16)));
static u32 rx_index;
static u32 tx_index;
static u16 ip_identification;
static const u8 guest_ip[4] = {10, 0, 2, 15};
static const u8 gateway_ip[4] = {10, 0, 2, 2};
static const u8 dns_server_ip[4] = {10, 0, 2, 3};
static u16 dns_next_id = 1;
static u16 dns_expected_id, dns_local_port;
static u8 dns_waiting, dns_complete, dns_result[4];
static u8 dns_question[255];
static u16 dns_question_length;
typedef struct {
    u8 state; /* closed, SYN, established, peer-FIN, local-FIN, closing, TIME_WAIT */
    u8 peer_mac[6];
    u8 peer_ip[4];
    u16 peer_port, local_port;
    u32 peer_sequence;
    u32 local_sequence;
    u32 send_window_sequence;
    u32 send_window_ack;
    u32 owner_pid;
    u64 last_synack_tick;
    u64 last_activity_tick;
    u64 last_data_tick;
    u16 receive_length, unacked_length;
    u16 peer_window;
    u8 synack_retries, data_retries, fin_retries, accepted, peer_closed;
    u8 send_window_valid, outbound;
    u8 local_close_requested, local_closed, fin_unacked;
    u64 last_fin_tick;
    u8 receive_buffer[TCP_RECEIVE_CAPACITY];
    u8 unacked_data[512];
    u32 handle;
} tcp_connection;
static tcp_connection status_tcp;
static tcp_connection tcp_connections[TCP_CONNECTION_LIMIT];
static u32 next_tcp_handle = 1;
#define TCP_LISTENER_LIMIT 8
typedef struct {
    u16 port;
    u32 owner_pid;
} tcp_listener;
static tcp_listener tcp_listeners[TCP_LISTENER_LIMIT];
static u16 tcp_next_ephemeral_port = 40000;
static tcp_connection *tcp_allocate_connection(void);

static u32 tcp_listener_owner_for_port(u16 port) {
    for (u32 i = 0; i < TCP_LISTENER_LIMIT; ++i)
        if (tcp_listeners[i].port == port) return tcp_listeners[i].owner_pid;
    return 0;
}

static int tcp_owner_has_listener_port(u32 owner_pid, u16 port) {
    for (u32 i = 0; i < TCP_LISTENER_LIMIT; ++i)
        if (tcp_listeners[i].owner_pid == owner_pid &&
            tcp_listeners[i].port == port) return 1;
    return 0;
}

static u16 tcp_owner_primary_listener(u32 owner_pid) {
    for (u32 i = 0; i < TCP_LISTENER_LIMIT; ++i)
        if (tcp_listeners[i].owner_pid == owner_pid) return tcp_listeners[i].port;
    return 0;
}

static void outl(u16 port, u32 value) {
    __asm__ __volatile__("outl %0, %1" : : "a"(value), "Nd"(port));
}

static u32 inl(u16 port) {
    u32 value;
    __asm__ __volatile__("inl %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static u32 pci_read(u8 bus, u8 slot, u8 function, u8 offset) {
    u32 address = 0x80000000u | ((u32)bus << 16) | ((u32)slot << 11) |
                  ((u32)function << 8) | (offset & 0xfcu);
    outl(PCI_CONFIG_ADDRESS, address);
    return inl(PCI_CONFIG_DATA);
}

static void pci_write(u8 bus, u8 slot, u8 function, u8 offset, u32 value) {
    u32 address = 0x80000000u | ((u32)bus << 16) | ((u32)slot << 11) |
                  ((u32)function << 8) | (offset & 0xfcu);
    outl(PCI_CONFIG_ADDRESS, address);
    outl(PCI_CONFIG_DATA, value);
}

static u32 mmio_read(u32 offset) { return registers[offset / 4]; }
static void mmio_write(u32 offset, u32 value) { registers[offset / 4] = value; }

static void bytes_copy(u8 *destination, const u8 *source, u32 length) {
    for (u32 i = 0; i < length; ++i) destination[i] = source[i];
}

static void bytes_zero(u8 *destination, u32 length) {
    for (u32 i = 0; i < length; ++i) destination[i] = 0;
}

static int bytes_equal(const u8 *left, const u8 *right, u32 length) {
    for (u32 i = 0; i < length; ++i) if (left[i] != right[i]) return 0;
    return 1;
}

static u16 read_be16(const u8 *bytes) { return (u16)(((u16)bytes[0] << 8) | bytes[1]); }
static void write_be16(u8 *bytes, u16 value) {
    bytes[0] = (u8)(value >> 8);
    bytes[1] = (u8)value;
}

static u16 checksum(const u8 *bytes, u32 length) {
    u32 sum = 0;
    for (u32 i = 0; i + 1 < length; i += 2)
        sum += ((u32)bytes[i] << 8) | bytes[i + 1];
    if (length & 1u) sum += (u32)bytes[length - 1] << 8;
    while (sum >> 16) sum = (sum & 0xffffu) + (sum >> 16);
    return (u16)~sum;
}

static u16 tcp_checksum(const u8 source[4], const u8 destination[4],
                        const u8 *segment, u16 length) {
    u32 sum = 0;
    for (u32 i = 0; i < 4; i += 2) {
        sum += ((u32)source[i] << 8) | source[i + 1];
        sum += ((u32)destination[i] << 8) | destination[i + 1];
    }
    sum += 6u + length;
    for (u32 i = 0; i + 1 < length; i += 2)
        sum += ((u32)segment[i] << 8) | segment[i + 1];
    if (length & 1u) sum += (u32)segment[length - 1] << 8;
    while (sum >> 16) sum = (sum & 0xffffu) + (sum >> 16);
    return (u16)~sum;
}

static u16 udp_checksum(const u8 source[4], const u8 destination[4],
                        const u8 *datagram, u16 length) {
    u32 sum = 0;
    for (u32 i = 0; i < 4; i += 2) {
        sum += ((u32)source[i] << 8) | source[i + 1];
        sum += ((u32)destination[i] << 8) | destination[i + 1];
    }
    sum += 17u + length;
    for (u32 i = 0; i + 1 < length; i += 2)
        sum += ((u32)datagram[i] << 8) | datagram[i + 1];
    if (length & 1u) sum += (u32)datagram[length - 1] << 8;
    while (sum >> 16) sum = (sum & 0xffffu) + (sum >> 16);
    return (u16)~sum;
}

static u64 dns_entropy(void) {
    u32 eax = 1, ebx, ecx = 0, edx;
    __asm__ __volatile__("cpuid" : "+a"(eax), "=b"(ebx), "+c"(ecx), "=d"(edx));
    (void)ebx;
    (void)edx;
    if (ecx & (1u << 30)) {
        u64 value;
        u8 available;
        for (u32 attempt = 0; attempt < 8; ++attempt) {
            __asm__ __volatile__("rdrand %0; setc %1"
                : "=&r"(value), "=qm"(available) : : "cc");
            if (available) return value;
        }
    }
    u32 low, high;
    __asm__ __volatile__("rdtsc" : "=a"(low), "=d"(high));
    return ((u64)high << 32) | low;
}

static int send_frame(const u8 *frame, u16 length);
static int send_status_tcp(const u8 *peer_mac, const u8 peer_ip[4],
                           u16 local_port, u16 peer_port, u32 sequence,
                           u32 acknowledgment, u8 flags, const u8 *payload,
                           u16 payload_length);

static tcp_connection *tcp_find_handle(u32 owner_pid, u32 handle) {
    if (!owner_pid || !handle) return 0;
    for (u32 i = 0; i < TCP_CONNECTION_LIMIT; ++i)
        if (tcp_connections[i].state != 0 && tcp_connections[i].owner_pid == owner_pid &&
            tcp_connections[i].handle == handle) return &tcp_connections[i];
    return 0;
}

static tcp_connection *tcp_first_accepted(u32 owner_pid) {
    for (u32 i = 0; i < TCP_CONNECTION_LIMIT; ++i)
        if (tcp_connections[i].state != 0 && tcp_connections[i].owner_pid == owner_pid &&
            tcp_connections[i].accepted) return &tcp_connections[i];
    return 0;
}

static tcp_connection *tcp_find_peer(u16 local_port, u16 peer_port,
                                     const u8 peer_ip[4]) {
    for (u32 i = 0; i < TCP_CONNECTION_LIMIT; ++i) {
        tcp_connection *connection = &tcp_connections[i];
        if (connection->state && connection->local_port == local_port &&
            connection->peer_port == peer_port &&
            bytes_equal(connection->peer_ip, peer_ip, 4)) return connection;
    }
    return 0;
}

static u16 tcp_receive_window(u16 local_port, u16 peer_port,
                              const u8 peer_ip[4]) {
    tcp_connection *connection = tcp_find_peer(local_port, peer_port, peer_ip);
    if (connection && connection->outbound)
        return (u16)(TCP_RECEIVE_CAPACITY - connection->receive_length);
    if (!tcp_listener_owner_for_port(local_port))
        return TCP_RECEIVE_CAPACITY;
    u16 queued = connection ? connection->receive_length : 0;
    return (u16)(TCP_RECEIVE_CAPACITY - queued);
}

static void tcp_ack_peer(tcp_connection *connection) {
    if (!connection || connection->state < 2 || connection->state > 6) return;
    (void)send_status_tcp(connection->peer_mac, connection->peer_ip,
                          connection->local_port, connection->peer_port,
                          connection->local_sequence, connection->peer_sequence,
                          0x10, 0, 0);
}

static void handle_arp_request(const u8 *frame, u16 length) {
    if (length < 42 || read_be16(frame + 12) != 0x0806 ||
        read_be16(frame + 14) != 1 || read_be16(frame + 16) != 0x0800 ||
        frame[18] != 6 || frame[19] != 4 || read_be16(frame + 20) != 1 ||
        frame[38] != guest_ip[0] || frame[39] != guest_ip[1] ||
        frame[40] != guest_ip[2] || frame[41] != guest_ip[3]) return;

    u8 reply[42] = {0};
    bytes_copy(reply, frame + 6, 6);
    bytes_copy(reply + 6, mac_address, 6);
    write_be16(reply + 12, 0x0806);
    write_be16(reply + 14, 1);
    write_be16(reply + 16, 0x0800);
    reply[18] = 6;
    reply[19] = 4;
    write_be16(reply + 20, 2);
    bytes_copy(reply + 22, mac_address, 6);
    bytes_copy(reply + 28, guest_ip, 4);
    bytes_copy(reply + 32, frame + 22, 6);
    bytes_copy(reply + 38, frame + 28, 4);
    if (send_frame(reply, sizeof(reply)))
        debug_write("ZX Fusion: ARP request answered\r\n");
}

static void handle_status_tcp(const u8 *frame, u16 frame_length);
static void handle_status_datagram(const u8 *frame, u16 frame_length);
static void handle_dns_response(const u8 *frame, u16 frame_length);

static int send_frame(const u8 *frame, u16 length) {
    if (!ready || length > sizeof(tx_buffers[0])) return 0;
    e1000_tx_descriptor *descriptor = &tx_ring[tx_index];
    for (unsigned int wait = 0; (descriptor->status & 1u) == 0; ++wait) {
        if (wait >= 2000000) return 0;
        __asm__ __volatile__("pause");
    }
    bytes_copy(tx_buffers[tx_index], frame, length);
    descriptor->address = (u64)tx_buffers[tx_index];
    descriptor->length = length;
    descriptor->checksum_offset = 0;
    descriptor->checksum_start = 0;
    descriptor->special = 0;
    descriptor->command = 0x0b; /* EOP | IFCS | RS */
    descriptor->status = 0;
    u32 submitted = tx_index;
    tx_index = (tx_index + 1) & 7u;
    __asm__ __volatile__("sfence" : : : "memory");
    mmio_write(REG_TDT, tx_index);
    for (unsigned int wait = 0; (descriptor->status & 1u) == 0; ++wait) {
        if (wait >= 2000000) return 0;
        __asm__ __volatile__("pause");
    }
    (void)submitted;
    return 1;
}

static int receive_frame_now(u8 *frame, u16 *length) {
    e1000_rx_descriptor *descriptor = &rx_ring[rx_index];
    if ((descriptor->status & 1u) == 0) return 0;
    u16 received = descriptor->length;
    int valid = received <= sizeof(rx_buffers[0]);
    if (valid) {
        bytes_copy(frame, rx_buffers[rx_index], received);
        *length = received;
    }
    descriptor->status = 0;
    mmio_write(REG_RDT, rx_index);
    rx_index = (rx_index + 1) & 7u;
    return valid;
}

static int receive_frame(u8 *frame, u16 *length, u64 timeout_ticks) {
    u64 deadline = timer_ticks() + timeout_ticks;
    while (timer_ticks() <= deadline) {
        if (receive_frame_now(frame, length)) return 1;
        __asm__ __volatile__("pause");
    }
    return 0;
}

static int find_e1000(u8 *found_bus, u8 *found_slot, u8 *found_function) {
    for (u16 bus = 0; bus < 256; ++bus) {
        for (u8 slot = 0; slot < 32; ++slot) {
            u32 id = pci_read((u8)bus, slot, 0, 0x00);
            if ((id & 0xffffu) == 0xffffu) continue;
            u8 functions = (pci_read((u8)bus, slot, 0, 0x0c) & 0x00800000u) ? 8 : 1;
            for (u8 function = 0; function < functions; ++function) {
                id = pci_read((u8)bus, slot, function, 0x00);
                if ((id & 0xffffu) == E1000_VENDOR && (id >> 16) == E1000_DEVICE) {
                    *found_bus = (u8)bus;
                    *found_slot = slot;
                    *found_function = function;
                    return 1;
                }
            }
        }
    }
    return 0;
}

int net_init(void) {
    ready = 0;
    u8 bus, slot, function;
    if (!find_e1000(&bus, &slot, &function)) {
        debug_write("ZX Fusion: PCI scan found no 8086:100e device\r\n");
        return 0;
    }

    u32 bar = pci_read(bus, slot, function, 0x10);
    if ((bar & 1u) != 0 || (bar & 6u) == 4u) {
        debug_write("ZX Fusion: E1000 BAR0 is unsupported\r\n");
        return 0;
    }
    u64 mmio_base = (u64)(bar & ~0x0fu);
    if (mmio_base == 0 || mmio_base >= (512ULL * 1024 * 1024 * 1024)) {
        debug_write("ZX Fusion: E1000 BAR0 address is invalid\r\n");
        return 0;
    }

    u32 command = pci_read(bus, slot, function, 0x04);
    pci_write(bus, slot, function, 0x04, command | 0x00000006u);
    registers = (volatile u32 *)mmio_base;
    mmio_write(REG_IMC, 0xffffffffu);
    mmio_write(REG_CTRL, mmio_read(REG_CTRL) | (1u << 26));
    for (volatile unsigned int wait = 0; wait < 1000000; ++wait) {
        if ((mmio_read(REG_CTRL) & (1u << 26)) == 0) break;
    }
    if ((mmio_read(REG_CTRL) & (1u << 26)) != 0) {
        debug_write("ZX Fusion: E1000 reset timed out\r\n");
        return 0;
    }

    /* QEMU's 82540EM initializes the factory MAC in Receive Address registers. */
    u32 low_mac = mmio_read(REG_RAL);
    u32 high_mac = mmio_read(REG_RAH);
    for (u32 i = 0; i < 4; ++i) mac_address[i] = (u8)(low_mac >> (i * 8));
    mac_address[4] = (u8)high_mac;
    mac_address[5] = (u8)(high_mac >> 8);
    mmio_write(REG_RAL, (u32)mac_address[0] | ((u32)mac_address[1] << 8) |
                         ((u32)mac_address[2] << 16) | ((u32)mac_address[3] << 24));
    mmio_write(REG_RAH, (u32)mac_address[4] | ((u32)mac_address[5] << 8) | (1u << 31));

    for (u32 i = 0; i < 8; ++i) {
        rx_ring[i].address = (u64)rx_buffers[i];
        rx_ring[i].status = 0;
        tx_ring[i].status = 1;
    }
    rx_index = 0;
    tx_index = 0;
    ip_identification = 1;
    mmio_write(REG_RCTL, 0);
    mmio_write(REG_TCTL, 0);
    mmio_write(REG_RDBAL, (u32)(u64)rx_ring);
    mmio_write(REG_RDBAH, (u32)((u64)rx_ring >> 32));
    mmio_write(REG_RDLEN, sizeof(rx_ring));
    mmio_write(REG_RDH, 0);
    mmio_write(REG_RDT, 7);
    mmio_write(REG_TDBAL, (u32)(u64)tx_ring);
    mmio_write(REG_TDBAH, (u32)((u64)tx_ring >> 32));
    mmio_write(REG_TDLEN, sizeof(tx_ring));
    mmio_write(REG_TDH, 0);
    mmio_write(REG_TDT, 0);
    mmio_write(REG_TIPG, 0x0060200au);
    mmio_write(REG_TCTL, (1u << 1) | (1u << 3) | (0x10u << 4) | (0x40u << 12));
    mmio_write(REG_RCTL, (1u << 1) | (1u << 15) | (1u << 26));
    ready = 1;
    return 1;
}

int net_is_ready(void) { return ready; }

void net_get_mac(u8 mac[6]) {
    if (mac == 0) return;
    for (u32 i = 0; i < 6; ++i) mac[i] = mac_address[i];
}

static int resolve_arp(const u8 target_ip[4], u8 target_mac[6]) {
    u8 request[42] = {0};
    for (u32 i = 0; i < 6; ++i) request[i] = 0xff;
    bytes_copy(request + 6, mac_address, 6);
    request[12] = 0x08; request[13] = 0x06;
    request[14] = 0; request[15] = 1;
    request[16] = 0x08; request[17] = 0;
    request[18] = 6; request[19] = 4;
    request[20] = 0; request[21] = 1;
    bytes_copy(request + 22, mac_address, 6);
    bytes_copy(request + 28, guest_ip, 4);
    bytes_copy(request + 38, target_ip, 4);
    if (!send_frame(request, sizeof(request))) return 0;

    u8 incoming[2048];
    u16 length;
    u64 deadline = timer_ticks() + 200;
    while (timer_ticks() <= deadline) {
        if (!receive_frame(incoming, &length, 1)) continue;
        /* ARP resolution is synchronous, but must not discard traffic for
           already-open SSH or application TCP connections while waiting. */
        handle_arp_request(incoming, length);
        handle_status_datagram(incoming, length);
        handle_dns_response(incoming, length);
        handle_status_tcp(incoming, length);
        if (length < 42 || read_be16(incoming + 12) != 0x0806 ||
            read_be16(incoming + 20) != 2) continue;
        if (incoming[28] != target_ip[0] || incoming[29] != target_ip[1] ||
            incoming[30] != target_ip[2] || incoming[31] != target_ip[3] ||
            incoming[38] != guest_ip[0] || incoming[39] != guest_ip[1] ||
            incoming[40] != guest_ip[2] || incoming[41] != guest_ip[3]) continue;
        bytes_copy(target_mac, incoming + 22, 6);
        return 1;
    }
    return 0;
}

int net_ping(const u8 address[4], u64 *elapsed_ticks) {
    if (!ready || address == 0) return 0;
    u8 next_hop[4];
    if (address[0] == 10 && address[1] == 0 && address[2] == 2)
        bytes_copy(next_hop, address, 4);
    else
        bytes_copy(next_hop, gateway_ip, 4);
    u8 destination_mac[6];
    if (!resolve_arp(next_hop, destination_mac)) return 0;

    u8 request[66] = {0};
    bytes_copy(request, destination_mac, 6);
    bytes_copy(request + 6, mac_address, 6);
    request[12] = 0x08; request[13] = 0x00;
    u8 *ip = request + 14;
    ip[0] = 0x45;
    write_be16(ip + 2, 52);
    ip[8] = 64;
    ip[9] = 1; /* ICMP */
    bytes_copy(ip + 12, guest_ip, 4);
    bytes_copy(ip + 16, address, 4);
    write_be16(ip + 10, checksum(ip, 20));
    u8 *icmp = ip + 20;
    icmp[0] = 8;
    write_be16(icmp + 4, 0x5a58);
    write_be16(icmp + 6, 1);
    for (u32 i = 8; i < 32; ++i) icmp[i] = (u8)i;
    write_be16(icmp + 2, checksum(icmp, 32));

    u64 started = timer_ticks();
    if (!send_frame(request, sizeof(request))) return 0;
    u8 incoming[2048];
    u16 length;
    u64 deadline = started + 200;
    while (timer_ticks() <= deadline) {
        if (!receive_frame(incoming, &length, 1)) continue;
        if (length < 66 || read_be16(incoming + 12) != 0x0800) continue;
        u8 *reply_ip = incoming + 14;
        u32 header_length = (reply_ip[0] & 15u) * 4u;
        if (header_length < 20 || 14 + header_length + 8 > length ||
            reply_ip[9] != 1 || reply_ip[12] != address[0] ||
            reply_ip[13] != address[1] || reply_ip[14] != address[2] ||
            reply_ip[15] != address[3]) continue;
        u8 *reply_icmp = reply_ip + header_length;
        if (reply_icmp[0] != 0 || read_be16(reply_icmp + 4) != 0x5a58 ||
            read_be16(reply_icmp + 6) != 1) continue;
        if (elapsed_ticks) *elapsed_ticks = timer_ticks() - started;
        return 1;
    }
    return 0;
}

static u32 make_status_payload(u8 *payload) {
    static const char prefix[] = "ZXFUSION/1 READY IP=10.0.2.15 UPTIME_TICKS=";
    u32 length = sizeof(prefix) - 1;
    for (u32 i = 0; i < length; ++i) payload[i] = (u8)prefix[i];
    u64 ticks = timer_ticks();
    u8 reverse[20];
    u32 digits = 0;
    do {
        reverse[digits++] = (u8)('0' + ticks % 10);
        ticks /= 10;
    } while (ticks && digits < sizeof(reverse));
    while (digits) payload[length++] = reverse[--digits];
    payload[length++] = '\n';
    return length;
}

static int send_status_tcp(const u8 *peer_mac, const u8 peer_ip[4],
                          u16 local_port, u16 peer_port, u32 sequence, u32 acknowledgment,
                          u8 flags, const u8 *payload, u16 payload_length) {
    u8 frame[14 + 20 + 20 + 512];
    if (payload_length > 512) return 0;
    bytes_zero(frame, sizeof(frame));
    bytes_copy(frame, peer_mac, 6);
    bytes_copy(frame + 6, mac_address, 6);
    write_be16(frame + 12, 0x0800);
    u8 *ip = frame + 14;
    ip[0] = 0x45;
    write_be16(ip + 2, (u16)(20 + 20 + payload_length));
    write_be16(ip + 4, ip_identification++);
    ip[8] = 64;
    ip[9] = 6;
    bytes_copy(ip + 12, guest_ip, 4);
    bytes_copy(ip + 16, peer_ip, 4);
    write_be16(ip + 10, checksum(ip, 20));
    u8 *tcp = ip + 20;
    write_be16(tcp, local_port);
    write_be16(tcp + 2, peer_port);
    tcp[4] = (u8)(sequence >> 24);
    tcp[5] = (u8)(sequence >> 16);
    tcp[6] = (u8)(sequence >> 8);
    tcp[7] = (u8)sequence;
    tcp[8] = (u8)(acknowledgment >> 24);
    tcp[9] = (u8)(acknowledgment >> 16);
    tcp[10] = (u8)(acknowledgment >> 8);
    tcp[11] = (u8)acknowledgment;
    tcp[12] = 0x50;
    tcp[13] = flags;
    write_be16(tcp + 14, tcp_receive_window(local_port, peer_port, peer_ip));
    if (payload_length) bytes_copy(tcp + 20, payload, payload_length);
    write_be16(tcp + 16, tcp_checksum(guest_ip, peer_ip, tcp,
                                      (u16)(20 + payload_length)));
    return send_frame(frame, (u16)(14 + 20 + 20 + payload_length));
}

static void tcp_sync_close_state(tcp_connection *connection) {
    if (!connection || connection->state < 2) return;
    if (connection->local_closed && connection->peer_closed)
        connection->state = connection->fin_unacked ? 5 : 6;
    else if (connection->local_closed)
        connection->state = 4;
    else if (connection->peer_closed)
        connection->state = 3;
    else
        connection->state = 2;
}

static void tcp_try_send_fin(tcp_connection *connection, u64 now) {
    if (!connection || !connection->local_close_requested || connection->local_closed ||
        connection->unacked_length || connection->state < 2 || connection->state > 3)
        return;
    if (send_status_tcp(connection->peer_mac, connection->peer_ip,
                        connection->local_port, connection->peer_port,
                        connection->local_sequence, connection->peer_sequence,
                        0x11, 0, 0)) {
        ++connection->local_sequence;
        connection->local_closed = 1;
        connection->fin_unacked = 1;
        connection->fin_retries = 0;
        connection->last_fin_tick = now;
        connection->last_activity_tick = now;
        tcp_sync_close_state(connection);
    }
}

int net_tcp_listen(unsigned short port, unsigned int owner_pid) {
    if (!ready || !port || !owner_pid || port == 2307) return 0;
    for (u32 i = 0; i < TCP_LISTENER_LIMIT; ++i) {
        if (tcp_listeners[i].port == port)
            return tcp_listeners[i].owner_pid == owner_pid;
    }
    for (u32 i = 0; i < TCP_LISTENER_LIMIT; ++i) {
        if (!tcp_listeners[i].port) {
            tcp_listeners[i].port = port;
            tcp_listeners[i].owner_pid = owner_pid;
            return 1;
        }
    }
    return 0;
}

int net_tcp_listen_dynamic(unsigned int owner_pid, unsigned short *assigned_port) {
    if (!ready || !owner_pid || !assigned_port) return 0;
    /* Keep dynamic forwards in a predictable range outside the ephemeral
       client source-port pool. Existing accepted connections may share a
       local port with a listener; listener registrations define conflicts. */
    for (u32 attempt = 0; attempt < 10000; ++attempt) {
        u16 port = (u16)(30000 + attempt);
        if (tcp_listener_owner_for_port(port)) continue;
        if (!net_tcp_listen(port, owner_pid)) continue;
        *assigned_port = port;
        return 1;
    }
    return 0;
}

int net_tcp_unlisten(unsigned short port, unsigned int owner_pid) {
    if (!port || !owner_pid) return 0;
    for (u32 i = 0; i < TCP_LISTENER_LIMIT; ++i) {
        if (tcp_listeners[i].port != port ||
            tcp_listeners[i].owner_pid != owner_pid) continue;
        tcp_listeners[i].port = 0;
        tcp_listeners[i].owner_pid = 0;
        for (u32 j = 0; j < TCP_CONNECTION_LIMIT; ++j) {
            tcp_connection *connection = &tcp_connections[j];
            if (connection->owner_pid != owner_pid || connection->outbound ||
                connection->accepted || connection->local_port != port) continue;
            if (connection->state >= 1 && connection->state <= 6)
                (void)send_status_tcp(connection->peer_mac, connection->peer_ip,
                    connection->local_port, connection->peer_port,
                    connection->local_sequence, connection->peer_sequence,
                    0x14, 0, 0);
            bytes_zero((u8 *)connection, sizeof(*connection));
        }
        return 1;
    }
    return 0;
}

int net_tcp_connect(const unsigned char address[4], unsigned short port,
                    unsigned int owner_pid) {
    if (!ready || !address || !port || !owner_pid) return -1;
    u8 next_hop[4], peer_mac[6];
    if (address[0] == 10 && address[1] == 0 && address[2] == 2)
        bytes_copy(next_hop, address, 4);
    else
        bytes_copy(next_hop, gateway_ip, 4);
    if (!resolve_arp(next_hop, peer_mac)) {
        debug_write("ZX Fusion: TCP connect ARP resolution failed\r\n");
        return -1;
    }

    tcp_connection *connection = tcp_allocate_connection();
    if (!connection) return -1;
    u16 local_port = tcp_next_ephemeral_port++;
    if (tcp_next_ephemeral_port < 40000 || tcp_next_ephemeral_port == 2307 ||
        tcp_listener_owner_for_port(tcp_next_ephemeral_port))
        tcp_next_ephemeral_port = 40000;
    for (u32 attempt = 0; attempt < 30000; ++attempt) {
        if (local_port != 2307 && !tcp_listener_owner_for_port(local_port) &&
            !tcp_find_peer(local_port, port, address)) break;
        local_port = tcp_next_ephemeral_port++;
        if (tcp_next_ephemeral_port < 40000) tcp_next_ephemeral_port = 40000;
    }
    if (local_port == 2307 || tcp_listener_owner_for_port(local_port) ||
        tcp_find_peer(local_port, port, address)) {
        bytes_zero((u8 *)connection, sizeof(*connection));
        return -1;
    }
    connection->state = 7; /* active open: SYN_SENT */
    connection->outbound = 1;
    connection->owner_pid = owner_pid;
    connection->accepted = 1;
    bytes_copy(connection->peer_mac, peer_mac, 6);
    bytes_copy(connection->peer_ip, address, 4);
    connection->peer_port = port;
    connection->local_port = local_port;
    connection->local_sequence = (u32)timer_ticks() ^
        ((u32)port << 16) ^ connection->handle ^ 0x5a465553u;
    connection->last_activity_tick = timer_ticks();
    if (!send_status_tcp(connection->peer_mac, connection->peer_ip,
                         connection->local_port, connection->peer_port,
                         connection->local_sequence, 0, 0x02, 0, 0)) {
        bytes_zero((u8 *)connection, sizeof(*connection));
        debug_write("ZX Fusion: TCP connect SYN transmit failed\r\n");
        return -1;
    }
    connection->last_synack_tick = timer_ticks();
    u64 deadline = timer_ticks() + 500;
    while (timer_ticks() <= deadline && connection->state == 7) {
        net_poll();
        __asm__ __volatile__("pause");
    }
    if (connection->state == 2) return (int)connection->handle;
    debug_write("ZX Fusion: TCP connect timed out or rejected\r\n");
    if (connection->state == 7) {
        (void)send_status_tcp(connection->peer_mac, connection->peer_ip,
                              connection->local_port, connection->peer_port,
                              connection->local_sequence, 0, 0x14, 0, 0);
    }
    bytes_zero((u8 *)connection, sizeof(*connection));
    return -1;
}

void net_tcp_close_owner(unsigned int owner_pid) {
    if (!owner_pid) return;
    for (u32 i = 0; i < TCP_CONNECTION_LIMIT; ++i) {
        tcp_connection *connection = &tcp_connections[i];
        if (connection->owner_pid != owner_pid) continue;
        if ((connection->state >= 2 && connection->state <= 6) ||
            connection->state == 7)
            (void)send_status_tcp(connection->peer_mac, connection->peer_ip,
                                  connection->local_port, connection->peer_port,
                                  connection->local_sequence, connection->peer_sequence,
                                  0x14, 0, 0); /* RST|ACK: owning app has exited */
        bytes_zero((u8 *)connection, sizeof(*connection));
    }
    for (u32 i = 0; i < TCP_LISTENER_LIMIT; ++i)
        if (tcp_listeners[i].owner_pid == owner_pid) {
            tcp_listeners[i].port = 0;
            tcp_listeners[i].owner_pid = 0;
        }
}

int net_tcp_accept(unsigned int owner_pid) {
    u16 primary_port = tcp_owner_primary_listener(owner_pid);
    if (!primary_port) return -1;
    for (u32 i = 0; i < TCP_CONNECTION_LIMIT; ++i) {
        tcp_connection *connection = &tcp_connections[i];
        if ((connection->state == 2 || connection->state == 3) &&
            connection->owner_pid == owner_pid && !connection->accepted &&
            connection->local_port == primary_port) {
            connection->accepted = 1;
            return 1;
        }
    }
    return 0;
}

int net_tcp_accept_connection(unsigned int owner_pid) {
    u16 primary_port = tcp_owner_primary_listener(owner_pid);
    if (!primary_port) return -1;
    for (u32 i = 0; i < TCP_CONNECTION_LIMIT; ++i) {
        tcp_connection *connection = &tcp_connections[i];
        if ((connection->state == 2 || connection->state == 3) &&
            connection->owner_pid == owner_pid && !connection->accepted &&
            connection->local_port == primary_port) {
            connection->accepted = 1;
            return (int)connection->handle;
        }
    }
    return 0;
}

int net_tcp_accept_connection_on(unsigned short port, unsigned int owner_pid) {
    if (!port || !tcp_owner_has_listener_port(owner_pid, port)) {
        return -1;
    }
    for (u32 i = 0; i < TCP_CONNECTION_LIMIT; ++i) {
        tcp_connection *connection = &tcp_connections[i];
        if ((connection->state == 2 || connection->state == 3) &&
            connection->owner_pid == owner_pid && !connection->accepted &&
            connection->local_port == port) {
            connection->accepted = 1;
            return (int)connection->handle;
        }
    }
    return 0;
}

int net_tcp_receive_handle(unsigned int owner_pid, unsigned int handle,
                           unsigned char *buffer, unsigned int capacity) {
    tcp_connection *connection = tcp_find_handle(owner_pid, handle);
    if (!connection || !buffer || !capacity || !connection->accepted) return -1;
    if (!connection->receive_length &&
        (connection->peer_closed || connection->state == 0)) return -2;
    unsigned int length = connection->receive_length;
    if (length > capacity) length = capacity;
    for (unsigned int i = 0; i < length; ++i) buffer[i] = connection->receive_buffer[i];
    for (unsigned int i = length; i < connection->receive_length; ++i)
        connection->receive_buffer[i - length] = connection->receive_buffer[i];
    connection->receive_length = (u16)(connection->receive_length - length);
    if (length) tcp_ack_peer(connection); /* advertise the receive space just released */
    return (int)length;
}

int net_tcp_send_handle(unsigned int owner_pid, unsigned int handle,
                        const unsigned char *buffer, unsigned int length) {
    tcp_connection *connection = tcp_find_handle(owner_pid, handle);
    if (!connection || !buffer || !length || length > 512 ||
        !connection->accepted || (connection->state != 2 && connection->state != 3) ||
        connection->local_close_requested) {
        debug_write("ZX Fusion: TCP send rejected invalid handle/state\r\n");
        return -1;
    }
    /* A peer FIN closes only its transmit half. The local side may still have
       queued response data to send before closing its own half. */
    if (connection->unacked_length) return 0;
    if (!connection->peer_window) return 0;
    if (length > connection->peer_window) length = connection->peer_window;
    for (unsigned int i = 0; i < length; ++i) connection->unacked_data[i] = buffer[i];
    if (!send_status_tcp(connection->peer_mac, connection->peer_ip,
                         connection->local_port, connection->peer_port,
                         connection->local_sequence, connection->peer_sequence,
                         0x18, connection->unacked_data, (u16)length)) return -1;
    connection->unacked_length = (u16)length;
    connection->peer_window = (u16)(connection->peer_window - length);
    connection->local_sequence += length;
    connection->data_retries = 0;
    connection->last_data_tick = timer_ticks();
    return (int)length;
}

void net_tcp_close_handle(unsigned int owner_pid, unsigned int handle) {
    tcp_connection *connection = tcp_find_handle(owner_pid, handle);
    if (!connection) return;
    if (connection->state == 6) {
        bytes_zero((u8 *)connection, sizeof(*connection));
        return;
    }
    if (connection->state < 2 || connection->state > 5) return;
    connection->local_close_requested = 1;
    tcp_try_send_fin(connection, timer_ticks());
}

int net_tcp_receive(unsigned int owner_pid, unsigned char *buffer, unsigned int capacity) {
    tcp_connection *connection = tcp_first_accepted(owner_pid);
    return connection ? net_tcp_receive_handle(owner_pid, connection->handle,
                                               buffer, capacity) : -1;
}

int net_tcp_send(unsigned int owner_pid, const unsigned char *buffer, unsigned int length) {
    tcp_connection *connection = tcp_first_accepted(owner_pid);
    return connection ? net_tcp_send_handle(owner_pid, connection->handle,
                                            buffer, length) : -1;
}

void net_tcp_close(unsigned int owner_pid) {
    tcp_connection *connection = tcp_first_accepted(owner_pid);
    if (connection) net_tcp_close_handle(owner_pid, connection->handle);
}

static u32 read_be32(const u8 *bytes) {
    return ((u32)bytes[0] << 24) | ((u32)bytes[1] << 16) |
           ((u32)bytes[2] << 8) | bytes[3];
}

/* TCP sequence numbers use serial arithmetic; these comparisons remain valid
   across wrap as long as a live window is smaller than 2^31 bytes. */
static int tcp_sequence_after(u32 left, u32 right) {
    return left != right && (u32)(left - right) < 0x80000000u;
}

static int tcp_sequence_at_or_after(u32 left, u32 right) {
    return left == right || tcp_sequence_after(left, right);
}

static tcp_connection *tcp_allocate_connection(void) {
    for (u32 i = 0; i < TCP_CONNECTION_LIMIT; ++i) {
        tcp_connection *connection = &tcp_connections[i];
        if (connection->state == 0 && connection->owner_pid == 0) {
            bytes_zero((u8 *)connection, sizeof(*connection));
            connection->handle = next_tcp_handle++;
            if (next_tcp_handle == 0) next_tcp_handle = 1;
            return connection;
        }
    }
    return 0;
}

static void handle_status_tcp(const u8 *frame, u16 frame_length) {
    if (frame_length < 14 + 20 + 20 || read_be16(frame + 12) != 0x0800) return;
    const u8 *ip = frame + 14;
    u32 ip_header_length = (ip[0] & 15u) * 4u;
    u16 ip_length = read_be16(ip + 2);
    if ((ip[0] >> 4) != 4 || ip_header_length < 20 ||
        ip_length < ip_header_length + 20 || 14u + ip_length > frame_length ||
        ip[9] != 6 || ip[16] != guest_ip[0] || ip[17] != guest_ip[1] ||
        ip[18] != guest_ip[2] || ip[19] != guest_ip[3] ||
        (read_be16(ip + 6) & 0x3fffu) != 0 ||
        checksum(ip, ip_header_length) != 0) return;
    const u8 *tcp = ip + ip_header_length;
    u32 tcp_header_length = (tcp[12] >> 4) * 4u;
    u16 tcp_length = (u16)(ip_length - ip_header_length);
    u16 local_port = read_be16(tcp + 2);
    u16 peer_port = read_be16(tcp);
    if (tcp_header_length < 20 || tcp_header_length > tcp_length ||
        (local_port != 2307 && !tcp_listener_owner_for_port(local_port) &&
         !tcp_find_peer(local_port, peer_port, ip + 12)) ||
        tcp_checksum(ip + 12, ip + 16, tcp, tcp_length) != 0) return;
    u32 sequence = read_be32(tcp + 4);
    u32 acknowledgment = read_be32(tcp + 8);
    u8 flags = tcp[13];
    const u8 *payload = tcp + tcp_header_length;
    u16 payload_length = (u16)(tcp_length - tcp_header_length);

    tcp_connection *connection = local_port == 2307 ? &status_tcp :
        tcp_find_peer(local_port, peer_port, ip + 12);
    if ((flags & 0x12u) == 0x02u) { /* SYN without ACK */
        int retransmitted = connection && connection->state == 1 &&
                            connection->peer_sequence == sequence + 1;
        if (retransmitted) {
            (void)send_status_tcp(connection->peer_mac, connection->peer_ip,
                                  connection->local_port, connection->peer_port,
                                  connection->local_sequence,
                                  connection->peer_sequence, 0x12, 0, 0);
            connection->last_synack_tick = timer_ticks();
            return;
        }
        if (connection && (connection->state != 0 || connection->owner_pid != 0)) return;
        if (local_port == 2307) {
            connection = &status_tcp;
            if (connection->state != 0) return;
            bytes_zero((u8 *)connection, sizeof(*connection));
        } else {
            connection = tcp_allocate_connection();
            if (!connection) return; /* refuse excess clients without disturbing active ones */
            connection->owner_pid = tcp_listener_owner_for_port(local_port);
            connection->local_port = local_port;
        }
        connection->state = 1;
        bytes_copy(connection->peer_mac, frame + 6, 6);
        bytes_copy(connection->peer_ip, ip + 12, 4);
        connection->peer_port = peer_port;
        connection->local_port = local_port;
        connection->peer_sequence = sequence + 1;
        connection->local_sequence = (u32)timer_ticks() ^ ((u32)peer_port << 16) ^
                                     (connection->handle ? connection->handle : 0x5a465553u);
        connection->synack_retries = 0;
        connection->last_activity_tick = timer_ticks();
        if (send_status_tcp(connection->peer_mac, connection->peer_ip,
                            connection->local_port, connection->peer_port,
                            connection->local_sequence,
                            connection->peer_sequence, 0x12, 0, 0))
            connection->last_synack_tick = timer_ticks(); /* SYN|ACK */
        return;
    }
    if (!connection || !connection->state || connection->peer_port != peer_port ||
        connection->local_port != local_port ||
        !bytes_equal(connection->peer_ip, ip + 12, 4)) return;
    if (flags & 0x04u) { /* RST */
        bytes_zero((u8 *)connection, sizeof(*connection));
        return;
    }
    if (connection->state == 7) { /* active open: SYN_SENT */
        if ((flags & 0x12u) != 0x12u ||
            acknowledgment != connection->local_sequence + 1) return;
        connection->peer_sequence = sequence + 1;
        connection->local_sequence++;
        connection->peer_window = read_be16(tcp + 14);
        connection->send_window_sequence = sequence;
        connection->send_window_ack = acknowledgment;
        connection->send_window_valid = 1;
        connection->state = 2;
        connection->last_activity_tick = timer_ticks();
        connection->synack_retries = 0;
        (void)send_status_tcp(connection->peer_mac, connection->peer_ip,
                              connection->local_port, connection->peer_port,
                              connection->local_sequence,
                              connection->peer_sequence, 0x10, 0, 0);
        return;
    }
    if (connection->state == 1) {
        if (!(flags & 0x10u) || acknowledgment != connection->local_sequence + 1) return;
        connection->local_sequence++;
        connection->state = 2;
        connection->synack_retries = 0;
    }
    if (connection->state >= 2 && connection->state <= 6 && !(flags & 0x10u)) return;
    connection->last_activity_tick = timer_ticks();
    if (tcp_sequence_after(acknowledgment, connection->local_sequence)) {
        /* Never let an ACK for data we have not sent advance peer-window state. */
        (void)send_status_tcp(connection->peer_mac, connection->peer_ip,
                              connection->local_port, connection->peer_port,
                              connection->local_sequence,
                              connection->peer_sequence, 0x10, 0, 0);
        return;
    }
    if (connection->unacked_length && acknowledgment == connection->local_sequence) {
        connection->unacked_length = 0;
        connection->data_retries = 0;
    }
    if (connection->fin_unacked && acknowledgment == connection->local_sequence) {
        connection->fin_unacked = 0;
        connection->fin_retries = 0;
    }
    if (sequence != connection->peer_sequence) {
        (void)send_status_tcp(connection->peer_mac, connection->peer_ip,
                              connection->local_port, connection->peer_port,
                              connection->local_sequence,
                              connection->peer_sequence, 0x10, 0, 0); /* ACK */
        return;
    }
    /* RFC 9293 SND.WL1/WL2 rule: a delayed segment cannot replace a newer
       advertised window, even when the numeric window value is larger. */
    if (!connection->send_window_valid ||
        tcp_sequence_after(sequence, connection->send_window_sequence) ||
        (sequence == connection->send_window_sequence &&
         tcp_sequence_at_or_after(acknowledgment,
                                  connection->send_window_ack))) {
        connection->peer_window = read_be16(tcp + 14);
        connection->send_window_sequence = sequence;
        connection->send_window_ack = acknowledgment;
        connection->send_window_valid = 1;
    }
    if (payload_length) {
        int is_status = local_port == 2307 && (payload_length == 6 ||
                        (payload_length == 7 && payload[6] == '\n') ||
                        (payload_length == 8 && payload[6] == '\r' && payload[7] == '\n'));
        if (is_status && payload[0] == 'S' && payload[1] == 'T' &&
            payload[2] == 'A' && payload[3] == 'T' && payload[4] == 'U' &&
            payload[5] == 'S') {
            connection->peer_sequence += payload_length;
            u8 response[96];
            u32 response_length = make_status_payload(response);
            if (send_status_tcp(connection->peer_mac, connection->peer_ip,
                                connection->local_port, connection->peer_port,
                                connection->local_sequence,
                                connection->peer_sequence, 0x19, response,
                                (u16)response_length)) {
                connection->local_sequence += response_length + 1;
                debug_write("ZX Fusion: TCP STATUS response sent\r\n");
            }
            bytes_zero((u8 *)connection, sizeof(*connection));
            return;
        }
        if (connection->owner_pid && connection->receive_length + payload_length <=
                                    sizeof(connection->receive_buffer)) {
            for (u32 i = 0; i < payload_length; ++i)
                connection->receive_buffer[connection->receive_length + i] = payload[i];
            connection->receive_length += payload_length;
        } else if (connection->owner_pid) {
            tcp_ack_peer(connection); /* zero window: keep current sequence */
            return;
        }
        connection->peer_sequence += payload_length;
    }
    if (flags & 0x01u) { /* FIN */
        connection->peer_sequence++;
        connection->peer_closed = 1;
        if (connection->owner_pid) tcp_sync_close_state(connection);
        else bytes_zero((u8 *)connection, sizeof(*connection));
    }
    /* Pure ACKs do not need an ACK in response. ACK only sequence-consuming
       input; otherwise peers can waste bandwidth with pointless ACK traffic. */
    if (payload_length || (flags & 0x01u)) tcp_ack_peer(connection);
    tcp_try_send_fin(connection, timer_ticks());
    if (connection->local_closed && connection->peer_closed && !connection->fin_unacked) {
        connection->state = 6;
        connection->last_activity_tick = timer_ticks();
    }
}

static void handle_status_datagram(const u8 *frame, u16 frame_length) {
    if (frame_length < 14 + 20 + 8 || read_be16(frame + 12) != 0x0800) return;
    const u8 *ip = frame + 14;
    u32 ip_header_length = (ip[0] & 15u) * 4u;
    u16 ip_length = read_be16(ip + 2);
    if ((ip[0] >> 4) != 4 || ip_header_length < 20 ||
        ip_length < ip_header_length + 8 || 14u + ip_length > frame_length ||
        ip[9] != 17 || ip[16] != guest_ip[0] || ip[17] != guest_ip[1] ||
        ip[18] != guest_ip[2] || ip[19] != guest_ip[3]) return;
    u16 fragment = read_be16(ip + 6);
    if ((fragment & 0x3fffu) != 0) return;
    const u8 *udp = ip + ip_header_length;
    u16 udp_length = read_be16(udp + 4);
    if (read_be16(udp + 2) != 2307 || udp_length < 8 ||
        udp_length > ip_length - ip_header_length) return;
    const u8 *query = udp + 8;
    u16 query_length = udp_length - 8;
    if (query_length != 6 || query[0] != 'S' || query[1] != 'T' ||
        query[2] != 'A' || query[3] != 'T' || query[4] != 'U' ||
        query[5] != 'S') return;
    debug_write("ZX Fusion: UDP STATUS request received\r\n");

    u8 response[14 + 20 + 8 + 96] = {0};
    bytes_copy(response, frame + 6, 6);
    bytes_copy(response + 6, mac_address, 6);
    write_be16(response + 12, 0x0800);
    u8 *reply_ip = response + 14;
    reply_ip[0] = 0x45;
    u8 *reply_udp = reply_ip + 20;
    u8 reply_payload[96];
    u32 payload_length = make_status_payload(reply_payload);
    write_be16(reply_ip + 2, (u16)(20 + 8 + payload_length));
    write_be16(reply_ip + 4, ip_identification++);
    reply_ip[8] = 64;
    reply_ip[9] = 17;
    bytes_copy(reply_ip + 12, guest_ip, 4);
    bytes_copy(reply_ip + 16, ip + 12, 4);
    write_be16(reply_ip + 10, checksum(reply_ip, 20));
    write_be16(reply_udp, 2307);
    write_be16(reply_udp + 2, read_be16(udp));
    write_be16(reply_udp + 4, (u16)(8 + payload_length));
    /* A zero UDP checksum is valid for IPv4 and keeps this diagnostic path small. */
    bytes_copy(reply_udp + 8, reply_payload, payload_length);
    if (send_frame(response, (u16)(14 + 20 + 8 + payload_length)))
        debug_write("ZX Fusion: UDP STATUS response sent\r\n");
    else
        debug_write("ZX Fusion: UDP STATUS response transmit failed\r\n");
}

static int dns_skip_name(const u8 *message, u16 length, u16 *offset) {
    u16 cursor = *offset;
    for (u32 labels = 0; labels < 128; ++labels) {
        if (cursor >= length) return 0;
        u8 label = message[cursor++];
        if (label == 0) {
            *offset = cursor;
            return 1;
        }
        if ((label & 0xc0u) == 0xc0u) {
            if (cursor >= length) return 0;
            u16 target = (u16)(((u16)(label & 0x3fu) << 8) | message[cursor]);
            if (target >= length) return 0;
            *offset = cursor + 1;
            return 1;
        }
        if ((label & 0xc0u) != 0 || label > 63 || label > length - cursor)
            return 0;
        cursor = (u16)(cursor + label);
    }
    return 0;
}

static void handle_dns_response(const u8 *frame, u16 frame_length) {
    if (!dns_waiting || frame_length < 14 + 20 + 8 + 12 ||
        read_be16(frame + 12) != 0x0800) return;
    const u8 *ip = frame + 14;
    u32 ip_header_length = (ip[0] & 15u) * 4u;
    u16 ip_length = read_be16(ip + 2);
    if ((ip[0] >> 4) != 4 || ip_header_length < 20 ||
        ip_length < ip_header_length + 8 + 12 ||
        14u + ip_length > frame_length || ip[9] != 17 ||
        checksum(ip, ip_header_length) != 0 ||
        !bytes_equal(ip + 12, dns_server_ip, 4) ||
        !bytes_equal(ip + 16, guest_ip, 4) ||
        (read_be16(ip + 6) & 0x3fffu) != 0) return;
    const u8 *udp = ip + ip_header_length;
    u16 udp_length = read_be16(udp + 4);
    if (read_be16(udp) != 53 || read_be16(udp + 2) != dns_local_port ||
        udp_length < 8 + 12 || udp_length > ip_length - ip_header_length ||
        (read_be16(udp + 6) != 0 &&
         udp_checksum(ip + 12, ip + 16, udp, udp_length) != 0)) return;
    const u8 *message = udp + 8;
    u16 message_length = (u16)(udp_length - 8);
    if (read_be16(message) != dns_expected_id) return;
    u16 flags = read_be16(message + 2);
    u16 question_count = read_be16(message + 4);
    u16 answer_count = read_be16(message + 6);
    if (!(flags & 0x8000u) || (flags & 0x7800u) ||
        (flags & 0x0200u) || question_count != 1 || answer_count > 128)
        return;
    u16 offset = 12;
    if (!dns_skip_name(message, message_length, &offset) ||
        message_length - offset < 4 || offset - 12 != dns_question_length ||
        !bytes_equal(message + 12, dns_question, dns_question_length) ||
        read_be16(message + offset) != 1 ||
        read_be16(message + offset + 2) != 1) return;
    offset = (u16)(offset + 4);
    int found = 0;
    if ((flags & 0x000fu) == 0) {
        for (u32 i = 0; i < answer_count; ++i) {
            if (!dns_skip_name(message, message_length, &offset) ||
                message_length - offset < 10) return;
            u16 type = read_be16(message + offset);
            u16 klass = read_be16(message + offset + 2);
            u16 data_length = read_be16(message + offset + 8);
            offset = (u16)(offset + 10);
            if (data_length > message_length - offset) return;
            if (type == 1 && klass == 1 && data_length == 4) {
                bytes_copy(dns_result, message + offset, 4);
                found = (dns_result[0] | dns_result[1] |
                         dns_result[2] | dns_result[3]) != 0;
                if (found) break;
            }
            offset = (u16)(offset + data_length);
        }
    }
    dns_complete = found ? 1 : 2;
}

int net_dns_resolve(const unsigned char *hostname, unsigned int hostname_length,
                    unsigned char address[4]) {
    if (!ready || !hostname || !hostname_length || hostname_length > 253 ||
        !address) return 0;
    u8 query[512];
    bytes_zero(query, sizeof(query));
    u16 cursor = 12;
    u32 label_start = 0;
    while (label_start < hostname_length) {
        u32 label_end = label_start;
        while (label_end < hostname_length && hostname[label_end] != '.') {
            u8 ch = hostname[label_end];
            if (ch < 33 || ch > 126) return 0;
            ++label_end;
        }
        u32 label_length = label_end - label_start;
        if (!label_length || label_length > 63 ||
            cursor + label_length + 1 + 6 > sizeof(query)) return 0;
        query[cursor++] = (u8)label_length;
        bytes_copy(query + cursor, hostname + label_start, label_length);
        cursor = (u16)(cursor + label_length);
        if (label_end == hostname_length) {
            label_start = hostname_length;
        } else {
            label_start = label_end + 1;
            if (label_start == hostname_length) break; /* allow final dot */
        }
    }
    if (cursor == 12) return 0;
    query[cursor++] = 0;
    query[cursor++] = 0; query[cursor++] = 1; /* A */
    query[cursor++] = 0; query[cursor++] = 1; /* IN */
    dns_question_length = (u16)(cursor - 12 - 4);
    bytes_copy(dns_question, query + 12, dns_question_length);
    u64 entropy = dns_entropy() ^ timer_ticks() ^
                  ((u64)ip_identification << 32) ^ dns_next_id++;
    if (!dns_next_id) dns_next_id = 1;
    dns_expected_id = (u16)(entropy ^ (entropy >> 32));
    if (!dns_expected_id) dns_expected_id = 1;
    dns_local_port = (u16)(49152u + ((entropy >> 16) & 0x3fffu));
    write_be16(query, dns_expected_id);
    write_be16(query + 2, 0x0100); /* standard query, recursion desired */
    write_be16(query + 4, 1);

    u8 dns_mac[6];
    if (!resolve_arp(dns_server_ip, dns_mac)) {
        debug_write("ZX Fusion: DNS ARP resolution failed\r\n");
        return 0;
    }
    u8 frame[14 + 20 + 8 + sizeof(query)];
    bytes_zero(frame, sizeof(frame));
    bytes_copy(frame, dns_mac, 6);
    bytes_copy(frame + 6, mac_address, 6);
    write_be16(frame + 12, 0x0800);
    u8 *ip = frame + 14;
    ip[0] = 0x45;
    write_be16(ip + 2, (u16)(20 + 8 + cursor));
    write_be16(ip + 4, ip_identification++);
    ip[8] = 64;
    ip[9] = 17;
    bytes_copy(ip + 12, guest_ip, 4);
    bytes_copy(ip + 16, dns_server_ip, 4);
    write_be16(ip + 10, checksum(ip, 20));
    u8 *udp = ip + 20;
    write_be16(udp, dns_local_port);
    write_be16(udp + 2, 53);
    write_be16(udp + 4, (u16)(8 + cursor));
    bytes_copy(udp + 8, query, cursor);

    dns_complete = 0;
    dns_waiting = 1;
    int sent = send_frame(frame, (u16)(14 + 20 + 8 + cursor));
    if (!sent) debug_write("ZX Fusion: DNS query transmit failed\r\n");
    u64 deadline = timer_ticks() + 500;
    while (sent && !dns_complete && timer_ticks() <= deadline) {
        net_poll();
        __asm__ __volatile__("pause");
    }
    dns_waiting = 0;
    if (dns_complete != 1) {
        debug_write(dns_complete == 2 ?
            "ZX Fusion: DNS response has no A record\r\n" :
            "ZX Fusion: DNS response timed out or malformed\r\n");
        return 0;
    }
    bytes_copy(address, dns_result, 4);
    bytes_zero(dns_result, sizeof(dns_result));
    return 1;
}

static void tcp_poll_connection(tcp_connection *connection, u64 now) {
    if (!connection->state) return;
    if (connection->state == 7 && now - connection->last_synack_tick >= 100) {
        if (connection->synack_retries >= 4) {
            bytes_zero((u8 *)connection, sizeof(*connection));
        } else if (send_status_tcp(connection->peer_mac, connection->peer_ip,
                                   connection->local_port, connection->peer_port,
                                   connection->local_sequence, 0, 0x02, 0, 0)) {
            connection->last_synack_tick = now;
            connection->synack_retries++;
        }
        return;
    }
    if (connection->state == 1 && now - connection->last_synack_tick >= 100) {
        if (connection->synack_retries >= 3) {
            bytes_zero((u8 *)connection, sizeof(*connection));
        } else if (send_status_tcp(connection->peer_mac, connection->peer_ip,
                                   connection->local_port, connection->peer_port,
                                   connection->local_sequence,
                                   connection->peer_sequence, 0x12, 0, 0)) {
            connection->last_synack_tick = now;
            connection->synack_retries++;
        }
        return;
    }
    if (connection->state == 6) {
        if (now - connection->last_activity_tick >= TCP_TIME_WAIT_TICKS)
            bytes_zero((u8 *)connection, sizeof(*connection));
        return;
    }
    if (connection->state >= 2 && connection->state <= 5 &&
        connection->unacked_length && now - connection->last_data_tick >= 100) {
        if (connection->data_retries >= 3) {
            (void)send_status_tcp(connection->peer_mac, connection->peer_ip,
                                  connection->local_port, connection->peer_port,
                                  connection->local_sequence, connection->peer_sequence,
                                  0x14, 0, 0); /* RST|ACK */
            bytes_zero((u8 *)connection, sizeof(*connection));
            return;
        } else if (send_status_tcp(connection->peer_mac, connection->peer_ip,
                                   connection->local_port, connection->peer_port,
                                   connection->local_sequence - connection->unacked_length,
                                   connection->peer_sequence, 0x18,
                                   connection->unacked_data, connection->unacked_length)) {
            connection->last_data_tick = now;
            connection->data_retries++;
        }
    }
    if (connection->fin_unacked && now - connection->last_fin_tick >= TCP_CLOSE_RETRY_TICKS) {
        if (connection->fin_retries >= 3) {
            (void)send_status_tcp(connection->peer_mac, connection->peer_ip,
                                  connection->local_port, connection->peer_port,
                                  connection->local_sequence, connection->peer_sequence,
                                  0x14, 0, 0); /* RST|ACK */
            bytes_zero((u8 *)connection, sizeof(*connection));
            return;
        }
        if (send_status_tcp(connection->peer_mac, connection->peer_ip,
                            connection->local_port, connection->peer_port,
                            connection->local_sequence - 1, connection->peer_sequence,
                            0x11, 0, 0)) {
            connection->last_fin_tick = now;
            ++connection->fin_retries;
        }
    }
    tcp_try_send_fin(connection, now);
    if (connection->state >= 2 && connection->state <= 5 &&
        now - connection->last_activity_tick >= TCP_IDLE_TIMEOUT_TICKS) {
        (void)send_status_tcp(connection->peer_mac, connection->peer_ip,
                              connection->local_port, connection->peer_port,
                              connection->local_sequence, connection->peer_sequence,
                              0x14, 0, 0); /* RST|ACK */
        bytes_zero((u8 *)connection, sizeof(*connection));
    }
}

void net_poll(void) {
    if (!ready) return;
    u64 now = timer_ticks();
    tcp_poll_connection(&status_tcp, now);
    for (u32 i = 0; i < TCP_CONNECTION_LIMIT; ++i)
        tcp_poll_connection(&tcp_connections[i], now);
    u8 frame[2048];
    u16 length;
    for (unsigned int packets = 0; packets < 4; ++packets) {
        if (!receive_frame_now(frame, &length)) break;
        handle_arp_request(frame, length);
        handle_status_datagram(frame, length);
        handle_dns_response(frame, length);
        handle_status_tcp(frame, length);
    }
}
