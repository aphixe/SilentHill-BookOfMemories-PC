"""Replay the unresolved audio and rendering calls in #9, #10, #15 and #17."""
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib


def section(path, start, end):
    text = Path(path).read_text(encoding="utf8")
    first = text.index(start)
    return text[first:text.index(end, first)]


lookup = section("runtime/core/hooks.c", "uint32_t game_addr(", "/* shared by every")
render = section("runtime/core/main.c", "if (addr == 0x7fc00000u", "/* PCSE00011 v1.01, Zone 5.")
guard = render + section("runtime/core/main.c", 'if (addr == c->r[2] && c->r[1] == c->r[13]',
                "/* PCSE00011 #10") + section(
    "runtime/core/main.c", "if (!addr && !c->r[3] && c->r[0]",
    "/* PCSE00011 #8")
clear = section("runtime/core/libc.c", "static int missing_clear_buffer", "static void h_memset")
dispatch = section("packs/PCSE00011/hooks.c", "static void sh_check_dispatch", "/* Resolve the selected")
source = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct {uint32_t r[16];} Cpu;
static int missed;
#define RECOMP_GAME_ADDRS CONFIG
#define A0 c->r[0]
#define A1 c->r[1]
static uint32_t expected_slot, table, getter;
static uint32_t RD32(uint32_t addr) {
    if (addr == 0x19bfbc28) return table;
    assert(table && addr == table + 0xd4);
    return getter;
}
static uint16_t slot_value;
static uint16_t RD16(uint32_t addr) { assert(addr == expected_slot); return slot_value; }
static void WR16(uint32_t addr, uint16_t v) { assert(addr == expected_slot); slot_value = v; }
""" + dispatch + lookup + clear + """
static void unresolved(Cpu *c, uint32_t addr) {
""" + guard + r"""
    missed++;
}
static void check(Cpu c, uint32_t addr, int expect_miss) {
    Cpu saved = c;
    missed = 0;
    unresolved(&c, addr);
    assert(missed == expect_miss && !memcmp(&c, &saved, sizeof c));
}
int main(void) {
    Cpu cleaver = {{[4] = 0xc2ec7caf, [7] = 0x8232d5b0, [13] = 0x60650f70}};
    for (int release = 0; release <= 1; ++release) {
        cleaver.r[14] = release ? 0x813c52df : 0x813c52c1;
        check(cleaver, 0, !US_101);
        check(cleaver, 4, 1);
        for (int i = 0; i <= 5; ++i) {
            if (i == 3 || i == 4) continue;
            cleaver.r[i]++; check(cleaver, 0, 1); cleaver.r[i]--;
        }
        cleaver.r[14] += 2; check(cleaver, 0, 1);
    }
    Cpu body = {{[0] = 8, [1] = 0x5eed880b, [6] = 0x812d4243, [7] = 0x14}};
    recomp_ihook_sh_body_callback(&body, 1);
    assert(!body.r[1] && body.r[0] == 8 && body.r[6] == 0x812d4243 && body.r[7] == 0x14);
    body.r[6] = 0x18a94180;
    body.r[1] = 0x812d4243;
    recomp_ihook_sh_body_callback(&body, 1);
    assert(body.r[1] == 0x812d4243);
    body.r[6] = 0;
    recomp_ihook_sh_body_callback(&body, 1);
    assert(!body.r[1]);
    Cpu child = {{[1] = 1, [5] = 0x19bfbc28}};
    recomp_ihook_sh_bounds_active(&child, 1);
    assert(!child.r[1]);
    table = 0x816d2124;
    child.r[1] = 1;
    recomp_ihook_sh_bounds_active(&child, 1);
    assert(!child.r[1]);
    getter = 0x81000001;
    child.r[1] = 1;
    recomp_ihook_sh_bounds_active(&child, 1);
    assert(child.r[1] == 1);
    child.r[1] = 0;
    recomp_ihook_sh_bounds_active(&child, 1);
    assert(!child.r[1]);
    /* Zone 18. Test both inline tables, the reported mid-instruction
     * destination, its neighbor, and the first out-of-range index. */
    for (unsigned sub = 0; sub < 2; sub++) {
        Cpu command = {0};
        uint32_t base = sub ? 0x813aad0c : 0x813aa8ae;
        unsigned count = sub ? 7 : 38;
        void (*hook)(Cpu *, int) = sub ? recomp_ihook_sh_subcommand_table : recomp_ihook_sh_command_table;
        uint16_t bad = (0x813c2e52 - base) / 2;
        for (unsigned i = 0; i < count; i++) {
            expected_slot = base + 2*i;
            command.r[sub ? 3 : 0] = i;
            slot_value = bad - 1;
            hook(&command, -1);
            assert(slot_value == bad - 1);
            slot_value = bad;
            hook(&command, -1);
            assert(slot_value >= count && slot_value < 0x800);
            if (!i) assert(slot_value == count);
        }
        expected_slot = 0;
        command.r[sub ? 3 : 0] = count;
        hook(&command, -1);
    }
    Cpu buffer = {{0x7fc00000, 0, 128, [14] = 0x813d2579}};
    assert(missing_clear_buffer(&buffer) == US_100);
    buffer.r[0] = 0x101034f4; assert(!missing_clear_buffer(&buffer));
    buffer.r[0] = 0x7fc00000; buffer.r[1] = 1; assert(!missing_clear_buffer(&buffer));
    buffer.r[1] = 0; buffer.r[14] += 4; assert(!missing_clear_buffer(&buffer));
    buffer.r[14] = 0; assert(!missing_clear_buffer(&buffer));
    Cpu c = {{0, 0x60450fc0, 0xc2b402, 0, 0, 0, 0xc2b40285,
              [13] = 0x60450fc0, [14] = 0x813cddbb}};
    uint32_t lr = game_addr("optional_query_lr");
    check(c, c.r[2], lr != c.r[14]);
    Cpu room = {{0xc0fbb6d2, 0x60650fc0, 0xc0fbb6d2, 0, 0, 0, 0xc0fbb6d2,
                 [13] = 0x60650fc0, [14] = 0x813cddbb}};
    check(room, room.r[2], lr != room.r[14]);
    room.r[14] = lr;
    check(room, room.r[2], 0);
    room.r[6]++; check(room, room.r[2], 1); room.r[6]--;
    room.r[0]++; check(room, room.r[2], 1); room.r[0]--;
    room.r[1]++; check(room, room.r[2], 1); room.r[1]--;
    room.r[14]++; check(room, room.r[2], 1); room.r[14]--;
    room.r[0] = room.r[2] = room.r[6] = 0x1236c930;
    check(room, room.r[2], 1);
    c.r[14] = lr;
    check(c, c.r[2], 0);
    check(c, c.r[2]+1, 1);
    c.r[1]++; check(c, c.r[2], 1); c.r[1]--;
    c.r[14]++; check(c, c.r[2], 1); c.r[14]--;
    c.r[0] = 0x1236c930;
    check(c, c.r[2], 1);
    c.r[2] = 0x7ef80000;
    check(c, c.r[2], !game_addr("optional_query_bad_target"));
    c.r[2] = 0;
    check(c, 0, 0);
    c = (Cpu){{0x7fc00000, 0x800000ff, 0x23940, 0x23944, 0xd94110dc,
                 0x7fc00000, 0x7fc00000, 0x7fc00000, [13] = 0x10103cf8, [14] = 0x8121f8ff}};
    uint32_t render_lr = game_addr("optional_render_lr");
    assert(render_lr != 0);
    check(c, c.r[0], render_lr != c.r[14]);
    /* #15 follow-up, second optional callback after the first was skipped. */
    Cpu disable = {{0x185e7390, 0, 0, 0x818340d8, 0, 1, 8, 1,
                    [10] = 0x185e7390, [13] = 0x101039f8, [14] = 0x8122a1b7}};
    check(disable, 0, !US_100);
    check(disable, 4, 1);
    disable.r[1]++; check(disable, 0, 1); disable.r[1]--;
    disable.r[2]++; check(disable, 0, 1); disable.r[2]--;
    disable.r[10]++; check(disable, 0, 1); disable.r[10]--;
    disable.r[14] += 2; check(disable, 0, 1);
    Cpu second = c;
    second.r[1] = second.r[0];
    second.r[14] = 0x8121f919;
    check(second, second.r[0], !US_100);
    check(second, second.r[0]+4, 1);
    second.r[0]++; check(second, 0x7fc00000, 1); second.r[0]--;
    second.r[14] += 2; check(second, second.r[0], 1);
    c.r[14] = render_lr;
    check(c, c.r[0], 0);
    check(c, c.r[0]+4, 1);
    c.r[0]++; check(c, 0x7fc00000, 1); c.r[0]--;
    c.r[14] += 2; check(c, c.r[0], 1);
    /* Zone 18, null result in the listener loop after a Schism attack. */
    Cpu listener = {{0, 0x1a86dd78, 0, 0, 0x1a86dd78, 0, 0, 0,
                     [13] = 0x101037b0, [14] = 0x8118edff}};
    check(listener, 0, !US_100);
    check(listener, 4, 1);
    listener.r[0]++; check(listener, 0, 1); listener.r[0]--;
    listener.r[4]++; check(listener, 0, 1); listener.r[4]--;
    listener.r[5]++; check(listener, 0, 1); listener.r[5]--;
    listener.r[7]++; check(listener, 0, 1); listener.r[7]--;
    listener.r[14] += 2; check(listener, 0, 1);
    /* Zone 16 Bloated Butcher, reporter's main thread. */
    Cpu hand = {{0x185a9e58, 0, 0x81d85890, 0x10103c10, 0x184fd630, 0x3f,
                 0x184fd630, 0x817a3c80, [13] = 0x10103c40, [14] = 0x810165a5}};
    check(hand, 0, !US_100);
    check(hand, 4, 1);
    hand.r[1]++; check(hand, 0, 1); hand.r[1]--;
    hand.r[6]++; check(hand, 0, 1); hand.r[6]--;
    hand.r[14] += 2; check(hand, 0, 1);
    /* Zone 14 bridge, SwiftUpdate, after the Schism room. */
    Cpu pool = {{0x1c13b0e0, 0, 0x1c13b000, 0xffe, 0x1c13b0e0, 0x16, 0x18,
                 0x16, [13] = 0x603794e0, [14] = 0x814d1931}};
    check(pool, 0, !US_100);
    check(pool, 4, 1);
    pool.r[1]++; check(pool, 0, 1); pool.r[1]--;
    pool.r[4]++; check(pool, 0, 1); pool.r[4]--;
    pool.r[5] ^= 4; check(pool, 0, 1); pool.r[5] ^= 4;
    pool.r[6] += 4; check(pool, 0, 1); pool.r[6] -= 4;
    pool.r[14] += 2; check(pool, 0, 1);
    pool.r[14] = 0; check(pool, 0, 1);
    Cpu transform = {{0x10208000, 0x10103018, 0x10103030, 0, 0x10208000,
                     0x10103030, [13] = 0x10103000, [14] = 0x81130369}};
    uint32_t transform_lr = game_addr("object_transform_lr");
    check(transform, 0, transform_lr != transform.r[14]);
    transform.r[14] = transform_lr;
    check(transform, 0, !transform_lr);
    check(transform, 8, 1);
    transform.r[14] += 2; check(transform, 0, 1); transform.r[14] -= 2;
    transform.r[3] = 1; check(transform, 0, 1); transform.r[3] = 0;
    transform.r[0] = 0; check(transform, 0, 1); transform.r[0] = transform.r[4];
    transform.r[1] += 4; check(transform, 0, 1); transform.r[1] -= 4;
    transform.r[2] += 4; check(transform, 0, 1); transform.r[2] -= 4;
    transform.r[5] += 4; check(transform, 0, 1);
}
"""
cc = os.getenv("CC", "toolchain/llvm-mingw/bin/clang.exe" if os.name == "nt" else "cc")
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / "audio_query.exe"
    for title in ("PCSE00011", "PCSB00115"):
        pack = tomllib.loads(Path("packs", title, "pack.toml").read_text(encoding="utf8"))
        for version, config in pack["versions"].items():
            for hook in ("0x813aa8a8:sh_command_table", "0x813aad06:sh_subcommand_table",
                         "0x81436358:sh_bounds_active", "0x81368c7c:sh_body_callback"):
                assert (hook in config.get("IHOOKS", "").split()) == (title == "PCSE00011" and version == "1.00")
            test = source.replace("CONFIG", '"' + config["GAME_ADDRS"] + '"')
            us101 = title == "PCSE00011" and version == "1.01"
            assert ("0x81293e14:sh_fragment_alloc" in config.get("IHOOKS", "").split()) == us101
            test = test.replace("US_101", str(int(us101)))
            test = test.replace("US_100", str(int(title == "PCSE00011" and version == "1.00")))
            subprocess.run([cc, "-x", "c", "-", "-o", exe], input=test.encode(), check=True)
            subprocess.run([exe], check=True)
            print(title, version, "audio and render callback checks passed")
