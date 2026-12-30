#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""Independent structural checks and QEMU execution through the branch into Mu."""
import hashlib
from pathlib import Path
import socket
import struct
import subprocess
import sys
import tempfile
import time
import zlib
import lzma

HERE = Path(__file__).resolve().parent
FD, X = 0xa7100000, 0xf0000000
digest = lambda b: hashlib.sha256(b).hexdigest()


def check(cond, what):
    if not cond:
        raise ValueError(what)


def parse(img, mu, inputs):
    def u32(off):
        return int.from_bytes(img[off:off+4], 'little')
    n = u32(8)
    check(img[:8] == b'ANDROID!' and u32(40) == 4 and u32(20) == 1584, 'v4')
    check(u32(16) == 0x220001b1 and not any(img[12:16]+img[24:40]+img[44:4096]), 'fields')
    check(len(img) == 4096 + (n+4095)//4096*4096 and not any(img[4096+n:]), 'padding')
    k = img[4096:4096+n]
    check(k[:8] == bytes.fromhex('011000100f000014') and k[56:64] == b'ARMd\0\0\0\0', 'entry')
    check(struct.unpack_from('<6Q', k, 8) == (0,n,2,0,0,0), 'Image header')
    check(digest(mu) == '5d268228b62433a403d27a53337f4b59879f5167d1f34bce1b6d3ab57dcb89b7', 'Mu')
    fd, x = k[512:0x300200], k[0x300200:]
    original = zlib.decompress(mu[4096:],31)[176:]
    def unpack(data):
        h = data[0xe000:0xe030]
        size = int.from_bytes(h[20:23], 'little')
        check(sum(h[:17]+h[18:23])%256 == 0, 'FFS checksum')
        check(int.from_bytes(h[24:27],'little') == size-24, 'section length')
        check(data[0xe000+size:] == b'\xff'*(len(data)-0xe000-size), 'FV padding')
        return lzma.decompress(data[0xe030:0xe000+size],format=lzma.FORMAT_ALONE)
    check(fd[:0xe010]==original[:0xe010] and fd[0xe011:0xe014]==original[0xe011:0xe014]
          and fd[0xe017]==original[0xe017] and fd[0xe01b:0xe030]==original[0xe01b:0xe030], 'FD')
    previous = unpack(original)
    bmp = (HERE/'BootLogo.bmp').read_bytes()
    check(digest(bmp)=='fea21d716cba1dd938dd24e6149c7dbc8882df138d27efd202ab1260b60a7d73', 'Kotost BMP')
    check(unpack(fd)==previous[:6528876]+bmp+previous[6619954:], 'only Silicium BMP may change')
    check(32 < len(x) <= 56*1024**2 and len(x)%16 == 0, 'range')
    check(struct.unpack_from('<4sI16sII', x) == (b'XNUP', len(x)-8,
          b'loader.efi'+bytes(6), len(x)-32, 0), 'directory')
    app = x[32:]
    bmp = (Path(__file__).resolve().parent/'BootLogo.bmp').read_bytes()
    check(bmp not in app, 'duplicate logo in EFI')
    print('PASS Kotost in Silicium only, decompressed FV otherwise identical')
    check(app == (inputs/'loader.efi').read_bytes(), 'EFI bytes')
    for name in ('Image','board.dtb'):
        data = (inputs/name).read_bytes()
        check(app.count(data) == 1, name)
    return k, fd, x


class Remote:
    # Local QEMU GDB stub only, over a private Unix socket.
    def __init__(self, stream):
        self.s = stream

    def recv(self, count):
        buf = bytearray()
        while len(buf) < count:
            data = self.s.recv(count-len(buf))
            check(data, 'QEMU disconnected')
            buf.extend(data)
        return bytes(buf)

    def command(self, msg):
        b = msg.encode()
        self.s.sendall(b'$'+b+b'#'+('%02x'%(sum(b)%256)).encode())
        check(self.recv(2) == b'+$', 'RSP header')
        buf = bytearray()
        while True:
            part = self.s.recv(65536, socket.MSG_PEEK)
            check(part, 'RSP EOF')
            end = part.find(b'#')
            buf.extend(self.recv(len(part) if end < 0 else end))
            if end >= 0:
                break
        check(self.recv(1) == b'#' and int(self.recv(2),16) == sum(buf)%256, 'RSP checksum')
        self.s.sendall(b'+')
        return buf.decode()

    def read(self, base, n):
        content = bytearray()
        for i in range(0, n, 1024):
            count = min(1024, n-i)
            data = self.command(f'm{base+i:x},{count:x}')
            check(len(data) == 2*count, 'RAM read')
            content.extend(bytes.fromhex(data))
        return bytes(content)


def emulate(k, fd, x, bad=False, base=0x80000000):
    with tempfile.TemporaryDirectory() as tmp, socket.socket(socket.AF_UNIX) as s:
        src = Path(tmp)/'Image'
        src.write_bytes(k)
        sock = tmp+'/gdb'
        cmd = ['qemu-system-aarch64','-machine','virt','-cpu','cortex-a76','-m','3G',
               '-nodefaults','-display','none','-S','-gdb','unix:'+sock+',server=on,wait=off',
               '-device',f'loader,file={src},addr={base:#x},cpu-num=0,force-raw=on']
        p = subprocess.Popen(cmd)
        try:
            s.settimeout(10)
            for _ in range(200):
                try:
                    s.connect(sock)
                    break
                except (FileNotFoundError,ConnectionRefusedError):
                    check(p.poll() is None, 'QEMU startup')
                    time.sleep(.015)
            r = Remote(s)
            stop = base + k[:512].index(bytes.fromhex('5f2003d5'))
            for addr in (FD, stop):
                check(r.command(f'Z1,{addr:x},4') == 'OK', 'breakpoint')
            check(r.command('c').startswith(('T05','S05')), 'unexpected trap')
            regs = bytes.fromhex(r.command('g'))
            pc, = struct.unpack_from('<Q',regs,32*8)
            check(pc == (stop if bad else FD), f'unexpected PC {pc:#x}')
            if bad:
                check(r.read(X,64) == bytes(64), 'unexpected XNUP write')
                if base + len(k) <= FD:
                    check(r.read(FD,64) == bytes(64), 'unexpected FD write')
                print('PASS rejected at', hex(pc), 'source', hex(base))
            else:
                check(r.read(FD,len(fd)) == fd and r.read(X,len(x)) == x, 'RAM mismatch')
                print('PASS branch',hex(pc),'FD and XNUP byte-for-byte, XNUP end',hex(X+len(x)))
        finally:
            p.terminate()
            p.wait(timeout=5)


if __name__ == '__main__':
    img, mu = (Path(arg).read_bytes() for arg in sys.argv[1:3])
    inputs = Path(sys.argv[3]) if len(sys.argv)>3 else HERE
    k, fd, x = parse(img,mu,inputs)
    print('PASS Android v4, raw ARM64',len(k),'bytes, XNUP',len(x))
    for name,data in [('boot',img),('FD',fd),('loader.efi',x[32:]),
                      ('Image',(inputs/'Image').read_bytes()),('DTB',(inputs/'board.dtb').read_bytes())]:
        print(name,digest(data))
    for off in (12,40,1580,4096+16,4096+512,4096+0x300204,4096+0x300220,len(img)-1):
        bad = bytearray(img)
        bad[off] ^= 1
        try:
            parse(bytes(bad),mu,inputs)
        except ValueError:
            continue
        raise ValueError(f'accepted corrupt file at {off}')
    print('PASS 8 corrupt containers rejected')
    emulate(k,fd,x)
    broken = bytearray(k)
    broken[0x300204:0x300208] = bytes.fromhex('ffffffff')
    emulate(broken,fd,x,True)
    emulate(k,fd,x,True,0xa7000000)
