"""Generate the kernel initramfs manifest from the pinned Alpine ARM64 release."""
from pathlib import Path
import hashlib, tarfile

archive = Path(__file__).resolve().parents[2] / 'alpine-minirootfs-3.25.1-aarch64.tar.gz'
if hashlib.sha256(archive.read_bytes()).hexdigest() != 'ec3045bc27d4fdb0a6f4405f7f8a71058477832225c03f853f062e949d442964':
    raise ValueError('Alpine archive mismatch')
out = Path.cwd() / 'alpine-files'
out.mkdir(exist_ok=True)
extra = {'/etc/passwd': b'mobile:x:1000:1000:Mobile:/home/mobile:/bin/sh\n',
         '/etc/group': b'mobile:x:1000:\n'}
with tarfile.open(archive) as root:
    for i, item in enumerate(root):
        name = '/' + item.name.removeprefix('./')
        if name in ('/.', '/', '/dev', '/sys', '/proc'):
            continue
        mode = f'{item.mode & 0o1777:o} {item.uid} {item.gid}'
        if item.isdir():
            print('dir', name, mode)
        elif item.issym():
            print('slink', name, item.linkname, mode)
        elif item.isfile():
            data = root.extractfile(item).read()
            if name in extra:
                data = data.rstrip(b'\n') + b'\n' + extra.pop(name)
            f = out / str(i)
            f.write_bytes(data)
            print('file', name, f, mode)
        else:
            raise ValueError(name)
if extra:
    raise ValueError('Missing account files')
print('dir /home/mobile 700 1000 1000')
