#!/usr/bin/env bash
set -euo pipefail
src=$(cd "$(dirname "$0")/../.." && pwd)
k=$(realpath "$1")
out=$(realpath -m "$2")
mkdir -p "$out"
cd "$out"
export ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu-
opts=()
if [[ ${USB_LOOPBACK:-0} == 1 ]]; then opts+=(-DUSB_LOOPBACK); fi
aarch64-linux-gnu-gcc "${opts[@]}" -Os -Wall -Werror -mgeneral-regs-only -ffreestanding -fno-stack-protector -nostdlib -static -no-pie -Wl,--build-id=none -o np3-init -I"$src/Platforms/Nothing/MetroidPkg/Drivers/Touch" "$src/Common/Init/init.c"
printf 'dir /dev 755 0 0\nnod /dev/console 600 0 0 c 5 1\ndir /dev/input 755 0 0\nnod /dev/input/event0 600 0 0 c 13 64\ndir /sys 555 0 0\ndir /proc 555 0 0\nfile /init %s/np3-init 755 0 0\n' "$out" > np3.list
echo 'nod /dev/ttyAMA0 600 0 0 c 204 64' >> np3.list
python3 "$src/Resources/Scripts/alpine.py" >> np3.list
sed "s|@INIT_LIST@|$out/np3.list|" "$src/Resources/Configs/config.fragment" > fragment
if [[ ${USB_LOOPBACK:-0} == 1 ]]; then
    sed -i 's/^CONFIG_USB=n$/CONFIG_USB=y/' fragment
    printf 'CONFIG_USB_DUMMY_HCD=y\nCONFIG_USB_ACM=y\n' >> fragment
fi
make -s -C "$k" O="$out" KCONFIG_ALLCONFIG="$out/fragment" allnoconfig
grep -E 'CONFIG_(EFI|FB|FRAMEBUFFER_CONSOLE|SERIAL_EARLYCON|INITRAMFS|CMDLINE|ARCH_QCOM|ARM_GIC|BINFMT_ELF|FONT_|VT_CONSOLE)' .config
make -C "$k" O="$out" -j"$(nproc)" Image >build.log 2>&1 || { grep -inE 'error|failed|not found|no such|No rule|cannot' build.log | head -30; exit 1; }
ls -l arch/arm64/boot/Image
