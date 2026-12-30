#!/usr/bin/env bash
set -eu
src=$(cd "$(dirname "$0")/../.." && pwd)
flags=(--target=aarch64-pc-windows-msvc -ffreestanding -fno-builtin -fno-stack-protector -mno-stack-arg-probe -O2 -Wall -Werror)
clang "${flags[@]}" -c "$src/Common/Loader/loader.c" -o loader.obj
clang "${flags[@]}" -c "$src/Common/Loader/embed.S" -o embed.obj
lld-link /machine:arm64 /entry:entry /subsystem:efi_application /nodefaultlib /timestamp:0 /out:loader.efi loader.obj embed.obj
