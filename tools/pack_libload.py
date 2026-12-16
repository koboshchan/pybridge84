#!/usr/bin/env python3
"""Pack a linked base-0 eZ80 ELF (--emit-relocs) + .lib file into a CE LibLoad AppVar (.8xv).

LibLoad v3.1+ AppVar binary specification (verified against LibLoad.8xv):
  [0..1]               0xC0 0xC1 (unrelocated LibLoad AppVar magic)
  [2]                  version (uint8)
  [3 .. 3+2*N-1]       N x uint16 LE export offsets relative to body_start
  [body_start .. +sz]  contiguous loadable image (.text + .rodata + .data + zeroed .bss)
  [+sz .. end-6]       K x uint16 LE relocation offsets relative to body_start
                       (each points to a 24-bit LE address word inside body)
  [end-6 .. end-4]     24-bit LE body_offset (= 3 + 2*N)
  [end-3 .. end-1]     24-bit LE code_size (= sz)
"""
from __future__ import annotations

import argparse
import re
import struct
import subprocess
import sys
from pathlib import Path

SHT_SYMTAB = 2
SHT_RELA = 4
SHT_NOBITS = 8
SHF_ALLOC = 0x2
SHN_UNDEF = 0
SHN_ABS = 0xFFF1

# binutils z80/ez80 ELF relocation types
R_Z80_8_PCREL = 2
R_Z80_24 = 5


def parse_lib_descriptor(lib_path: Path) -> tuple[str, int, list[str]]:
    lib_name = None
    lib_ver = None
    exports: list[str] = []
    for raw in lib_path.read_text().splitlines():
        line = raw.split(";", 1)[0].strip()
        if not line:
            continue
        m_lib = re.match(r"^library\s+([A-Za-z0-9_]+)\s*,\s*(\d+)$", line, re.I)
        if m_lib:
            lib_name = m_lib.group(1).upper()
            lib_ver = int(m_lib.group(2))
            continue
        m_exp = re.match(r"^export\s+([A-Za-z0-9_]+)$", line, re.I)
        if m_exp:
            exports.append(m_exp.group(1))
            continue
        raise ValueError(f"Unrecognized line in {lib_path}: {raw!r}")
    if not lib_name or lib_ver is None or not exports:
        raise ValueError(f"Incomplete .lib descriptor: {lib_path}")
    if len(lib_name) > 8 or not (0 <= lib_ver <= 255):
        raise ValueError(f"Invalid library name/version: {lib_name} v{lib_ver}")
    return lib_name, lib_ver, exports


def read_cstr(buf: bytes, off: int) -> str:
    end = buf.index(b"\x00", off)
    return buf[off:end].decode("ascii", errors="replace")


def pack_ti_8xv(var_name: str, payload: bytes, archived: bool = True) -> bytes:
    """Wrap raw AppVar data bytes in a standard TI-84 Plus CE .8xv file."""
    var_data = struct.pack("<H", len(payload)) + payload
    name_field = var_name.encode("ascii")[:8].ljust(8, b"\x00")
    flag = 0x80 if archived else 0x00
    # 17-byte TI-83+/84+CE variable header entry (hdr_size = 13 = 0x000D)
    entry_hdr = struct.pack("<HHB8sBBH", 0x000D, len(var_data), 0x15, name_field, 0x00, flag, len(var_data))
    data_section = entry_hdr + var_data
    checksum = sum(data_section) & 0xFFFF
    comment = b"CE LibLoad library AppVar".ljust(42, b"\x00")
    file_hdr = b"**TI83F*\x1a\x0a\x00" + comment + struct.pack("<H", len(data_section))
    return file_hdr + data_section + struct.pack("<H", checksum)


def build_libload_payload(elf_bytes: bytes, exports: list[str], lib_ver: int) -> tuple[bytes, dict]:
    if elf_bytes[:4] != b"\x7fELF" or elf_bytes[4] != 1 or elf_bytes[5] != 1:
        raise ValueError("Expected 32-bit little-endian ELF")

    (
        _e_type, _e_machine, _e_version, _e_entry, _e_phoff, e_shoff,
        _e_flags, _e_ehsize, _e_phentsize, _e_phnum, e_shentsize, e_shnum, e_shstrndx
    ) = struct.unpack_from("<HHIIIIIHHHHHH", elf_bytes, 16)

    sections = []
    for i in range(e_shnum):
        sh = struct.unpack_from("<IIIIIIIIII", elf_bytes, e_shoff + i * e_shentsize)
        sections.append({
            "idx": i,
            "name_off": sh[0],
            "type": sh[1],
            "flags": sh[2],
            "addr": sh[3],
            "offset": sh[4],
            "size": sh[5],
            "link": sh[6],
            "info": sh[7],
            "align": sh[8],
            "entsize": sh[9],
        })

    shstr = elf_bytes[sections[e_shstrndx]["offset"]: sections[e_shstrndx]["offset"] + sections[e_shstrndx]["size"]]
    for s in sections:
        s["name"] = read_cstr(shstr, s["name_off"])

    # Build contiguous loadable body starting at 0x000000 (including zero-filled SHT_NOBITS .bss)
    alloc_secs = [s for s in sections if (s["flags"] & SHF_ALLOC) and s["size"] > 0]
    if not alloc_secs:
        raise ValueError("No SHF_ALLOC sections in ELF")
    min_addr = min(s["addr"] for s in alloc_secs)
    if min_addr != 0:
        raise ValueError(f"Expected base address 0x000000, got 0x{min_addr:06X}")
    code_size = max(s["addr"] + s["size"] for s in alloc_secs)
    if code_size >= 0x10000:
        raise ValueError(f"Library body too large for 16-bit LibLoad offsets: {code_size} bytes")

    body = bytearray(code_size)
    alloc_indices = set()
    for s in alloc_secs:
        alloc_indices.add(s["idx"])
        if s["type"] != SHT_NOBITS:
            raw = elf_bytes[s["offset"]: s["offset"] + s["size"]]
            body[s["addr"]: s["addr"] + s["size"]] = raw

    # Parse symbol table
    sym_secs = [s for s in sections if s["type"] == SHT_SYMTAB]
    if len(sym_secs) != 1:
        raise ValueError("Expected single SHT_SYMTAB section")
    sym_sec = sym_secs[0]
    str_sec = sections[sym_sec["link"]]
    strtab = elf_bytes[str_sec["offset"]: str_sec["offset"] + str_sec["size"]]

    symbols = []
    sym_by_name: dict[str, dict] = {}
    n_syms = sym_sec["size"] // 16
    for i in range(n_syms):
        st_name, st_value, st_size, st_info, st_other, st_shndx = struct.unpack_from(
            "<IIIBBH", elf_bytes, sym_sec["offset"] + i * 16
        )
        name = read_cstr(strtab, st_name) if st_name else ""
        sym = {
            "idx": i,
            "name": name,
            "value": st_value,
            "size": st_size,
            "bind": st_info >> 4,
            "type": st_info & 0xF,
            "shndx": st_shndx,
        }
        symbols.append(sym)
        if i > 0 and st_shndx == SHN_UNDEF and name:
            raise ValueError(f"Undefined symbol in linked library ELF: {name}")
        if name and st_shndx != SHN_UNDEF:
            sym_by_name[name] = sym

    # Resolve exported function offsets
    export_offsets: list[int] = []
    for exp in exports:
        sym = sym_by_name.get(f"_{exp}") or sym_by_name.get(exp)
        if not sym:
            raise ValueError(f"Exported symbol {exp!r} (_{exp}) not found in ELF")
        if sym["shndx"] not in alloc_indices:
            raise ValueError(f"Exported symbol {exp!r} is not in an alloc section (shndx={sym['shndx']})")
        if not (0 <= sym["value"] < code_size):
            raise ValueError(f"Exported symbol {exp!r} out of range: 0x{sym['value']:X}")
        export_offsets.append(sym["value"])

    # Collect 24-bit relocations whose targets move with the library body
    reloc_offsets: set[int] = set()
    skipped_abs = 0
    for s in sections:
        if s["type"] != SHT_RELA:
            continue
        target_sec = sections[s["info"]]
        if not (target_sec["flags"] & SHF_ALLOC):
            continue
        n_rel = s["size"] // 12
        for i in range(n_rel):
            r_offset, r_info, r_addend = struct.unpack_from("<III", elf_bytes, s["offset"] + i * 12)
            if r_addend & 0x80000000:
                r_addend -= 0x100000000
            sym_idx = r_info >> 8
            r_type = r_info & 0xFF
            sym = symbols[sym_idx]

            if sym["shndx"] == SHN_ABS:
                skipped_abs += 1
                continue
            if r_type == R_Z80_8_PCREL:
                continue
            if r_type != R_Z80_24:
                raise ValueError(
                    f"Unsupported relocation type {r_type} at {target_sec['name']}+0x{r_offset:X} "
                    f"against {sym['name']!r} (shndx={sym['shndx']})"
                )
            if sym["shndx"] not in alloc_indices:
                raise ValueError(
                    f"Relocation at {target_sec['name']}+0x{r_offset:X} targets non-alloc section "
                    f"for symbol {sym['name']!r} (shndx={sym['shndx']})"
                )

            patch_off = target_sec["addr"] + r_offset
            if patch_off + 3 > code_size:
                raise ValueError(f"Relocation offset 0x{patch_off:X} exceeds code_size 0x{code_size:X}")
            expected_val = (sym["value"] + r_addend) & 0xFFFFFF
            actual_val = body[patch_off] | (body[patch_off + 1] << 8) | (body[patch_off + 2] << 16)
            if actual_val != expected_val:
                raise ValueError(
                    f"Relocation value mismatch at 0x{patch_off:X}: ELF bytes=0x{actual_val:06X}, "
                    f"sym+addend=0x{expected_val:06X} ({sym['name']}+{r_addend})"
                )
            reloc_offsets.add(patch_off)

    sorted_relocs = sorted(reloc_offsets)
    body_offset = 3 + 2 * len(export_offsets)

    payload = bytearray()
    payload += b"\xC0\xC1"
    payload.append(lib_ver)
    for off in export_offsets:
        payload += struct.pack("<H", off)
    payload += body
    for roff in sorted_relocs:
        payload += struct.pack("<H", roff)
    payload += struct.pack("<I", body_offset)[:3]
    payload += struct.pack("<I", code_size)[:3]

    stats = {
        "version": lib_ver,
        "exports": len(export_offsets),
        "body_offset": body_offset,
        "code_size": code_size,
        "relocs": len(sorted_relocs),
        "skipped_rom_abs": skipped_abs,
        "payload_size": len(payload),
    }
    return bytes(payload), stats


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--elf", required=True, type=Path, help="Linked base-0 eZ80 ELF (--emit-relocs)")
    ap.add_argument("--lib", required=True, type=Path, help="Path to .lib export descriptor")
    ap.add_argument("--out-8xv", required=True, type=Path, help="Output .8xv path")
    ap.add_argument("--out-bin", type=Path, help="Optional raw AppVar payload output path")
    ap.add_argument("--convbin", type=Path, help="Optional CEdev convbin executable for cross-verification")
    args = ap.parse_args()

    lib_name, lib_ver, exports = parse_lib_descriptor(args.lib)
    payload, stats = build_libload_payload(args.elf.read_bytes(), exports, lib_ver)

    if args.out_bin:
        args.out_bin.parent.mkdir(parents=True, exist_ok=True)
        args.out_bin.write_bytes(payload)

    args.out_8xv.parent.mkdir(parents=True, exist_ok=True)
    if args.convbin and args.convbin.exists():
        raw_tmp = args.out_8xv.with_suffix(".raw.tmp")
        raw_tmp.write_bytes(payload)
        try:
            subprocess.run(
                [
                    str(args.convbin),
                    "-j", "bin",
                    "-k", "8xv",
                    "-r",
                    "-n", lib_name,
                    "-i", str(raw_tmp),
                    "-o", str(args.out_8xv),
                ],
                check=True,
                stdout=subprocess.DEVNULL,
            )
        finally:
            raw_tmp.unlink(missing_ok=True)
    else:
        args.out_8xv.write_bytes(pack_ti_8xv(lib_name, payload, archived=True))

    # Self-verify generated .8xv wrapper
    x8v = args.out_8xv.read_bytes()
    assert x8v[:8] == b"**TI83F*", "Bad .8xv magic"
    assert x8v[59] == 0x15, "Expected AppVar type 0x15"
    assert x8v[60:68].rstrip(b"\x00").decode("ascii") == lib_name, "AppVar name mismatch"
    assert x8v[69] == 0x80, "Expected archived flag 0x80"
    inner_len = struct.unpack_from("<H", x8v, 72)[0]
    assert inner_len == len(payload) and x8v[74:-2] == payload, "Payload mismatch inside .8xv"
    assert (sum(x8v[55:-2]) & 0xFFFF) == struct.unpack_from("<H", x8v, len(x8v) - 2)[0], "Bad .8xv checksum"

    print(
        f"[pack_libload] {lib_name}.8xv v{lib_ver}: file={len(x8v)}B payload={stats['payload_size']}B "
        f"code={stats['code_size']}B exports={stats['exports']} relocs={stats['relocs']} "
        f"(rom_abs={stats['skipped_rom_abs']})"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
