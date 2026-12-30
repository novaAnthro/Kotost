#!/bin/bash
set -euo pipefail
src=$(cd "$(dirname "$0")/../.." && pwd)
logs=$(realpath -m "${1:-.}")
mkdir -p "$logs"
d=$(mktemp -d)
echo "QEMU test directory: $d"
cd "$d"
cp "${TEST_IMAGE:-$src/Image}" Image
mkdir -p esp/EFI/BOOT
opts=(-cpu cortex-a76 -m 512 -smp 1 -nodefaults -device ramfb -display none -bios /usr/share/qemu-efi-aarch64/QEMU_EFI.fd -drive if=none,file=fat:ro:esp,format=raw,id=hd,readonly=on -device virtio-blk-pci,drive=hd)
qemu-system-aarch64 -machine virt,gic-version=3,dumpdtb=virt.dtb "${opts[@]}" -serial null
dtc -q -I dtb -O dtb virt.dtb -o board.dtb
fdtput -t x board.dtb /chosen linux,usable-memory-range 0 42000000 0 1e000000
test "$(fdtget board.dtb / compatible)" = linux,dummy-virt
# Use the physical SPI subtree verbatim. Only the GPIO controller is virtual.
{
    echo '/dts-v1/; /plugin/; &{/} {'
    echo 'tpins: touch-test-gpio { compatible = "metroid,test-gpio"; gpio-controller; #gpio-cells = <2>; };'
    sed -n '/^\s*spi {$/,/^\t};$/p' "$src/Resources/DTBs/metroid.dts"
    echo '};'
} > test.dtso
dtc -@ -I dts -O dtb test.dtso -o test.dtbo
fdtoverlay -i board.dtb -o virt-touch.dtb test.dtbo
cp virt-touch.dtb board.dtb
fdtput board.dtb /spi/touchscreen@0 metroid,simulation
fdtput board.dtb / metroid,simulate-tsens
if [[ ${EFI_ONLY:-0} == 1 ]]; then
    fdtput -r board.dtb /memory@40000000
    fdtput -r board.dtb /pl011@9000000
fi
bash "$src/Resources/Scripts/efi.sh"
cp loader.efi esp/EFI/BOOT/BOOTAA64.EFI
{
    for i in {1..160}; do
        if grep -q 'METROID 3/3' serial.log 2>/dev/null; then break; fi
        sleep .1
    done
    sleep .3
    echo "screendump logo.ppm"
    for i in {1..100}; do
        if grep -q 'Usb7 SIM fingers 2' serial.log 2>/dev/null; then break; fi
        sleep .2
    done
    sleep 1
    echo "screendump screen.ppm"
    sleep 11
    echo quit
} | timeout 35 qemu-system-aarch64 -machine virt,gic-version=3 "${opts[@]}" -serial file:serial.log -monitor stdio >monitor.log 2>&1 || cat monitor.log
head -c 1300 serial.log
tail -c 1350 serial.log
cp serial.log "$logs/qemu.log"
cp logo.ppm "$logs/logo.ppm"
cp screen.ppm "$logs/qemu.ppm"
grep -q "METROID 3/3" serial.log
if [[ ${EFI_ONLY:-0} == 0 ]]; then
    grep -q "Metroid: SLUB first write" serial.log
    grep -q "Run /init as init process" serial.log
    grep -q '/491520K available' serial.log
    grep -q 'Usb7 SIM fingers 2 #0 X 315 Y 700 #3 X 945 Y 2100' serial.log
    grep -q 'Usb7 SIM fingers 1 #0 X 630 Y 1400' serial.log
    grep -q 'Usb7 SIM fingers 0' serial.log
    if [[ ${USB_LOOPBACK:-0} == 1 ]]; then
        python3 - <<'PY'
from pathlib import Path
data=Path('serial.log').read_bytes().replace(b'\r',b'')
dump=data.split(b'BEGIN ACM TEST\n',1)[1].split(b'DONE ACM TEST\n',1)[0]
assert b'PONG Metroid Usb7\nEND Usb7' in dump
assert b'USB configured high-speed' in dump and b'ID 5672' in dump
assert dump.count(b'END Usb7') == 9 and b'Linux version 7.4' in dump
assert b'DONE ACM TEST' in data
assert b'TSENS1 SIM max 36200 mC  mask 3' in dump and b'\n36200\n' in dump
assert b'MemTotal:' in dump and b'EFI descriptors ' in dump and b'EFI descriptors 0 ' not in dump
print('PASS TSENS1 SIM, thermal sysfs, memory and EFI descriptors')
assert b'FW_INIT 4' in dump and b'uid=1000' in dump and b'gid=1000' in dump
assert b'PEAK 2' in dump and b'CONTACT_FRAMES 0 ' not in dump
assert b'ID=alpine' in dump and b'\nkotost\n' in dump and b'Session closed' in dump
assert dump.count(b'PONG Metroid Usb7')==2
print('PASS local hold, uid 1000, ash, write/read RAM, exit and diagnostic reconnect')
print('PASS CDC ACM: ttyACM0 -> dummy_hcd -> ttyGS0 -> ping, status, dmesg -> ttyACM0')
PY
    fi
    echo 'PASS FT3683G simulation -> evdev -> PID 1 (2, 1, 0 contacts)'
fi
