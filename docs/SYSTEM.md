# Как работает Kotost’ — от кнопки питания до команды `id`

[На главную](README.ru.md) · [К сборке](BUILD.md) · [К проверке на телефоне](DEVICE.md)

## Зачем столько компонентов, если мы собираем Linux?

Ядро распределяет память и процессорное время, обслуживает устройства и выполняет системные вызовы программ. Но ядро не содержит само по себе ни команды `ls`, ни оболочки, которая прочитает эту команду. И сначала кто-то должен разместить ядро в памяти и передать ему управление.

В этом проекте за раннюю загрузку отвечает цепочка из BootShim, Silicium и EFI-приложения. За работу с устройствами — Linux. За файлы и команды — минимальная Alpine. За вывод диагностики и запуск сеанса — наша программа `/init`.

```mermaid
flowchart TD
    A[Загрузчик телефона: fastboot boot] --> B[BootShim ARM64]
    B --> C[Silicium UEFI]
    C --> D[loader.efi из XNUP]
    D --> E[Ядро Linux и DTB]
    E --> F[initramfs: /init, PID 1]
    F --> G[Диагностика на экране]
    F --> H[ttyGS0: порт USB]
    H <--> I[Компьютер: COM-порт]
    F -->|подтверждение касанием| J[Alpine ash: mobile]
```

### Три среды, которые легко перепутать

| Среда | Какая команда там уместна | С чем она работает |
|---|---|---|
| Windows, PowerShell | `Get-FileHash`, `fastboot devices` | Файлы ПК, USB-устройства Windows |
| Ubuntu, Bash | `bash prepare.sh`, `dtc`, `make` | Исходный код и эмулятор на ПК |
| Alpine, `ash` | `id`, `uname -r`, `cat /etc/os-release` | Уже запущенная система ARM64 в RAM |

Например, `uname -r` в WSL покажет ядро WSL. Чтобы увидеть `7.4.0-metroid-usb7`, выполните эту команду **в сеансе телефона** или посмотрите вывод автоматического сеанса QEMU.

Для проверки на ПК оставьте второй аргумент [`prepare.sh`](../prepare.sh) пустым. Эмулятор использует EDK2. Описанные ниже упаковка Android Boot и запуск через Silicium относятся только к [варианту для телефона](DEVICE.md).

## 1. Из чего собирается образ

| Исходные данные | Преобразование | Результат |
|---|---|---|
| Linux 7.4 | [`install.py`](../Resources/Scripts/install.py), [`add-touch.py`](../Resources/Scripts/add-touch.py), [`kernel.sh`](../Resources/Scripts/kernel.sh) | Ядро с драйверами платы |
| Архив Alpine ARM64 и [`init.c`](../Common/Init/init.c) | [`alpine.py`](../Resources/Scripts/alpine.py), ARM64 GCC, генератор initramfs ядра | Файлы, встроенные в `Image` |
| [`metroid.dts`](../Resources/DTBs/metroid.dts) | Компилятор `dtc` | `board.dtb` |
| [`loader.c`](../Common/Loader/loader.c), [`embed.S`](../Common/Loader/embed.S), `Image`, DTB | [`efi.sh`](../Resources/Scripts/efi.sh): Clang и LLD | `loader.efi` |
| `Mu-onyx.img`, [`BootLogo.bmp`](../Resources/Pictures/BootLogo.bmp), [`bootshim.S`](../BootShim/bootshim.S), `loader.efi` | [`build.py`](../Resources/Scripts/build.py) | `Metroid-Usb7-Linux-7.4.img` |
| Готовый образ и исходные компоненты | [`verify.py`](../Resources/Scripts/verify.py) | Проверка структуры и размещения в памяти |

[`prepare.sh`](../prepare.sh) создаёт независимую копию исходников в каталоге запуска. [`install.py`](../Resources/Scripts/install.py) меняет **эту** копию Linux, в том числе ранний запуск ARM64, обработчик паники и диагностику SLUB — подсистемы выделения памяти ядра. Патчи привязаны к конкретным строкам 7.4. Если нужного участка нет или он встречается несколько раз, применение останавливается. Не запускайте [`install.py`](../Resources/Scripts/install.py) повторно в том же дереве.

[`add-touch.py`](../Resources/Scripts/add-touch.py) исторически назван в честь сенсора, но сейчас также добавляет наблюдение за событиями USB и задержку инициализации PHY. При обновлении Linux проверяйте обе подсистемы.

### Почему два разных компилятора?

Программы Linux в этом проекте используют формат ELF. Прошивка UEFI ожидает приложение PE/COFF ARM64 с другим соглашением вызовов. Поэтому `aarch64-linux-gnu-gcc` собирает `/init`, а Clang с целью `aarch64-pc-windows-msvc` и `lld-link /subsystem:efi_application` — EFI-приложение. Слово `windows` в этой цели не означает, что мы загружаем Windows.

### Как читать [`config.fragment`](../Resources/Configs/config.fragment)

[`kernel.sh`](../Resources/Scripts/kernel.sh) начинает с `allnoconfig`, то есть просит отключить необязательные возможности и добавить выбранные явно. Kconfig учитывает зависимости. Запрошенная строка может не попасть в результат: для проверки смотрите `kit/kernel.config`.

| Параметр | Практический смысл |
|---|---|
| `CONFIG_EFI_STUB=y` | Ядро можно вызвать как EFI-приложение. |
| `CONFIG_INITRAMFS_SOURCE` | Путь к списку файлов, встраиваемых в ядро при сборке. |
| `CONFIG_MODULES=n` | Нужные драйверы должны быть внутри ядра с самого старта. |
| `CONFIG_BLOCK=n` | Обычный путь к дискам и разделам не используется. |
| `CONFIG_NET=n` | Нет сетевого стека; `apk` не сможет скачать пакеты. |
| `CONFIG_USB_GADGET=y` | Телефон может быть USB-устройством для компьютера. |
| `CONFIG_USB=n` | Отключена роль USB-хоста в варианте для телефона. Это совместимо с Gadget. |
| `CONFIG_INPUT_EVDEV=y` | Программа может читать события касания из `/dev/input/event0`. |
| `CONFIG_PID_NS=y` | Для оболочки создаётся отдельное пространство номеров процессов. |

В строке запуска `rdinit=/init` указывает первую программу, `maxcpus=1` ограничивает ранний запуск одним процессором, `efi=noruntime` отключает обращения к EFI Runtime Services из Linux. `clk_ignore_unused` оставляет неиспользуемые тактовые сигналы включёнными. Эти настройки помогают на раннем этапе порта, но не обеспечивают энергосбережение.

## 2. Что происходит до Linux

### BootShim и XNUP

Файл `.img` использует формат Android Boot v4, потому что его понимает загрузчик телефона. Поле ядра этого контейнера начинается с нашего [bootshim.S](../BootShim/bootshim.S). Его задача — проверить размеры и пересечения, скопировать две области в RAM и передать управление в Silicium.

| Область | Начало | Назначение |
|---|---|---|
| FD | `0xa7100000` | 3 МиБ кода и ресурсов UEFI |
| XNUP | `0xf0000000` | Контейнер `loader.efi`, максимум 56 МиБ |
| Доступная Linux память | `0xbae40000` | Диапазон заканчивается перед `0xd8000000` |

Адреса взяты для этой конкретной реализации. Увеличить доступную RAM простым редактированием цифры нельзя: можно пересечь владения прошивки или гипервизора. XNUP здесь — имя формата, которым пользуется имеющийся загрузчик. Внутри находится загрузчик Linux.

### Почему логотип переехал в Silicium

В Usb5 сначала показывался ресурс Silicium, затем приложение EFI отдельно рисовало Kotost’. Начиная с Usb6 [`build.py`](../Resources/Scripts/build.py) разбирает **копию** строго определённого образа Mu, распаковывает последний LZMA-том, заменяет BMP 300×300, обновляет размеры и контрольную сумму заголовка FFS. Исходный `Mu-onyx.img` остаётся входным файлом.

[`verify.py`](../Resources/Scripts/verify.py) распаковывает результат, сравнивает прежнее и новое содержимое и проверяет отсутствие второго BMP внутри `loader.efi`. Самый ранний экран производителя, который может появляться ещё до Silicium, находится вне этой цепочки.

### EFI и дерево устройств

[`loader.c`](../Common/Loader/loader.c) устанавливает в таблицу EFI адрес DTB, загружает `Image` и передаёт управление EFI stub ядра. Сообщение `METROID 3/3` говорит о попытке запуска. Первое надёжное подтверждение работы ядра — строка `Linux version …`.

В [metroid.dts](../Resources/DTBs/metroid.dts) описано, **какие** устройства существуют. Драйвер на C определяет, **как** с ними работать. Например, у узла `dwc3@a600000` свойство `reg` задаёт область регистров, `interrupts` — линию прерывания, `phys` — ссылку на физический интерфейс. `compatible` помогает ядру подобрать драйвер. Читать итоговое дерево можно прямо из `kit`:

```bash
fdtget board.dtb / model
fdtget board.dtb /usb-handoff@139000/dwc3@a600000 dr_mode
fdtget -t x board.dtb /chosen linux,usable-memory-range
dtc -I dtb -O dts board.dtb -o inspected.dts
```

Первый вывод должен назвать Nothing Phone (3), второй — `peripheral`. Не подставляйте дерево другого устройства из-за похожего названия пакета `onyx`.

## 3. Что происходит после запуска ядра

### Откуда берутся файлы без диска?

[`alpine.py`](../Resources/Scripts/alpine.py) читает проверенный архив `alpine-minirootfs` и создаёт список каталогов, файлов и символических ссылок для генератора initramfs. Добавляется учётная запись `mobile`. Встроенный архив распаковывается в RAM, после чего ядро запускает `/init` из [`init.c`](../Common/Init/init.c). Корневая файловая система — Alpine, а роль первой программы оставлена за нашим монитором.

Монитор монтирует `/dev`, `/proc`, `/sys` и два временных каталога. `/home/mobile` ограничен 16 МиБ, `/tmp` — 8 МиБ. Эти файлы существуют до перезагрузки. `/proc` показывает сведения работающего ядра: например, `cat /proc/meminfo` не читает заранее подготовленный текстовый файл с диска.

### Как ПК получает ответ на `ping`

1. [metroid-usb.c](../Silicon/Qualcomm/SM8735Pkg/Drivers/Usb/metroid-usb.c) и [metroid-usb-seq.h](../Silicon/Qualcomm/SM8735Pkg/Drivers/Usb/metroid-usb-seq.h) проверяют состояние питания, тактирования и сброса. RPMh — механизм отправки запросов ресурсам питания Qualcomm.
2. PHY обслуживает физический сигнал. DWC3 — контроллер USB. На начальном канале EP0 компьютер запрашивает дескрипторы и выбирает конфигурацию.
3. Драйвер Gadget Serial предоставляет интерфейс CDC ACM. Linux получает `/dev/ttyGS0`, Windows — `COM` с назначенным системой номером.
4. [usb-console.h](../Common/Init/usb-console.h) читает команду до конца строки. В ответ приходят `PONG Metroid Usb7` и строка `END Usb7`. `ping` здесь проверяет текстовый протокол, не сеть.
5. Если USB временно не принимает всю порцию данных, программа запоминает позицию. Поэтому длинный `dmesg` не должен останавливать отрисовку и чтение касаний.

### Температура и память в Usb7

[metroid-monitor.h](../Silicon/Qualcomm/SM8735Pkg/Drivers/Monitor/metroid-monitor.h) читает TSENS1 каждые 200 мс. Каналы 9 и 10 относятся к CPU. Температура батареи неизвестна. [tsens-sample.h](../Silicon/Qualcomm/SM8735Pkg/Drivers/Monitor/tsens-sample.h) проверяет бит VALID и преобразует знаковое 12-битное значение в тысячные доли °C. Данные доступны в `/proc/metroid_temp` и тепловой зоне `metroid-cpu`. При достижении 70 °C, отсутствии полной пары показаний 8 секунд подряд или по истечении 20 секунд монитор вызывает `vol3_reset()`. В симуляторе сброс отключён.

После `efi_init()` ядро сохраняет до 256 дескрипторов в `/proc/metroid_map`. В первой строке указано количество сохранённых и обнаруженных записей. В остальных строках база, размер в байтах и атрибуты приведены в шестнадцатеричном виде, тип в десятичном. Команда `memory` передаёт также `/proc/meminfo`. Сверка EFI и карты Android дала около 13,5 ГиБ совпадающих верхних диапазонов после исключения известных резервов. До расширения окна необходимо проверить динамические резервы, доступ из гостевой системы и адресацию DMA контроллера USB.

### Как проверить, что касание дошло до программы

[`metroid-power.h`](../Platforms/Nothing/MetroidPkg/Drivers/Touch/metroid-power.h) отвечает за подготовку питания, [`metroid-gpio.c`](../Platforms/Nothing/MetroidPkg/Drivers/Touch/metroid-gpio.c) — за линии платы. [`metroid-ft.c`](../Platforms/Nothing/MetroidPkg/Drivers/Touch/metroid-ft.c) запрашивает кадры FT3683G по SPI. [`ft-frame.h`](../Platforms/Nothing/MetroidPkg/Drivers/Touch/ft-frame.h) проверяет целостность и разбирает координаты. Через подсистему Linux Input данные попадают в evdev и далее в `/init`.

Важное различие: `ID 5672` подтверждает ответ микросхемы, `VALID` — разбор кадров, `CONTACT_FRAMES` — присутствие контактов, а изменение `Fingers` на экране — получение событий программой. Удержание пальца может дать много кадров; `CONTACT_FRAMES` не является числом отдельных нажатий.

### Кто запускает оболочку

После `shell` программа ждёт снятия всех касаний, затем одного удержания по центру нижней части экрана. [session.h](../Common/Init/session.h) создаёт отдельное пространство PID, сбрасывает дополнительные группы, устанавливает UID/GID 1000 и запускает `/bin/sh -i`. Основной PID 1 продолжает обслуживать экран. При `exit` порт снова переходит в режим диагностики.

## 4. Как искать ошибки

Проверяйте первую неудачную стадию. Если не найден компилятор, разбирать USB ещё рано.

| Симптом | Что проверить |
|---|---|
| `command not found` | Выполните `command -v` с именем программы. Сверьте список зависимостей в README. |
| `sha256sum: FAILED` | Сверьте имя и источник архива. Повреждённый кеш перенесите в другое место и повторите загрузку. Для Mu проверьте ветку и локальные изменения. |
| `Unexpected source or already patched` | Распакуйте чистую 7.4 через [`prepare.sh`](../prepare.sh). |
| Сборка остановилась в `make` | Из `run.*` выполните `grep -inE 'error:\|fatal:\|No rule' build/build.log \| head`. Ищите первую ошибку, а не последнюю строку `Error 2`. |
| Пустой журнал QEMU | Проверьте `qemu-system-aarch64 --version`, файл `/usr/share/qemu-efi-aarch64/QEMU_EFI.fd` и `monitor.log` в каталоге `QEMU test directory` из `loop.log` или `phone.log`. |
| `couldn't find an available UDC` только в `phone/qemu.log` | Ожидаемо: у виртуальной платы нет реального DWC3 Metroid. В `loop/qemu.log` должен пройти обмен через `dummy_hcd`. |
| В оболочке нет команды | Сравните `echo "$PATH"` и `ls /usr/bin`. Пример: Alpine хранит `id` в `/usr/bin`, одного `/bin` недостаточно. |
| QEMU завершился с `signal 15` во время [`verify.py`](../Resources/Scripts/verify.py) | Скрипт останавливает процесс после проверки точки перехода. Ориентируйтесь на последующие `PASS` и код выхода. |

## 5. Какие тесты что доказывают

- [`check.sh`](../check.sh): вычисления, обработка ошибок и переходы состояний без обращения к плате. C-тесты запускаются с AddressSanitizer и UndefinedBehaviorSanitizer.
- [`verify.py`](../Resources/Scripts/verify.py): структура Android v4, совпадение компонентов, отбраковка восьми испорченных контейнеров и выполнение BootShim до входа в Mu. Этот тест не исполняет весь Silicium.
- [`test-qemu.sh`](../Resources/Tests/test-qemu.sh): загружает EFI-приложение с виртуальным DTB под EDK2. [`metroid-sim.c`](../Platforms/Nothing/MetroidPkg/Drivers/Touch/metroid-sim.c) моделирует ответы сенсора. Для виртуального USB [`usb-loopback.h`](../Common/Init/usb-loopback.h) играет роль компьютера и проверяет полный путь команды до оболочки и обратно.
- Реальный A024 нужен для проверки состояний после запуска Silicium, физического USB, сенсора и возврата в Android. [Что записать при таком тесте](DEVICE.md).

### Первичные материалы

[Загрузка ARM64 в Linux](https://docs.kernel.org/arch/arm64/booting.html) · [Устройство initramfs](https://docs.kernel.org/filesystems/ramfs-rootfs-initramfs.html) · [Device Tree](https://docs.kernel.org/devicetree/usage-model.html) · [Linux USB Gadget](https://docs.kernel.org/driver-api/usb/gadget.html) · [Alpine ARM64](https://dl-cdn.alpinelinux.org/alpine/v3.25/releases/aarch64/) · [Исходники сенсора для сопоставления](https://github.com/HELLBOY017/kernel_nothing_sm8735-modules/tree/71d15006af4945a4ff4c8d242ca80cd04a251914/qcom/opensource/touch-drivers/focaltech_tp) · [Драйвер PHY Nothing](https://github.com/NothingOSS/android_kernel_msm-6.6_nothing_sm8735/blob/sm8735/v/mr/drivers/usb/phy/phy-msm-snps-eusb2.c)
