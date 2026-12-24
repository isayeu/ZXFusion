#include <assert.h>
#include <stdio.h>
#include <string.h>

/* Exercise the actual ZX48 I/O and memory callbacks. Unused UI and snapshot
 * sections are discarded by the host link. */
#include "../src/user/zx48.c"

unsigned char zx48_pulse_ear(zx48_pulse *pulse, unsigned long now) {
    (void)pulse;
    (void)now;
    return 0;
}

static void reset_machine(void) {
    memset(&machine, 0, sizeof(machine));
    machine.cpu.userdata = &machine;
}

static unsigned char read_port(unsigned long cycle, uint16_t port) {
    machine.cpu.bus_cyc = cycle;
    return port_read(&machine.cpu, port);
}

static void test_48_128_sampling(void) {
    reset_machine();
    machine.memory[ZX48_RAM_START] = 0x5au;
    machine.cpu.cyc = 0; /* Must not be used for floating-bus sampling. */
    assert(read_port(ZX48_DISPLAY_FETCH_START, 0xfdff) == 0x5au);
    assert(read_port(ZX48_DISPLAY_FETCH_START + 4u, 0xfdff) == 0xffu);

    reset_machine();
    machine.mode128 = 1;
    machine.ram128[5][0] = 0x33u;
    machine.cpu.cyc = 0;
    assert(read_port(ZX128_DISPLAY_FETCH_START, 0xfdff) == 0x33u);
    assert(read_port(ZX128_DISPLAY_FETCH_START + 4u, 0xfdff) == 0xffu);
}

static void test_plus3_bus(void) {
    /* Fetch-slot sequence derived from Fuse's +3 bus model: bitmap, attribute,
     * bitmap, attribute, then the retained attribute through the idle slots. */
    static const unsigned char vector[8] = {
        0x03, 0x45, 0x05, 0x47, 0x47, 0x47, 0x47, 0x47
    };
    static const uint16_t ports[7] = {
        0x0001, 0x0005, 0x0ffd, 0x0fff, 0x1ffd, 0x7ffd, 0xfffd
    };
    reset_machine();
    machine.mode128 = 1;
    machine.mode_plus3 = 1;
    machine.bus_value = 0xffu;
    machine.bus_time = 0;
    machine.ram128[5][0] = 0x02u;
    machine.ram128[5][1] = 0x04u;
    machine.ram128[5][0x1800] = 0x44u;
    machine.ram128[5][0x1801] = 0x46u;

    assert(read_port(0, 0x0001) == 0xffu);
    for (unsigned int i = 0; i < 8; ++i)
        assert(read_port(ZXPLUS3_BUS_FIRST_FETCH + i, 0x0001) == vector[i]);

    /* Qualified low mirrors expose the retained byte; other ports are idle. */
    machine.bus_value = 0x55u;
    machine.bus_time = ZXPLUS3_BUS_FIRST_FETCH + 200u;
    for (unsigned int i = 0; i < sizeof(ports) / sizeof(ports[0]); ++i) {
        unsigned char value = read_port(ZXPLUS3_BUS_FIRST_FETCH + 200u,
                                        ports[i]);
        assert(value == (i < 3u ? 0x55u : 0xffu));
    }

    /* A locked pager does not expose the floating bus. */
    machine.paging |= 0x20u;
    machine.bus_value = 0x55u;
    machine.bus_time = ZXPLUS3_BUS_FIRST_FETCH + 200u;
    assert(read_port(ZXPLUS3_BUS_FIRST_FETCH + 200u, 0x0001) == 0xffu);
    machine.paging &= (unsigned char)~0x20u;

    /* CPU accesses to home RAM banks 4-7 drive the latch, and the next video
     * fetch supersedes them. */
    reset_machine();
    machine.mode128 = 1;
    machine.mode_plus3 = 1;
    machine.ram128[5][2] = 0x22u;
    machine.cpu.bus_cyc = ZXPLUS3_BUS_FIRST_FETCH + 4u;
    memory_write(&machine, 0x4100, 0x24u);
    assert(read_port(ZXPLUS3_BUS_FIRST_FETCH + 5u, 0x0001) == 0x25u);
    assert(read_port(ZXPLUS3_BUS_FIRST_FETCH + 8u, 0x0001) == 0x23u);

    /* The displayed bank is the gate array's page 5/7 selection. */
    reset_machine();
    machine.mode128 = 1;
    machine.mode_plus3 = 1;
    machine.ram128[5][0] = 0x02u;
    machine.ram128[5][0x1800] = 0x44u;
    machine.ram128[7][0x1800] = 0x62u;
    assert(read_port(ZXPLUS3_BUS_FIRST_FETCH, 0x0001) == 0x03u);
    machine.paging = 8;
    assert(read_port(ZXPLUS3_BUS_FIRST_FETCH + 1u, 0x0001) == 0x63u);

    /* A display-bank change keeps the old retained byte until the next fetch;
     * the new bank wins at the following fetch slot. */
    reset_machine();
    machine.mode128 = 1;
    machine.mode_plus3 = 1;
    machine.ram128[5][0] = 0x02u;
    machine.ram128[5][0x1801] = 0x44u;
    machine.ram128[7][0x1801] = 0x62u;
    machine.ram128[7][2] = 0x22u;
    machine.cpu.bus_cyc = ZXPLUS3_BUS_FIRST_FETCH + 4u;
    port_write(&machine.cpu, 0x7ffd, 8u);
    assert(machine.paging == 8u);
    assert(read_port(ZXPLUS3_BUS_FIRST_FETCH + 4u, 0x0001) == 0x45u);
    assert(read_port(ZXPLUS3_BUS_FIRST_FETCH + 8u, 0x0001) == 0x23u);

    /* The FDC decode wins over any floating-bus mirror. */
    machine.bus_value = 0x55u;
    machine.bus_time = ZXPLUS3_BUS_FIRST_FETCH + 200u;
    assert(read_port(ZXPLUS3_BUS_FIRST_FETCH + 200u, 0x2ffd) == 0xffu);
    assert(read_port(ZXPLUS3_BUS_FIRST_FETCH + 200u, 0x3ffd) == 0xffu);
}

int main(void) {
    test_48_128_sampling();
    test_plus3_bus();
    puts("ZX48 floating bus: 48K/128K bus-cycle sampling and +3 bus latch passed");
    return 0;
}
