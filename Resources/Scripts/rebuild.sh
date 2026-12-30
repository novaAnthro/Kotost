#!/bin/bash
set -euo pipefail
src=$(cd "$(dirname "$0")/../.." && pwd)
d=$(realpath "$1")
mu=${2:-}
if [[ -n $mu ]]; then mu=$(realpath "$mu"); fi
cd "$src"
export USB_LOOPBACK=1
bash Resources/Scripts/kernel.sh "$d/linux-7.4" "$d/build" > "$d/loop-build.log"
TEST_IMAGE="$d/build/arch/arm64/boot/Image" bash Resources/Tests/test-qemu.sh "$d/loop" > "$d/loop.log"
grep PASS "$d/loop.log"
cp "$d/loop/qemu.log" usb-loopback.log
unset USB_LOOPBACK
bash Resources/Scripts/kernel.sh "$d/linux-7.4" "$d/build" > "$d/phone-build.log"
cp "$d/build/arch/arm64/boot/Image" Image
cp "$d/build/.config" kernel.config
grep -q '^CONFIG_USB_DWC3_GADGET=y' kernel.config
if grep -Eq '^CONFIG_(USB_DUMMY_HCD|USB_ACM|USB_MASS_STORAGE)=y' kernel.config; then exit 1; fi
dtc -I dts -O dtb Resources/DTBs/metroid.dts -o board.dtb
if grep -aq 'metroid,simulation' board.dtb; then exit 1; fi
test "$(fdtget -t x board.dtb /monitor@c229000 reg)" = "0 c229000 0 1ff"
if grep -aq 'metroid,simulate-tsens' board.dtb; then exit 1; fi
grep -q '^CONFIG_THERMAL=y' kernel.config
bash Resources/Scripts/efi.sh
bash Resources/Tests/test-qemu.sh "$d/phone" > "$d/phone.log"
grep PASS "$d/phone.log"
cp "$d/phone/qemu.log" qemu.log
if [[ -n $mu ]]; then
    img="$d/Metroid-Usb7-Linux-7.4.img"
    python3 Resources/Scripts/build.py "$mu" "$img"
    python3 Resources/Scripts/verify.py "$img" "$mu" | tee verify.log
    cp "$img" .
fi
