#!/usr/bin/env python3
"""Reads the machine code of the driver (ELF or Mach-O, with its symbols) and follows everything that the real-time functions can call. None may reach a
lock, an allocation, storage of the thread's own, a call whose target isn't known, or a trap, except the traps named below, which can't happen.
SPDX-License-Identifier: MIT

    reach.py <llvm-objdump> <llvm-readelf> <library>"""
import re
import struct
import subprocess
import sys

ROOTS = ["eta_driver_time", "eta_driver_will", "eta_driver_io", "eta_driver_nothing", "eta_driver_one", "eta_driver_unsupported"]
MAY_CALL = re.compile(r"^_*(memcpy|bzero|memset|mach_absolute_time|atomic_(load|store|fetch_add|exchange)_[48])$")
CANT_HAPPEN = {
    # an address inside a mapped piece of memory plus an offset in it: Driver.shared lets no address of 2^56 or more pass
    "etad.shm.Shm.of", "etad.shm.Shm.get", "etad.shm.Shm.set", "etad.shm.Shm.count", "etad.shm.Shm.mark",
    # a division by 0: rate, numer and 1e9 + ppb aren't 0 (Driver.run_timeline looks at the rate, Lap.advance at the product)
    "uint.u128_div_rem_nonzero", "uint.u128_div_rem_u64_nonzero", "uint.limb_inv_norm",
}

objdump, readelf, path = sys.argv[1:4]
image = open(path, "rb").read()
macho = image[:4] == b"\xcf\xfa\xed\xfe"


def run(*args):
    return subprocess.run(args + (path,), capture_output=True, text=True, check=True).stdout


segments = []  # address, length, place in the file
if macho:
    at = 32
    for _ in range(struct.unpack_from("<I", image, 16)[0]):
        kind, size = struct.unpack_from("<II", image, at)
        if kind == 0x19:
            address, _, place, length = struct.unpack_from("<QQQQ", image, at + 24)
            segments.append((address, length, place))
        at += size
else:
    table, count = struct.unpack_from("<Q", image, 32)[0], struct.unpack_from("<H", image, 56)[0]
    for i in range(count):
        kind, _, place, address, _, length = struct.unpack_from("<IIQQQQ", image, table + 56 * i)
        if kind == 1:
            segments.append((address, length, place))


def place(address):
    return next((address - a + p for a, n, p in segments if a <= address < a + n), None)


def site(address):
    """Which Blood function a trap belongs to, and its line: two offsets to text, each from its own place."""
    def text(a):
        p = place(a + struct.unpack_from("<i", image, place(a))[0])
        return image[p:image.index(b"\0", p)].decode()
    return text(address).split(":")[-1], text(address + 8)


names = {}  # of what is outside
if macho:
    part = ""
    for line in run(objdump, "--macho", "--indirect-symbols").splitlines():
        if line.startswith("Indirect symbols for"):
            part = line
        elif "__stubs" in part and (m := re.match(r"^0x([0-9a-f]+)\s+\d+\s+(\S+)", line)):
            names[int(m[1], 16)] = m[2]
else:
    for m in re.finditer(r"^([0-9a-f]+)\s+[0-9a-f]+\s+R_X86_64_(?:GLOB_DAT|JUMP_SLOT)\s+[0-9a-f]+\s+([^@\s]+)", run(readelf, "-r", "-W"), re.M):
        names[int(m[1], 16)] = m[2]

functions, inside = {}, None
for line in run(objdump, "-d", "--no-show-raw-insn").splitlines():
    if m := re.match(r"^([0-9a-f]+) <(.+)>:$", line):
        inside = functions[int(m[1], 16)] = (m[2].removeprefix("_") if macho else m[2], [])
    elif inside and (m := re.match(r"^\s*([0-9a-f]+):\s+(\S+)\s*(.*)$", line)):
        inside[1].append((int(m[1], 16), m[2], m[3]))
start = {n: a for a, (n, _) in functions.items()}

bad, calls, traps, seen, size = [], set(), set(), set(), 0
todo = []
for root in ROOTS:
    if root not in start:
        sys.exit(f"{path}: no {root}: was it linked without its symbols?")
    todo.append(start[root])
while todo:
    function = todo.pop()
    if function in seen:
        continue
    seen.add(function)
    name, code = functions[function]
    end = code[-1][0]
    size += len(code)
    for i, (at, op, args) in enumerate(code):
        where = f"{name} at {at:x}: {op} {args}"
        if op in ("brk", "ud2", "udf", "hlt", "svc", "syscall") or op == "int":
            bad.append("a trap: " + where)
        if "%fs" in args or op == "mrs":
            bad.append("storage of the thread's own: " + where)
        x86_call = op.startswith("call") or op.startswith("jmp")
        if (x86_call and args.startswith("*")) or op.startswith(("blr", "bra", "br\0")):
            # x86 holds the address of a function in a register. ponytail: the last one that was read from the table of names into it, or into
            # one that was copied to it; not every way to get there. The Mac's code calls by name.
            wanted, loads = {args.lstrip("*").split()[0]}, [args]
            if args.startswith("*%"):
                loads = ["nothing"]
                for _, o, a in reversed(code[:i]):
                    source, _, to = a.split("#")[0].rstrip().rpartition(", ")
                    if to in wanted and o == "movq" and "(%rip)" in a:
                        loads = [a]
                        break
                    if to in wanted and o == "movq" and source.startswith("%"):
                        wanted.add(source)
            for load in loads:
                m = re.search(r"\(%rip\).*# 0x([0-9a-f]+)", load)
                outside = names.get(int(m[1], 16)) if m else None
                if outside:
                    calls.add(outside)
                    if not MAY_CALL.match(outside):
                        bad.append(f"calls {outside}: {where}")
                elif not op.startswith("jmp"):
                    bad.append(f"calls something unknown, {load}: {where}")
            continue
        if op == "br":   # a table of jumps inside the function
            continue
        m = re.search(r"(?:^|, |\s)0x([0-9a-f]+)(?: <|$)", args)
        if not m or not (op.startswith(("call", "j", "b.", "cb", "tb")) or op in ("bl", "b")):
            continue
        target = int(m[1], 16)
        if function <= target <= end:
            continue
        if target in names:
            outside = names[target]
        elif target in functions:
            outside = None
        else:
            outside = (re.search(r"<([^>@]+)@plt>", args) or [None, f"something at {target:x}"])[1]
        if outside:
            calls.add(outside)
            if not MAY_CALL.match(outside):
                bad.append(f"calls {outside}: {where}")
            continue
        callee = functions[target][0].lstrip("_")
        if callee.startswith("blood_trap") or callee == "blood_blame":
            if callee == "blood_blame":   # comes before a trap, and says who called
                continue
            record = next((re.search(r"0x([0-9a-f]+)(?: <[^>]*>)?$", a) for _, o, a in reversed(code[max(0, i - 4):i]) if o in ("adr", "leaq")), None)
            whose, line = site(int(record[1], 16)) if record else ("?", "?")
            traps.add(f"{whose} ({line.split('/')[-1]})")
            if whose not in CANT_HAPPEN:
                bad.append(f"can trap, {callee} in {whose} ({line}): {where}")
            continue
        todo.append(target)
print(f"{path.split('/')[-1]}: the real-time functions are {len(seen)} with {size} instructions. They call {', '.join(sorted(c.lstrip('_') for c in calls))}.")
print(f"  Traps that are there and can't happen: {', '.join(sorted(traps)) or 'none'}")
if bad:
    print("\n".join(sorted(set(bad))))
    sys.exit(1)
