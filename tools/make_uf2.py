#!/usr/bin/env python3
"""Pack and verify SAMD21E18A application binaries as TI-84 Plus CE Python UF2 images."""
import hashlib
import json
import pathlib
import struct
import subprocess
import sys

BASE = 0x2000
END = 0x40000
STACK_TOP = 0x20007FF8
BOOT_MAGIC = 0xF01669EF


def pack(src: str, dst: str) -> None:
    b = pathlib.Path(src).read_bytes()
    count = (len(b) + 255) // 256
    assert b and BASE + count * 256 <= END, f"binary too large or empty ({len(b)} bytes)"
    blocks = []
    for i in range(count):
        h = struct.pack("<8I", 0x0A324655, 0x9E5D5157, 0, BASE + i * 256, 256, i, count, 0)
        blocks.append(h + b[i * 256 : (i + 1) * 256].ljust(256, b"\xff") + bytes(220) + struct.pack("<I", 0x0AB16F30))
    pathlib.Path(dst).write_bytes(b"".join(blocks))


def verify_target(elf_path: pathlib.Path, bin_path: pathlib.Path, uf2_path: pathlib.Path) -> dict:
    b = bin_path.read_bytes()
    u = uf2_path.read_bytes()
    sp, reset = struct.unpack_from("<II", b)
    assert sp == STACK_TOP, f"unexpected SP {hex(sp)}"
    assert (reset & 1) and BASE <= reset < BASE + len(b), f"bad reset vector {hex(reset)}"
    assert len(u) % 512 == 0 and len(u) > 0
    blocks = len(u) // 512
    reconstructed = b""
    for i in range(blocks):
        block = u[i * 512 : (i + 1) * 512]
        v = struct.unpack_from("<8I", block)
        assert v == (0x0A324655, 0x9E5D5157, 0, BASE + i * 256, 256, i, blocks, 0), f"bad UF2 block {i}"
        assert struct.unpack_from("<I", block, 508)[0] == 0x0AB16F30
        reconstructed += block[32:288]
    assert reconstructed[: len(b)] == b
    assert len(reconstructed) <= len(b) + 255
    text = subprocess.check_output(["arm-none-eabi-readelf", "-lW", str(elf_path)], text=True)
    for line in text.splitlines():
        if not line.lstrip().startswith("LOAD "):
            continue
        v = line.split()
        va, pa, filesz, memsz = [int(x, 16) for x in v[2:6]]
        if filesz:
            assert BASE <= pa and pa + filesz <= END, (elf_path.name, line)
        assert BASE <= va < END or (0x20000000 <= va and va + memsz <= sp), (elf_path.name, line)
    assert struct.pack("<I", BOOT_MAGIC) in b, "boot magic missing from binary"
    return {
        "bytes": len(b),
        "uf2_blocks": blocks,
        "stack": hex(sp),
        "reset": hex(reset),
        "bin_sha256": hashlib.sha256(b).hexdigest(),
        "uf2_sha256": hashlib.sha256(u).hexdigest(),
    }


def main() -> int:
    if len(sys.argv) >= 4 and sys.argv[1] == "pack":
        pack(sys.argv[2], sys.argv[3])
        return 0
    if len(sys.argv) >= 3 and sys.argv[1] == "verify":
        report = {}
        out_json = None
        args = sys.argv[2:]
        if "--out" in args:
            idx = args.index("--out")
            out_json = pathlib.Path(args[idx + 1])
            args = args[:idx] + args[idx + 2 :]
        for stem in args:
            p = pathlib.Path(stem)
            report[p.name] = verify_target(p.with_suffix(".elf"), p.with_suffix(".bin"), p.with_suffix(".uf2"))
        txt = json.dumps(report, indent=2) + "\n"
        if out_json:
            out_json.write_text(txt)
        print(txt, end="")
        return 0
    print("usage: make_uf2.py pack <in.bin> <out.uf2> | verify [--out report.json] <build/stem>...", file=sys.stderr)
    return 2


if __name__ == "__main__":
    raise SystemExit(main())
