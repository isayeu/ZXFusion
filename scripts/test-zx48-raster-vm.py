#!/usr/bin/env python3
"""VM raster check: launch RASTER/RASTERT/RASTER128/+3 snapshots in ZX48.

The diagnostic snapshots run an IM2 handler each frame, paint the border red,
execute a timing body in contended RAM, then paint it blue. `raster` uses a
long NOP chain; `rastert` additionally executes CALL/RST/PUSH/POP/RET/DJNZ/JR
with a contended stack and needs a minimal ROM with RET at 0x0038. The
`raster128` and `rastert128` use the same programs as 128K snapshots;
`rasterplus3` uses an extended .Z80 fixture and the +3 MREQ contention model; `subras`
places its blue write in the middle of a right-border window; `topborder`
places it in a top-border window and verifies both the normal and F4
full-frame views. The red/blue boundary and per-T-state border detail are
compared with an independent timing model.
"""
import json
import os
import pathlib
import shutil
import socket
import subprocess
import sys
import time

ROOT = pathlib.Path(__file__).resolve().parents[1]
BASE_OUT = ROOT / "build" / "raster-vm-test"
OUT = BASE_OUT
FRAME = 69888
LINE = 224
CONTENTION_START = 14335
VISIBLE = 192 * LINE
FIRST_DISPLAY = 64
INT_LENGTH = 32
DELAY = [6, 5, 4, 3, 2, 1, 0, 0]
CONTENTION_WINDOW = 128
DETAIL_SAMPLES = 24
NOP_START = 0x6000
NOP_END = 0x7F00
SUBRAS_TAIL = 0x7F08
TOPBORDER_TAIL = 0x6706


def contention(cycles):
    position = cycles % FRAME
    if position < CONTENTION_START:
        return 0
    relative = position - CONTENTION_START
    if relative >= VISIBLE:
        return 0
    phase = relative % LINE
    if phase >= CONTENTION_WINDOW:
        return 0
    return DELAY[phase & 7]


def contended(address):
    return 0x4000 <= address < 0x8000


def nop_cycle(cycles, address):
    wait = contention(cycles) if contended(address) else 0
    return cycles + wait + 4


def ld_a_n(cycles, address):
    wait1 = contention(cycles) if contended(address) else 0
    bus = cycles + wait1 + 4
    wait2 = contention(bus) if contended(address + 1) else 0
    return cycles + wait1 + 4 + wait2 + 3


def out_n_a(cycles, address):
    wait1 = contention(cycles) if contended(address) else 0
    bus = cycles + wait1 + 4
    wait2 = contention(bus) if contended(address + 1) else 0
    bus = bus + wait2 + 3
    wait3 = contention(bus)  # even port FE is contended
    bus = bus + wait3 + 4
    return bus


def ret_cycle(cycles, address):
    wait = contention(cycles) if contended(address) else 0
    return cycles + wait + 10


def expected_border_phases(nop_end=NOP_END):
    """Return the steady-state frame phases of the red and blue writes."""
    cycles = 87                # setup through EI/HALT ends here
    halted = True
    iff1 = True
    iff_delay = 0
    red_phase = None
    blue_phase = None

    def after_instruction(cycles, halted, iff1, iff_delay):
        if iff_delay > 0:
            iff_delay -= 1
            if iff_delay > 0:
                return cycles, halted, iff1, iff_delay, False
        if iff1 and cycles % FRAME < INT_LENGTH:
            return cycles + 19, False, False, iff_delay, True
        return cycles, halted, iff1, iff_delay, False

    cycles, halted, iff1, iff_delay, accepted = after_instruction(
        cycles, halted, iff1, iff_delay)
    assert not accepted
    frames = 0
    while frames < 4:
        assert halted
        cycles += 4
        cycles, halted, iff1, iff_delay, accepted = after_instruction(
            cycles, halted, iff1, iff_delay)
        if not accepted:
            continue
        # IM2 handler: LD A,2; OUT (FE),A; CALL 6000.
        cycles = ld_a_n(cycles, 0x9000)
        red_phase = cycles = out_n_a(cycles, 0x9002)  # red
        cycles += 17                               # uncontended CALL
        for address in range(NOP_START, nop_end):
            cycles = nop_cycle(cycles, address)
        tail = nop_end
        cycles = ld_a_n(cycles, tail)
        blue_phase = cycles = out_n_a(cycles, tail + 2)  # blue write cycle
        cycles = ret_cycle(cycles, tail + 4)
        cycles += 4                                # EI
        iff1 = True
        iff_delay = 2
        cycles, halted, iff1, iff_delay, accepted = after_instruction(
            cycles, halted, iff1, iff_delay)
        assert not accepted
        cycles = ret_cycle(cycles, 0x9008)         # handler RET
        cycles, halted, iff1, iff_delay, accepted = after_instruction(
            cycles, halted, iff1, iff_delay)
        assert not accepted
        cycles += 12                               # JR HALT
        cycles += 4                                # HALT
        halted = True
        cycles, halted, iff1, iff_delay, accepted = after_instruction(
            cycles, halted, iff1, iff_delay)
        assert not accepted
        frames += 1
    assert red_phase is not None and blue_phase is not None
    return red_phase % FRAME, blue_phase % FRAME


def expected_border_phase(nop_end=NOP_END):
    return expected_border_phases(nop_end)[1]


def expected_internal_phase():
    """Return the steady-state blue border phase for RASTERT.SNA."""

    def access(bus, address, width):
        wait = contention(bus) if contended(address) else 0
        return bus + wait + width, wait

    def after_instruction(st):
        if st["iff_delay"] > 0:
            st["iff_delay"] -= 1
            if st["iff_delay"] > 0:
                return False
        if st["iff1"] and st["cyc"] % FRAME < INT_LENGTH:
            start = st["cyc"]
            bus = start + 7 + 3 + 3  # acknowledge + vector reads
            waits = 0
            st["sp"] -= 2
            for address in (st["sp"], st["sp"] + 1):
                bus, wait = access(bus, address, 3)
                waits += wait
            st["cyc"] = start + 19 + waits
            st["pc"] = 0x9000
            st["halted"] = False
            st["iff1"] = False
            st["iff_delay"] = 0
            return True
        return False

    def ld_a(st, address, value):
        start = st["cyc"]
        bus = start
        waits = 0
        bus, wait = access(bus, address, 4)
        waits += wait
        bus, wait = access(bus, address + 1, 3)
        waits += wait
        st["cyc"] = start + 7 + waits
        st["pc"] = address + 2

    def out_fe(st, address):
        start = st["cyc"]
        bus = start
        waits = 0
        bus, wait = access(bus, address, 4)
        waits += wait
        bus, wait = access(bus, address + 1, 3)
        waits += wait
        waits += contention(bus)  # even port FE
        st["cyc"] = start + 11 + waits
        st["pc"] = address + 2
        return st["cyc"]

    def call(st, address, target):
        start = st["cyc"]
        bus = start
        waits = 0
        for offset, width in ((0, 4), (1, 3), (2, 3)):
            bus, wait = access(bus, address + offset, width)
            waits += wait
        bus += 1  # internal T-state before stack writes
        st["sp"] -= 2
        for stack_address in (st["sp"], st["sp"] + 1):
            bus, wait = access(bus, stack_address, 3)
            waits += wait
        st["cyc"] = start + 17 + waits
        st["pc"] = target
        return st["cyc"]

    def ret(st, address, target):
        start = st["cyc"]
        bus = start
        waits = 0
        bus, wait = access(bus, address, 4)
        waits += wait
        stack_address = st["sp"]
        for offset in (0, 1):
            bus, wait = access(bus, stack_address + offset, 3)
            waits += wait
        st["sp"] += 2
        st["cyc"] = start + 10 + waits
        st["pc"] = target
        return st["cyc"]

    def push(st, address):
        start = st["cyc"]
        bus = start
        waits = 0
        bus, wait = access(bus, address, 4)
        waits += wait
        bus += 1
        st["sp"] -= 2
        for stack_address in (st["sp"], st["sp"] + 1):
            bus, wait = access(bus, stack_address, 3)
            waits += wait
        st["cyc"] = start + 11 + waits
        st["pc"] = address + 1

    def pop(st, address):
        start = st["cyc"]
        bus = start
        waits = 0
        bus, wait = access(bus, address, 4)
        waits += wait
        stack_address = st["sp"]
        for offset in (0, 1):
            bus, wait = access(bus, stack_address + offset, 3)
            waits += wait
        st["sp"] += 2
        st["cyc"] = start + 10 + waits
        st["pc"] = address + 1

    def ld_b(st, address, value):
        start = st["cyc"]
        bus = start
        waits = 0
        bus, wait = access(bus, address, 4)
        waits += wait
        bus, wait = access(bus, address + 1, 3)
        waits += wait
        st["cyc"] = start + 7 + waits
        st["b"] = value
        st["pc"] = address + 2

    def djnz(st, address):
        start = st["cyc"]
        bus = start
        waits = 0
        bus, wait = access(bus, address, 4)
        waits += wait
        bus, wait = access(bus, address + 1, 3)
        waits += wait
        st["b"] = (st["b"] - 1) & 0xFF
        taken = st["b"] != 0
        st["cyc"] = start + (13 if taken else 8) + waits
        st["pc"] = address if taken else address + 2
        return taken

    def rst(st, address, vector):
        start = st["cyc"]
        bus = start
        waits = 0
        bus, wait = access(bus, address, 4)
        waits += wait
        bus += 1
        st["sp"] -= 2
        for stack_address in (st["sp"], st["sp"] + 1):
            bus, wait = access(bus, stack_address, 3)
            waits += wait
        st["cyc"] = start + 11 + waits
        st["pc"] = vector

    def jr(st, address, target):
        start = st["cyc"]
        bus = start
        waits = 0
        bus, wait = access(bus, address, 4)
        waits += wait
        bus, wait = access(bus, address + 1, 3)
        waits += wait
        st["cyc"] = start + 12 + waits
        st["pc"] = target

    def nop(st, address):
        start = st["cyc"]
        wait = contention(start) if contended(address) else 0
        st["cyc"] = start + wait + 4
        st["pc"] = address + 1

    def ei(st, address):
        st["cyc"] += 4
        st["pc"] = address + 1
        st["iff1"] = True
        st["iff_delay"] = 2

    st = {
        "cyc": 87,
        "sp": 0x5F00,
        "b": 0,
        "pc": 0x8014,
        "halted": True,
        "iff1": True,
        "iff_delay": 0,
        "blue": None,
    }
    after_instruction(st)
    frames = 0
    while frames < 4:
        assert st["halted"]
        st["cyc"] += 4  # halted NOP step
        if not after_instruction(st):
            continue
        ld_a(st, 0x9000, 2)
        out_fe(st, 0x9002)
        call(st, 0x9004, 0x6000)
        call(st, 0x6000, 0x7F00)
        ret(st, 0x7F00, 0x6003)
        push(st, 0x6003)
        pop(st, 0x6004)
        ld_b(st, 0x6005, 3)
        while djnz(st, 0x6007):
            pass
        rst(st, 0x6009, 0x0038)
        ret(st, 0x0038, 0x600A)
        jr(st, 0x600A, 0x600C)
        for address in range(0x600C, 0x7F00):
            nop(st, address)
        ret(st, 0x7F00, 0x9007)
        ld_a(st, 0x9007, 1)
        st["blue"] = out_fe(st, 0x9009)
        ei(st, 0x900B)
        after_instruction(st)
        ret(st, 0x900C, 0x8014)
        after_instruction(st)
        st["cyc"] += 12  # JR HALT
        st["pc"] = 0x8013
        after_instruction(st)
        st["cyc"] += 4  # HALT
        st["halted"] = True
        st["pc"] = 0x8014
        after_instruction(st)
        frames += 1
    assert st["blue"] is not None
    return st["blue"] % FRAME


def free_port():
    sock = socket.socket()
    sock.bind(("127.0.0.1", 0))
    port = sock.getsockname()[1]
    sock.close()
    return port


def qmp_connect(path):
    sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    sock.settimeout(10)
    sock.connect(str(path))
    stream = sock.makefile("rwb", buffering=0)

    def read():
        line = stream.readline()
        if not line:
            raise RuntimeError("QMP connection closed")
        return json.loads(line)

    read()  # greeting

    def command(name, arguments=None):
        stream.write((json.dumps({"execute": name,
                                  "arguments": arguments or {}}) + "\n").encode())
        while True:
            obj = read()
            if "error" in obj:
                raise RuntimeError(obj)
            if "return" in obj:
                return obj["return"]

    command("qmp_capabilities")
    return sock, command


QCODES = {" ": "spc", "\n": "ret", "/": "slash", ".": "dot", "-": "minus"}


def send_text(command, text):
    for char in text:
        key = QCODES.get(char, char.lower())
        command("send-key", {"keys": [{"type": "qcode", "data": key}],
                             "hold-time": 40})
        time.sleep(0.07)
    time.sleep(0.25)


def launch_count(log_path):
    if not log_path.exists():
        return 0
    return log_path.read_text(errors="replace").count(
        "entering user application from shell")


def load_ppm(path):
    data = path.read_bytes()
    magic, dimensions, maximum, pixels = data.split(b"\n", 3)
    assert magic == b"P6" and maximum == b"255"
    width, height = map(int, dimensions.split())
    assert len(pixels) == width * height * 3
    return width, height, pixels


def pixel(pixels, width, x, y):
    offset = (y * width + x) * 3
    return pixels[offset], pixels[offset + 1], pixels[offset + 2]


def check_screenshot(path, blue_phase):
    width, height, pixels = load_ppm(path)
    scale = min(width // 256, height // 192)
    left = (width - 256 * scale) // 2
    top = (height - 192 * scale) // 2
    red = (0xC0, 0, 0)
    blue = (0, 0, 0xC0)
    if pixel(pixels, width, width // 2, top // 2) != red:
        return False, "top border"
    if pixel(pixels, width, width // 2, height - 5) != blue:
        return False, "bottom border"
    # Screen paper is black for the diagnostic snapshot.
    if pixel(pixels, width, left + 8, top + 8) != (0, 0, 0):
        return False, "screen area"
    right_x = left + 256 * scale
    right_width = width - right_x
    for d in range(192):
        y = top + d * scale
        line_start = (FIRST_DISPLAY + d) * LINE
        for t in range(DETAIL_SAMPLES):
            left_time = line_start - DETAIL_SAMPLES + t
            expected = red if left_time <= blue_phase else blue
            if left > 0:
                x = ((2 * t + 1) * left) // (2 * DETAIL_SAMPLES)
                if pixel(pixels, width, x, y) != expected:
                    return False, (f"left border line {FIRST_DISPLAY + d} "
                                   f"sample {t}")
            right_time = line_start + 128 + t
            expected = red if right_time <= blue_phase else blue
            if right_width > 0:
                x = right_x + ((2 * t + 1) * right_width) // (2 * DETAIL_SAMPLES)
                if pixel(pixels, width, x, y) != expected:
                    return False, (f"right border line {FIRST_DISPLAY + d} "
                                   f"sample {t}")
    return True, "ok"


def check_topborder_screenshot(path, red_phase, blue_phase, scale):
    width, height, pixels = load_ppm(path)
    left = (width - 256 * scale) // 2
    top = (height - 192 * scale) // 2
    right_x = left + 256 * scale
    right_width = width - right_x
    screen_bottom = top + 192 * scale
    red = (0xC0, 0, 0)
    blue = (0, 0, 0xC0)
    total_lines = 312
    bottom_lines = total_lines - FIRST_DISPLAY - 192
    bottom_pixels = height - screen_bottom

    def expected(phase):
        if phase <= red_phase:
            return blue
        if phase <= blue_phase:
            return red
        return blue

    def check_row(y, line):
        if left > 0:
            for t in range(DETAIL_SAMPLES):
                if line == 0:
                    want = blue
                else:
                    phase = (line - 1) * LINE + (LINE - DETAIL_SAMPLES + t)
                    want = expected(phase)
                x = ((2 * t + 1) * left) // (2 * DETAIL_SAMPLES)
                if pixel(pixels, width, x, y) != want:
                    return False, f"left sample {t}"
        screen_width = 256 * scale
        for t in range(128):
            phase = line * LINE + t
            x = left + ((2 * t + 1) * screen_width) // (2 * 128)
            if pixel(pixels, width, x, y) != expected(phase):
                return False, f"center sample {t}"
        if right_width > 0:
            for t in range(DETAIL_SAMPLES):
                phase = line * LINE + 128 + t
                x = right_x + ((2 * t + 1) * right_width) // (2 * DETAIL_SAMPLES)
                if pixel(pixels, width, x, y) != expected(phase):
                    return False, f"right sample {t}"
        return True, "ok"

    for y in range(top):
        line = (y * FIRST_DISPLAY) // top
        if line >= total_lines:
            line = total_lines - 1
        ok, detail = check_row(y, line)
        if not ok:
            return False, f"top row {y} line {line}: {detail}"
    if pixel(pixels, width, left + 8, top + 8) != (0, 0, 0):
        return False, "screen area"
    if left > 0 and pixel(pixels, width, left - 1, top) != blue:
        return False, "left display border"
    if right_width > 0 and pixel(pixels, width, right_x, top) != blue:
        return False, "right display border"
    if bottom_pixels > 0 and bottom_lines > 0:
        for y in range(screen_bottom, height):
            line = (FIRST_DISPLAY + 192 +
                    ((y - screen_bottom) * bottom_lines) // bottom_pixels)
            if line >= total_lines:
                line = total_lines - 1
            ok, detail = check_row(y, line)
            if not ok:
                return False, f"bottom row {y} line {line}: {detail}"
    return True, "ok"


def capture_and_check(out_dir, command, prefix, checker, count=5):
    matches = 0
    last_error = ""
    for attempt in range(count):
        shot = out_dir / f"{prefix}-{attempt}.ppm"
        command("screendump", {"filename": str(shot)})
        for _ in range(20):
            if shot.exists() and shot.stat().st_size > 1000:
                break
            time.sleep(0.05)
        ok, detail = checker(shot)
        if ok:
            matches += 1
        else:
            last_error = f"{shot.name}: {detail}"
        time.sleep(0.2)
    return matches, last_error


def main():
    global OUT, FRAME, LINE, CONTENTION_START, VISIBLE, FIRST_DISPLAY, INT_LENGTH
    global DELAY, CONTENTION_WINDOW
    mode = sys.argv[1] if len(sys.argv) > 1 else "raster"
    if mode not in ("raster", "rastert", "raster128", "rastert128",
                    "rasterplus3", "subras", "topborder"):
        raise SystemExit("usage: test-zx48-raster-vm.py "
                         "[raster|rastert|raster128|rastert128|rasterplus3|subras|topborder]")
    if mode in ("raster128", "rastert128", "rasterplus3"):
        FRAME = 70908
        LINE = 228
        CONTENTION_START = 14361
        VISIBLE = 192 * LINE
        FIRST_DISPLAY = 63
        INT_LENGTH = 32 if mode == "rasterplus3" else 36
        if mode == "rasterplus3":
            DELAY = [1, 0, 7, 6, 5, 4, 3, 2]
            CONTENTION_WINDOW = 129
    else:
        FRAME = 69888
        LINE = 224
        CONTENTION_START = 14335
        VISIBLE = 192 * LINE
        FIRST_DISPLAY = 64
        INT_LENGTH = 32
    OUT = BASE_OUT / mode
    OUT.mkdir(parents=True, exist_ok=True)
    if mode == "rasterplus3":
        subprocess.run([sys.executable, "scripts/make-z80-demo.py"],
                       cwd=ROOT, check=True)
    snapshot_name = ("RASTERP3.Z80" if mode == "rasterplus3" else
                     "RASTER.SNA" if mode == "raster" else
                     "RASTERT.SNA" if mode == "rastert" else
                     "RASTER128.SNA" if mode == "raster128" else
                     "RASTERT128.SNA" if mode == "rastert128" else
                     "TOPBORDER.SNA" if mode == "topborder" else
                     "SUBRAS.SNA")
    expected_phase = expected_internal_phase if mode in ("rastert", "rastert128") \
        else expected_border_phase
    snapshot = ROOT / "vdisk" / snapshot_name
    if not snapshot.exists():
        raise SystemExit(f"vdisk/{snapshot_name} is missing; run "
                         "python3 scripts/make-z80-demo.py")
    vdisk = OUT / "vdisk"
    if vdisk.exists():
        shutil.rmtree(vdisk)
    vdisk.mkdir()
    shutil.copy2(snapshot, vdisk / snapshot_name)
    plus3_rom = ROOT / "external" / "vdisk" / "PLUS3.ROM"
    if mode == "rasterplus3":
        if not plus3_rom.exists() or plus3_rom.stat().st_size != 65536:
            raise SystemExit("external/vdisk/PLUS3.ROM (64 KiB) is required")
    image = ROOT / "build" / "ZXFusion.img"
    if not image.exists():
        raise SystemExit("build/ZXFusion.img is missing; run make image")
    qmp_path = OUT / "qmp.sock"
    debug_log = OUT / "debug.log"
    serial_log = OUT / "serial.log"
    qemu_log = OUT / "qemu.log"
    for path in (qmp_path, debug_log, serial_log, qemu_log):
        if path.exists():
            path.unlink()
    env = dict(os.environ)
    env.update({
        "HEADLESS": "1",
        "ZXFUSION_VDISK_DIR": str(vdisk),
        "ZXFUSION_AUDIO_DRIVER": "none",
        "ZXFUSION_PCM_DEVICE": "none",
        "ZXFUSION_QMP_SOCKET": str(qmp_path),
        "ZXFUSION_DEBUG_LOG": str(debug_log),
        "ZXFUSION_SERIAL_LOG": str(serial_log),
        "ZXFUSION_SSH_HOST_PORT": str(free_port()),
        "ZXFUSION_NET_HOST_PORT": str(free_port()),
        "ZXFUSION_SSH_REMOTE_HOST_PORT": str(free_port()),
        "ZXFUSION_SSH_REMOTE_DYNAMIC_HOST_PORT": str(free_port()),
    })
    home = ROOT / "build" / "ZXFusion.home.img"
    home_copy = OUT / "home.img"
    if home_copy.exists():
        home_copy.unlink()
    if mode in ("rastert", "rastert128"):
        if home.exists():
            shutil.copy2(home, home_copy)
        else:
            subprocess.run(["truncate", "-s", "256M", str(home_copy)], check=True)
            subprocess.run(["mkfs.fat", "-F", "16", "-n", "ZXHOME",
                            str(home_copy)], check=True, stdout=subprocess.DEVNULL)
        rom_size = 32768 if mode == "rastert128" else 16384
        rom = bytearray(rom_size)
        for bank in range(0, rom_size, 16384):
            for vector in range(0, 0x40, 8):
                rom[bank + vector] = 0xC9
        rom_path = OUT / ("DIAG128.ROM" if mode == "rastert128" else "DIAG48.ROM")
        rom_path.write_bytes(rom)
        rom_name = "128.ROM" if mode == "rastert128" else "48.ROM"
        subprocess.run(["mcopy", "-o", "-i", str(home_copy), str(rom_path),
                        f"::/{rom_name}"], check=True)
        env["ZXFUSION_HOME_IMAGE"] = str(home_copy)
    elif home.exists():
        shutil.copy2(home, home_copy)
        env["ZXFUSION_HOME_IMAGE"] = str(home_copy)
    if mode == "rasterplus3":
        subprocess.run(["mcopy", "-o", "-i", str(home_copy), str(plus3_rom),
                        "::/PLUS3.ROM"], check=True)
    subprocess.run(["mdel", "-i", str(home_copy), "::/ZXFM.STA"],
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                   check=False)
    log_file = open(qemu_log, "w")
    vm = subprocess.Popen(["scripts/run-qemu.sh", str(image)], cwd=ROOT,
                          env=env, stdout=log_file, stderr=log_file)
    sock = None
    succeeded = False
    try:
        deadline = time.time() + 90
        while time.time() < deadline:
            if vm.poll() is not None:
                raise RuntimeError(f"VM exited before boot; inspect {qemu_log}")
            if debug_log.exists() and "persistent HOME mounted as FAT16" in debug_log.read_text(errors="replace"):
                break
            time.sleep(0.1)
        else:
            raise TimeoutError("timed out waiting for boot")
        time.sleep(1.0)
        deadline = time.time() + 20
        while not qmp_path.exists() and time.time() < deadline:
            time.sleep(0.1)
        sock, command = qmp_connect(qmp_path)
        count = launch_count(debug_log)
        send_text(command, "cd /mnt/vdisk\n")
        send_text(command, "zxfm\n")
        deadline = time.time() + 20
        while launch_count(debug_log) <= count and time.time() < deadline:
            time.sleep(0.1)
        if launch_count(debug_log) <= count:
            raise TimeoutError("ZXFM did not launch")
        time.sleep(0.5)
        command("send-key", {"keys": [{"type": "qcode", "data": "tab"}],
                             "hold-time": 40})
        time.sleep(0.1)
        send_text(command, "\n")
        time.sleep(0.2)
        send_text(command, "\n")
        deadline = time.time() + 20
        while launch_count(debug_log) <= count + 1 and time.time() < deadline:
            time.sleep(0.1)
        if launch_count(debug_log) <= count + 1:
            if sock is not None:
                try:
                    command("screendump", {"filename": str(OUT / "zx48-launch-timeout.ppm")})
                except Exception:
                    pass
            print(f"ZX48 launch timeout; debug log: {debug_log.read_text(errors='replace')[-2000:]}",
                  flush=True)
            raise TimeoutError("ZX48 did not launch from ZXFM")
        time.sleep(1.5)
        red_phase = None
        if mode == "topborder":
            red_phase, phase = expected_border_phases(TOPBORDER_TAIL)
        elif mode == "subras":
            phase = expected_border_phase(SUBRAS_TAIL)
        else:
            phase = expected_phase()
        write_line = phase // LINE
        write_offset = phase % LINE
        if mode == "topborder":
            print(f"expected red phase={red_phase}, blue phase={phase} "
                  f"(line {write_line} offset {write_offset})", flush=True)
            matches, last_error = capture_and_check(
                OUT, command, "topborder-large",
                lambda shot: check_topborder_screenshot(
                    shot, red_phase, phase, 4))
            print(f"large-screen screenshots matched {matches}/5; last error: "
                  f"{last_error}", flush=True)
            if matches < 2:
                raise AssertionError(last_error or
                                     "no stable top-border frame captured")
            command("send-key", {"keys": [{"type": "qcode", "data": "f4"}],
                                 "hold-time": 40})
            time.sleep(1.0)
            matches, last_error = capture_and_check(
                OUT, command, "topborder-full",
                lambda shot: check_topborder_screenshot(
                    shot, red_phase, phase, 3))
            print(f"full-frame screenshots matched {matches}/5; last error: "
                  f"{last_error}", flush=True)
            if matches < 2:
                raise AssertionError(last_error or
                                     "full-frame scale did not activate")
        elif mode == "rasterplus3":
            left_line = phase // LINE + 1
            right_line = (phase - 128) // LINE + 1 if phase >= 128 else 64
            print(f"expected +3 blue phase={phase} (line {write_line} offset "
                  f"{write_offset}), left line={left_line}, right line={right_line}",
                  flush=True)
            matches, last_error = capture_and_check(
                OUT, command, "rasterplus3",
                lambda shot: check_screenshot(shot, phase))
            print(f"+3 raster screenshots matched {matches}/5; last error: "
                  f"{last_error}", flush=True)
            if matches < 2:
                raise AssertionError(last_error or
                                     "no stable +3 raster frame captured")
        else:
            left_line = phase // LINE + 1
            right_line = (phase - 128) // LINE + 1 if phase >= 128 else 64
            print(f"expected blue phase={phase} (line {write_line} offset "
                  f"{write_offset}), left line={left_line}, right line={right_line}",
                  flush=True)
            matches, last_error = capture_and_check(
                OUT, command, "raster",
                lambda shot: check_screenshot(shot, phase))
            print(f"raster screenshots matched {matches}/5; last error: "
                  f"{last_error}", flush=True)
            if matches < 2:
                raise AssertionError(last_error or
                                     "no stable raster frame captured")
        succeeded = True
    finally:
        try:
            if sock is not None:
                try:
                    command("quit")
                except Exception:
                    pass
                sock.close()
        finally:
            if vm.poll() is None:
                vm.terminate()
                try:
                    vm.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    vm.kill()
            log_file.close()
    if succeeded:
        if mode == "topborder":
            print("ZX48 raster VM (topborder): top/bottom sub-scanline "
                  "border and full-frame scale passed")
        elif mode == "rasterplus3":
            print("ZX48 +3 raster VM: +3 MREQ contention and raster boundary passed")
        else:
            print(f"ZX48 raster VM ({mode}): per-scanline border bands and "
                  "contention boundary passed")


if __name__ == "__main__":
    main()
