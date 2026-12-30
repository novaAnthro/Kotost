**English** · [Русский](docs/README.ru.md)

<img src="Resources/Pictures/Kotost.png" width="132" align="right" alt="Project Kotost’ orange cat logo">

# Kotost’ · Linux on Nothing Phone (3)

Kotost’ starts a small Alpine Linux system on a Nothing Phone (3). Touch the screen and you can see where your fingers land. Connect a computer over USB, approve the connection on the phone, and you can type commands that run on the phone.

The goal is a mobile Linux desktop in the spirit of postmarketOS and Droidian. Right now, a hardware test lasts **about 20 seconds** before the phone restarts.

**You can try it without a phone.** The [PC demo](#try-it-on-a-pc) builds Linux and runs it on a virtual machine.

## What does it look like?

![Kotost’ running in QEMU with two simulated touches marked on the screen](Resources/Pictures/qemu.png)

This is a screenshot from QEMU, a program that lets a PC act like an ARM computer. The test simulates two fingers touching the screen, then lifts one finger and finally the other.

| On screen | What it means |
| --- | --- |
| `PID 1` | Linux has started its first program. It draws this screen and handles commands. |
| `Fingers 2` | The driver detected two fingers. The blue squares mark their positions. |
| `X 315 Y 700` | One touch is 315 pixels from the left edge and 700 pixels from the top. |
| `ERR 1` | The simulator deliberately sent one damaged packet. The driver caught it. |
| `USB no UDC` | This virtual machine lacks the phone’s USB controller. A separate test checks the USB connection in software. |

## Try it on a PC

Use an Ubuntu terminal. On Windows, open [Ubuntu through WSL 2](https://learn.microsoft.com/windows/wsl/install). Leave your phone disconnected.

### 1. Run the quick checks

Copy the following commands into Ubuntu. The first two install the tools. The next three download Kotost’ and run small tests of the drivers.

```bash
sudo apt update
sudo apt install git build-essential python3
git clone https://github.com/novaAnthro/Kotost.git
cd Kotost
bash check.sh
```

Look for lines starting with `PASS`. For example, the touch test feeds known coordinates to the driver and checks that it reads them correctly. You can stop here or continue in the same terminal.

### 2. Build Linux and run the demo

Allow several gigabytes of free space. The script downloads Linux and Alpine, checks both downloads, builds the kernel, and starts QEMU twice. One run checks USB and the Alpine shell. The other checks the display and touch input.

```bash
sudo apt install curl ca-certificates xz-utils tar util-linux gcc-aarch64-linux-gnu binutils-aarch64-linux-gnu bc flex bison libssl-dev libelf-dev device-tree-compiler clang lld qemu-system-arm qemu-efi-aarch64 imagemagick
bash prepare.sh
```

The build can be quiet for several minutes. QEMU runs in the background and saves a screenshot. Wait for **`Verified kit`**. Copy the path printed after it, run the next line, and paste the path when prompted.

```bash
read -r -p "Path to kit: " kit
```

```bash
cd "$kit" && sha256sum -c SHA256SUMS
grep -E 'PONG|uid=|ID=alpine|Session closed' "$kit/usb-loopback.log"
convert "$kit/../phone/qemu.ppm" "$HOME/kotost-screen.png"
```

Open `kotost-screen.png` in your Ubuntu home folder. On WSL, run `explorer.exe "$(wslpath -w "$HOME")"` to open that folder in Windows. In the log, `PONG` means the virtual USB device answered, and `ID=alpine` identifies the system that ran the commands.

## How does it work on the phone?

1. **The computer sends a boot image over USB.** The phone holds this file in temporary memory, also called RAM.
2. **Project Silicium starts Linux.** This UEFI boot environment passes control to the kernel along with a description of the phone’s hardware.
3. **The kernel talks to the hardware.** For example, a driver turns signals from the touchscreen into coordinates. The first Linux program displays them.
4. **Alpine provides the command line.** After you approve a shell session by touch, typing `uname -r` on the computer asks the phone to send back its kernel version.
5. **The phone restarts.** Temporary files disappear. On the test device, Android started again.

## What works on real hardware?

| Tested on Nothing Phone (3) | Current limits |
| --- | --- |
| Linux 7.4 boots, displays the Kotost’ logo and shows text | One CPU core and about 434 MiB of RAM |
| Touch input and USB diagnostics | You need a computer to type commands |
| Alpine shell and temporary file access | No persistent storage, networking or graphical desktop |
| Two CPU temperature readings and a timed restart | No full thermal, CPU frequency or charging control |

**For experiments only. Do not flash this project to your phone.** The test device is the Nothing Phone (3), model A024, codename Metroid. Other phones, including the Phone (3a), are untested. Even a temporary boot can hang or leave Android unable to start. The public demo produces no phone boot image. Packaging one requires a separate, compatible Silicium build.

## Where to find things

| Folder | What’s inside |
| --- | --- |
| [BootShim](BootShim) | The first instructions that hand control to Silicium |
| [Common](Common) | UEFI loader, Linux startup program and USB shell |
| [Platforms](Platforms/Nothing/MetroidPkg) | Nothing Phone (3) touchscreen support |
| [Silicon](Silicon/Qualcomm/SM8735Pkg) | Qualcomm SM8735 USB, temperature monitoring and restart code |
| [Resources](Resources) | Board description, kernel settings, artwork, build scripts and tests |
| [tools](tools) | Windows USB client |
| [docs](docs) | Russian guides to the [PC demo](docs/BUILD.md), [system design](docs/SYSTEM.md) and [hardware tests](docs/DEVICE.md) |

## Credits

**Project lead and hardware testing — [@novaAnthro](https://github.com/novaAnthro).** AI-assisted development with Codex for code, log analysis, tests and documentation.

Kotost’ builds on [Linux](https://kernel.org/), [Alpine Linux](https://alpinelinux.org/) and Project Silicium. The build applies local changes to upstream Linux 7.4 for this phone. `Usb7` is the seventh test build. See individual source headers for licensing information.
