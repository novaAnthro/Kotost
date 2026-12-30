#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""Build the RAM-only Android v4 test image in a new file."""
import argparse
from hashlib import sha256
from pathlib import Path
from struct import pack, pack_into, unpack_from
from subprocess import run
from tempfile import TemporaryDirectory
import zlib
import lzma

HERE = Path(__file__).resolve().parents[2]
BASE = '5d268228b62433a403d27a53337f4b59879f5167d1f34bce1b6d3ab57dcb89b7'
MAX_XNUP = 0xf3800000 - 0xf0000000
PAGE = 4096


def require(test, why):
    if not test:
        raise ValueError(why)


def firmware(base):
    require(sha256(base).hexdigest() == BASE, 'Not the expected XNUP-capable Mu build')
    n, = unpack_from('<I', base, 8)
    z = zlib.decompressobj(31)
    raw = z.decompress(base[PAGE:PAGE+n])
    require(z.eof and z.unused_data.startswith(bytes.fromhex('d00dfeed')), 'Bad Mu layout')
    require(len(raw) == 176 + 0x300000, 'Unexpected FD size')
    # Pinned Mu: final FFS file is an LZMA GUID-defined FV section.
    fd = bytearray(raw[176:])
    start = 0xe000
    header = bytearray(fd[start:start+48])
    end = start + int.from_bytes(header[20:23], 'little')
    require(header[17:20] == b'\xaa\x0b\x00' and not fd[end:].strip(b'\xff'), 'FFS layout')
    volume = lzma.decompress(fd[start+48:end], format=lzma.FORMAT_ALONE)
    pos = 6528876
    old = volume[pos:pos+91078]
    logo = (HERE/'Resources/Pictures/BootLogo.bmp').read_bytes()
    require(sha256(old).hexdigest() == 'daf81fcaaae58853f9fa0e8a5fdaec7f44b1ba1d7596ebb7f329ceaa84afd6b8', 'Silicium BMP')
    require(len(logo)==len(old) and logo[:34]==old[:34], 'Kotost BMP layout')
    require(volume[pos-11:pos-8]==b'\xaa\x02\x00', 'Logo FFS checksum mode')
    volume = volume[:pos] + logo + volume[pos+len(old):]
    stream = lzma.compress(volume, format=lzma.FORMAT_ALONE,
                           filters=[dict(id=lzma.FILTER_LZMA1, dict_size=1<<24, nice_len=128)])
    stream = stream[:5] + len(volume).to_bytes(8,'little') + stream[13:]
    size = len(stream)+48
    require(start+size <= len(fd), 'No space for branded FV')
    header[20:23] = size.to_bytes(3,'little')
    header[24:27] = (size-24).to_bytes(3,'little')
    header[16] = (-sum(header[:16]+header[18:23])) & 255
    return bytes(fd[:start]+header+stream).ljust(len(fd), b'\xff')


def payload(app, kernel, tree):
    for data in (app, kernel):
        off, = unpack_from('<I', data, 60)
        require(data[:2] == b'MZ' and data[off:off+6] == b'PE\0\0\x64\xaa'
                and unpack_from('<H', data, off+24)[0] == 0x20b
                and unpack_from('<H', data, off+92)[0] == 10, 'Expected ARM64 EFI app')
    require(kernel[56:60] == b'ARMd' and app.count(kernel) == 1, 'Linux mismatch')
    require(unpack_from('>II', tree) == (0xd00dfeed, len(tree))
            and b'nothing,metroid\0' in tree and app.count(tree) == 1, 'FDT mismatch')
    require(len(app) % 16 == 0 and len(app)+32 <= MAX_XNUP, 'XNUP size')
    return pack('<4sI16sII', b'XNUP', len(app)+24, b'loader.efi', len(app), 0) + app


def assemble(size):
    with TemporaryDirectory() as tmp:
        obj, out = Path(tmp)/'shim.o', Path(tmp)/'shim.bin'
        run(['aarch64-linux-gnu-as', '--defsym', f'XSIZE={size}', '-o', obj,
             HERE/'BootShim/bootshim.S'], check=True)
        run(['aarch64-linux-gnu-objcopy', '-O', 'binary', '-j', '.text', obj, out], check=True)
        shim = out.read_bytes()
    require(len(shim) == 512 and shim[56:60] == b'ARMd', 'Shim header')
    return shim


def build(base, inputs):
    fd = firmware(base)
    x = payload(*[(inputs/name).read_bytes() for name in ('loader.efi', 'Image', 'board.dtb')])
    kernel = assemble(len(x)) + fd + x
    require(unpack_from('<QQQ', kernel, 8) == (0, len(kernel), 2), 'Wrong Image size')
    header = bytearray(PAGE)
    # Mirror boot_b's version word as a container field only.
    pack_into('<8sIIII4II', header, 0, b'ANDROID!', len(kernel), 0, 0x220001b1,
              1584, 0, 0, 0, 0, 4)
    return bytes(header) + kernel + bytes(-len(kernel) % PAGE)


if __name__ == '__main__':
    p = argparse.ArgumentParser()
    p.add_argument('mu', type=Path)
    p.add_argument('output', type=Path)
    p.add_argument('--inputs', type=Path, default=HERE)
    args = p.parse_args()
    result = build(args.mu.read_bytes(), args.inputs)
    with args.output.open('xb') as f:
        f.write(result)
    require(args.output.read_bytes() == result, 'Write error')
    print(sha256(result).hexdigest(), args.output)
