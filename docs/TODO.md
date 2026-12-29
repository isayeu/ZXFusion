План развития ZX Fusion

## Сделано

- [x] ROM DEC_TO_FP literal oracle, 2026-12-29: tokenized TAP с
      `LET A=VAL "..."` строками проходит синтаксический проход ROM без
      QMP-ввода в редактор; trace logger на `PC=0x2695` снимает пять байт с
      calculator stack. Матрица из 36 целых/дробных/E-литералов (округление,
      переход short integer/float, граничные экспоненты) сохранена в
      `tests/data/zx48-dec-to-fp-rom.txt` и проверяется
      `make test-basic-numeric`. Известный DIV-зависимый `1E-20` остаётся в
      открытом DIV-пункте.

- [x] Выборочный verification-проход 2026-12-27: H-06, F-01…F-06, M-11,
      Z-08…Z-20, N-01/N-02/N-06…N-08 подтверждены на свежем образе;
      подробности и журналы `build/full-verification-*.log` записаны в
      `docs/FULL_VERIFICATION_RU.md`. M-регрессии ZXFM и OGG прошли.
      Исправлен конфликт host-forward портов в `test-zx48-input-vm.py`; теперь
      оба сценария joystick и keyboard проходят. Подтверждённые пользователем
      отдельные M/B/G/Z проверки отмечены в `docs/FULL_VERIFICATION_RU.md`,
      но это не означает завершение полного ручного H/K/F/M/B/G/Z/N прогона.

- [x] Отдельные ручные проверки ZXFM, BASIC, DRAW и ZX48, подтверждённые
      пользователем 2026-12-27, внесены в `docs/FULL_VERIFICATION_RU.md`;
      G-01 дополнительно подтверждён снимком запущенного графического холста.
      Полный ручной протокол этим не закрыт.

- [x] Процессы K-05: `PROCS.ELF` запускает `HELLO.ELF` как дочерний процесс,
      после завершения управление возвращается локальной оболочке и следующий
      `HELLO.ELF` запускается штатно. Отдельная VM-регрессия одновременно
      выполняет OpenSSH-команду во время foreground-приложения:
      `make test-process-vm` (`Process lifecycle VM: 1 case passed`,
      2026-12-27).

- [x] Защита K-06: `scripts/test-protection-vm.py` в трёх отдельных VM
      проверяет чтение kernel memory, запись в код приложения и чтение
      unmapped address. Каждый fault завершает только `PROTECT.ELF`, оболочка
      восстанавливается и запускает следующий `HELLO.ELF`; результат
      `Protection VM: 3 cases passed` (2026-12-27).

- [x] Контекст FPU K-07: `make test-fpu-context-vm` собирает свежий
      `FPUTEST.ELF`, запускает его из `/MNT/VDISK` и проверяет точный результат
      `FPU CONTEXT PASS: LAZY FAULT, IRQ, SYSCALL, SLEEP, AVX OFF` через
      debug-log. Результат: `FPU context VM: 1 case passed` (2026-12-27).

- [x] ACPI K-08: `make test-acpi-vm` проверяет `reboot`, повторную загрузку,
      `shutdown` и выход QEMU, а также маркеры ACPI poweroff/reset и HPET.
      Результат: `ACPI power VM: 1 case passed`, две загрузки и HPET 100 Hz
      (2026-12-27).

- [x] Защита K-09: `make test-security-vm` в VM с `-cpu max` подтвердил
      включение SMEP и SMAP, доступ syscall к пользовательскому буферу и
      штатное завершение `HELLO.ELF` без `user fault recovered`.
      Результат: `Security VM: 1 case passed` (2026-12-27).

- [x] Аргументы и окружение K-10: `make test-args-vm` проверяет запуск
      `ARGS.ELF` с `alpha beta`, чтение argv/env через ABI и отчёт
      `/HOME/ARGS.TXT`. Получены argv `/usr/bin/args.elf`, `alpha`, `beta` и
      env `HOME=/HOME`, `PATH=/USR/BIN`, `USER=zx`; результат
      `Process argv/env VM: 1 case passed` (2026-12-27).

- [x] Process slots K-11: `make test-process-slots-vm` запускает `SLOTS.ELF`
      и семь дочерних `HELLO.ELF`, подтверждая занятость всех восьми слотов и
      корректное освобождение после завершения. Результат:
      `Process slots VM: 1 case passed` (2026-12-27).

- [x] Process control K-12: `make test-wait-vm` проверяет `wait/join`, статусы
      выхода 7 и 9, ожидание любого ребёнка, `kill` спящего ребёнка,
      подтверждение статуса убийства и ошибочный wait. Результат:
      `Process wait/kill VM: 1 case passed` (2026-12-27).

- [x] Приоритеты K-13: `make test-priority-vm` проверяет default priority,
      изменение приоритета себя и прямого ребёнка, наследование и отказ на
      недопустимом значении. Результат: `Process priority VM: 1 case passed`
      (2026-12-27).

- [x] Локальные PTY K-14: `make test-pty-vm` проверяет создание PTY обычным
      процессом, вывод и ввод дочернего процесса, ожидание статуса 7 и
      закрытие PTY. Результат: `Local PTY VM: 1 case passed` (2026-12-27).

- [x] K-15…K-18: пользовательский heap, IPC-каналы, stack/heap/image ASLR с
      guard page и stack canary проверены в VM. Регрессии
      `test-heap-vm`, `test-ipc-vm`, `test-aslr-vm`, `test-ssp-vm` дали
      соответственно `User heap VM`, `IPC channel VM`, `Stack ASLR VM` и
      `Stack canary VM: 1 case passed` (2026-12-27).

- [x] K-19…K-25: текстовые виртуальные консоли, stream pipes, shared memory,
      capability masks, per-handle rights, capability handle transfer и
      kernel audit ring проверены в VM. Регрессии `test-console-vm`,
      `test-pipe-vm`, `test-shm-vm`, `test-cap-vm`, `test-rights-vm`,
      `test-handle-transfer-vm`, `test-audit-vm` дали по одному passed
      case (2026-12-27).

- [x] K-26…K-27: восемь загрузок подтвердили kernel KASLR (8 различных баз,
      `Kernel KASLR VM: 1 case passed`), а `docs/CPU_FEATURES.md` содержит
      fallback-описания NX, SMEP, SMAP, RDRAND, HPET/PIT, AVX/XSAVE и LA57;
      ссылки присутствуют в README и ARCHITECTURE (2026-12-27).

- [x] Локальный shell line editor: Backspace, Delete, Home/End, стрелки и
      Tab-комплектация команд/файлов работают через общий `zx_tty` editor;
      уникальное совпадение получает разделитель, а shell нормализует его
      перед dispatch. `scripts/test-console-line-editor-vm.py` сравнивает
      результаты отредактированных команд с прямым вводом в свежей VM.

- [x] Per-console user-space shell, первый срез: kernel-shell команда `ushell`
      запускает постоянный `USHELL`, привязанный к активной консоли.
      Переключение консолей сохраняет экран, cwd, transcript и foreground
      child; неактивные процессы консоли приостанавливаются и возобновляются
      при возврате. `scripts/test-console-shell-vm.py` проверяет две
      независимые сессии USHELL, переключение во время ZXFM и выход.
- [x] USHELL обрабатывает цепочки дочерних запусков: `ZX_SYS_TAKE_CHAIN`
      отдаёт ожидающий запрос BASIC/ZX48/PLAYWAV/ZXFM, а `USHELL` запускает
      следующего ребёнка и перерисовывает transcript один раз в конце.
      `zx_chdir` синхронизирует cwd консоли, чтобы дочерние приложения
      наследовали каталог, выбранный в USHELL.
      `scripts/test-ushell-chain-vm.py` проверяет
      `USHELL -> ZXFM -> BASIC -> ZXFM -> USHELL`.
- [x] Перевести все kernel-shell приложения на общий per-console foreground
      manager: запуск стал асинхронным, приложения сохраняют экран и
      приостанавливаются вместе с консолью, а цепочки
      `ZXFM -> BASIC/ZX48/PLAYWAV -> ZXFM` обрабатываются main-loop service.
      `scripts/test-console-app-vm.py` проверяет переключение во время ZXFM,
      запущенного напрямую из shell.
- [x] Добавить Linux-подобный запуск программ из `/USR/BIN` по имени:
      kernel shell и `USHELL` разрешают `zx48`, `ushell`, `args` и другие
      имена без полного пути и с аргументами. `USHELL` запускает внешние
      приложения через обычный child, ждёт их, сбрасывает graphics/console
      state и перерисовывает transcript; тест проверяет bare-name, `run`,
      аргументы и возврат из ZXFM.
- [x] Добавить первый user-space shell: opt-in `USHELL.ELF` с файловыми
      командами, общим readline helper и тестом `scripts/test-ushell-vm.py`.
      Kernel shell остаётся shell по умолчанию и запускает приложения.
- [x] Перевести локальную консоль на per-console `zx_tty` input/output path:
      каждая из трёх консолей владеет `zx_tty`, клавиатурные события попадают
      в её input queue, а текстовый вывод приложений проходит через output
      queue перед отрисовкой и записью в line history; shell разбирает ввод
      через общий line editor. Базовый ANSI CSI-разбор (`ESC[2J`, `ESC[K` и
      безопасное игнорирование SGR/прочих CSI) выполняется в локальном
      TTY-пути. Перед каждой прокруткой полный 32x24 cell-снимок добавляется в
      PMM-backed историю консоли; первый PageUp показывает последний снимок,
      PageDown восстанавливает live-screen. История растёт до исчерпания PMM;
      освобождение старых узлов требует будущего page allocator.
- [x] Вынести общий TTY core: `src/kernel/tty.[ch]` с input/output rings,
      line editor/echo; `zx_pty` теперь содержит `zx_tty`, локальная консоль
      использует общий line editor. Добавлен host-тест `make test-tty-editor`.
- [x] Вынести сторонние Spectrum-ассеты в optional external corpus: ROM-образы,
      игры, аудио, +3-диски и golden-кадры находятся в игнорируемом `external/`,
      `scripts/run-qemu.sh` подмешивает `external/vdisk`, а тесты при отсутствии
      файлов печатают `SKIP`. В core `vdisk/` остались только проектные и
      сгенерированные фикстуры.
- [x] Реализовать корректную модель Q для SCF/CCF и аппаратных X/Y-флагов.
- [x] Исправить MEMPTR/WZ, флаги block-I/O, дублирующиеся IM и undefined ED-NOP.
- [x] Прогнать все шесть suites `z80test` и interrupt-регрессии.
- [x] Прогнать host-side TAP-регрессии и прямую загрузку реальных TAP в VM.
- [x] Добавить `ZXDIAG.TAP`, `ZQLOAD48.TAP`, `ZQLOAD128.TAP` и записать
      источники и лицензии в `external/README.md`.
- [x] Добавить FAT16 LFN lookup с сохранением коротких 8.3-имён.
- [x] Добавить `test-z80-memory-wait` для адресов callback и учёта `cyc`/`bus_cyc`.
- [x] Разнести фазовый счётчик по M-циклам: opcode fetch — 4T, data cycle — 3T;
      регрессия фиксирует фазы `0,4,7,10`.
- [x] Учесть внутренние T-state в `INC/DEC (HL)`, CB-операциях над `(HL)` и
      DDCB-записях, а также индексированных DD/FD-записях.
- [x] Учесть bus-idle интервалы block memory/I/O: `LDI/LDD` — 2T перед записью,
      `INI/IND` — 4T после I/O перед записью RAM.
- [x] Учесть acknowledge-интервалы NMI и IM1/IM2: bus phase проходит 5T/7T
      acknowledge перед стековыми и векторными memory access.
- [x] Проверить порядок, непрерывность и checksum цепочки FAT16 LFN-слотов.
- [x] Декодировать FAT16 LFN UTF-16 в UTF-8, включая суррогатные пары;
      некорректные UTF-16 последовательности отклоняются.
- [x] Проверить `/VAR/LOG/ZX48.LOG`: чтения TAP завершаются `result=OK`.

- [x] Повторить host-срез `FULL_VERIFICATION_RU` на текущем исходном дереве:
      `test-crypto`, `test-sshd`, `test-basic-numeric`, `test-basic-snake`,
      `test-basic-space`, AY/beeper/PCM, waveform/STC, +2A/+3, timing,
      floating-bus, PLAYWAV, FDC и все шесть наборов `z80test` завершились
      успешно 2026-12-27. Полный VM-срез K/Z/N/M ещё не считается закрытым.

- [x] Повторить расширенный host-срез 2026-12-29: криптография, SSHD, BASIC,
      ZX48 timing/interrupts/+3/FDC/floating bus, все шесть наборов z80test,
      FAT16/LFN, AY/beeper/PCM, waveform/STC, VFS storage и ZX48 FP проходят.
      DIV проверен дополнительно: 650 250 пар экспонент, 1 935 008
      mantissa-class/seed cases, свежие QEMU ROM traces для ADD/MUL/DIV и
      побайтовое сопоставление guard, overflow и zero-divisor snapshots.
      Повторный K VM-срез прошёл, включая image ASLR; детали текущей сборки и
      точный набор запусков внесены в `docs/FULL_VERIFICATION_RU.md`.
      Полный H/K/F/M/B/G/Z/N протокол этим выборочным прогоном не закрыт.

- [x] Сверить фазовые интервалы одиночных block memory/I/O и interrupt
      acknowledge на host-регрессиях; повторные `LDIR/CPIR/INIR/OTIR` требуют
      отдельной raster-sensitive проверки в VM.
- [x] Добавить host-регрессию повторных `LDIR/CPIR/INIR/OTIR`: внутренние 5T
      повторения теперь продвигают `bus_cyc`, а `IND/INDR` учитывают 4T между
      I/O и записью памяти.
- [x] Исправить явное разрешение имён `.ELF` в FAT16 и добавить проверку
      загрузки `SSHD.ELF` и `ZX48.ELF` из собранного системного образа.
- [x] Добавить ROM-independent `BLOCKIO.SNA`: диагностический снимок
      последовательно выполняет `LDIR/CPIR/INIR/OTIR` и оставляет стабильную
      экранную отметку для проверки в ZXFM.
- [x] Проверить `BLOCKIO.SNA` непосредственно в VM через ZXFM: снимок дошёл
      до финальной стадии `OTIR` (экранная рамка этапа 5), без возврата в
      оболочку или ошибки загрузки.
- [x] Добавить независимое ядро AY sample mixer: три tone-канала, раздельные
      tone/noise enable-биты, 17-битный LFSR и envelope level; покрыть его
      host-регрессией `make test-ay-mixer`.
- [x] Добавить компактное Unicode-сопоставление LFN: UTF-8 decode, базовая
      Latin normalization, `ß -> ss`, combining marks и кириллический
      case-folding; покрыть его `make test-fat16-lfn-fold`.
- [x] Расширить LFN-сопоставление греческими буквами, включая tonos и
      diaeresis, и отклонять оборванные UTF-8 последовательности; добавить
      регрессию греческого case-folding в `make test-fat16-lfn-fold`.
- [x] Дополнить кириллический case-folding базовым диапазоном U+0400–U+045F
      (включая Ё, Є, І и Ї) и покрыть его регрессией LFN.
- [x] Добавить проверенные парные регистровые соответствия расширенной
      кириллицы U+0460–U+052F для LFN и покрыть их host-регрессией.
- [x] Устранить искусственный лимит в 126 folded codepoints: LFN lookup
      теперь резервирует место для полного 255-символьного имени и расширения
      `ß -> ss`; добавить регрессию длинного имени.
- [x] Сопоставлять fullwidth Latin A–Z/a–z с ASCII-формами в LFN и добавить
      регрессию имени, введённого fullwidth-клавиатурой.
- [x] Обобщить многосимвольные LFN-fold: `ß -> ss`, `Æ/æ -> ae`,
      `Œ/œ -> oe`, `Ĳ/ĳ -> ij`, `Þ/þ -> th`; добавить регрессию.
- [x] Добавить распространённые Unicode compatibility/case-fold формы
      `ſ -> s`, `K -> k`, `Å -> a` и покрыть их LFN-регрессией.
- [x] Полностью покрыть однозначные ASCII-нормализации Latin Extended-A
      (U+0100–U+017F) компактной таблицей и добавить регрессию специальных
      форм `Đ/đ`, `Ł/ł`, `Ŧ/ŧ`, `ı`.
- [x] Добавить компактную таблицу однозначных canonical-decomposition форм
      Latin Extended-B (U+0180–U+024F) и регрессию для `Ơ/Ư/Ǵ`.
- [x] Добавить таблицу однозначных canonical-decomposition форм Latin Extended
      Additional (U+1E00–U+1EFF) и регрессию для расширенных диакритик.
- [x] Подключить генерируемую полную Unicode-таблицу LFN: `scripts/gen-unicode-fold.py`
      строит для всех Unicode scalar values NFKD + Unicode case-folding с
      многосимвольными расширениями и удалением combining marks; таблица
      компилируется в ядро и покрыта compatibility/supplementary-plane тестами.
- [x] Увеличить лимит UEFI-загрузчика для `KERNEL.BIN` до 2 MiB: полная
      Unicode-таблица увеличила образ ядра выше прежнего лимита 512 KiB.
- [x] Добавить блочный API `zx_ay_mixer_render` с сохранением фазы между
      вызовами и покрыть генерацию PCM-блока в `make test-ay-mixer`.
- [x] Добавить OS-independent PCM sink callback и bounded AY stream renderer;
      покрыть разбиение потока на блоки в `make test-ay-stream`.
- [x] Добавить optional I/O contention callback в Z80 core и подключить ULA
      phase-delay для even-port I/O в ZX48; покрыть `make test-z80-io-wait`.
- [x] Продвинуть `bus_cyc` на полный 4T slot для каждого `IN/OUT` после
      optional I/O wait; обновить проверки `INIR/OTIR` и отдельную I/O
      регрессию фаз.
- [x] Вынести общую ULA contention-фазу в `zx48_ula_contention_delay` для
      memory и I/O callbacks; покрыть границы видимой области, scanline и
      переход через frame в `make test-zx48-timing`.
- [x] Исправить сброс ULA fetch-фазы на каждой scanline: для 128K строка
      занимает 228 T-state и не должна наследовать остаток фазы предыдущей
      строки; добавить проверки начала второй строки.
- [x] Проверить свежий UEFI-запуск после роста `KERNEL.BIN` выше 512 KiB:
      чистые `OVMF_VARS` загружают ядро за один проход, ядро доходит до
      инициализации SSHD, а вход по SSH на порт 2322 отвечает.
- [x] Повторить объединённую регрессию после изменений загрузчика и ULA:
      `test-z80-memory-wait`, `test-z80-block-repeat-wait`, `test-z80-io-wait`,
      `test-zx48-timing`, `test-ay-mixer`, `test-ay-stream` и
      `test-fat16-lfn-fold` проходят.
- [x] Добавить PCI-пробу AC'97 и опциональное устройство `-device ac97` в
      `scripts/run-qemu.sh`: свежая VM подтвердила `NAM=0x6000`, `NABM=0x6400`,
      контроллер получает I/O и bus mastering enable.
- [x] Поднять AC'97 PCM-out DMA ring из ядра: 32 циклических буфера по 4096
      байт, codec rate 44.1 kHz и запуск stream control проверены в VM по
      журналу `AC97 PCM-out DMA ring started (silence)`.
- [x] Добавить bounded `ZX_SYS_PCM_WRITE`/`zx_pcm_write`: user-буфер проверяется
      по mapped range, принимаются блоки до 1024 mono samples, а заполнение
      DMA ring возвращает `0` при backpressure. Syscall собран вместе со всеми
      системными приложениями и загрузка VM остаётся успешной.
- [x] Подключить `ZX48.ELF` к AY mixer/stream: записи AY-регистров синхронизируют
      mixer, а 882 samples на кадр отправляются через `zx_pcm_write`; при
      отсутствии PCM backend автоматически сохраняется PC-speaker fallback.
      Образ собран и свежая VM с AC'97 загрузилась без ошибок.
- [x] Подключить AC'97 completion IRQ: PCI IRQ11 разблокируется через PIC,
      stream status очищается write-one-to-clear, а свежая VM подтвердила
      `AC97 PCM completion IRQ received` без IRQ storm.
- [x] Добавить внешний PCM smoke-test fixture `external/vdisk/PCMTEST.WAV`: CC0,
      44.1 kHz/16-bit stereo, источник и SHA-256 зафиксированы в
      `external/README.md`.
- [x] Сделать ZXFM устойчивым к открытию бинарного PCM-файла: `.WAV` и `.OGG`
      показываются как аудиофикстуры вместо ошибочного `FILE READ FAILED`.
- [x] Добавить `PLAYWAV.ELF` и команду `PLAYWAV`: потоковое чтение WAV,
      проверка PCM 16-bit/44.1 kHz, stereo-to-mono downmix и передача блоков
      через `zx_pcm_write`. В свежей VM команда отработала до
      `PLAYWAV: playback queued`, а debug-log подтвердил `AC97 PCM user samples
      accepted`.
- [x] Сделать AC'97 устройством QEMU по умолчанию для `scripts/run-qemu.sh` и
      принимать необязательный путь после команды `PLAYWAV`; явный запуск
      `PLAYWAV /MNT/VDISK/PCMTEST.WAV` больше не даёт `UNKNOWN COMMAND`.
- [x] Исправить формат AC'97 PCM-out: mono samples из user ABI теперь
      дублируются в 16-bit L/R frames, а размер блока ограничен 1024 samples
      (4096-byte DMA buffer). ABI и размер кадра теперь согласованы; VM
      подтвердила `AC97 PCM user samples accepted`.
- [x] Добавить host-side WAV захват QEMU через
      `ZXFUSION_AUDIO_DRIVER=wav`/`ZXFUSION_AUDIO_WAV` для сравнения реального
      выхода с исходным PCM-файлом. Первый захват имеет формат 44.1 kHz,
      16-bit stereo, но содержит в аудиопотоке байты BDL-дескрипторов и почти
      одну тишину; это зафиксировало оставшийся дефект AC'97 DMA, а не доказало
      корректное воспроизведение.
- [x] Исправить единицы длины AC'97 BDL: контроллер принимает число 16-битных
      PCM-слов, а не байты. Повторный захват содержит ровно 9.345 секунды
      полезного сигнала, оба канала идентичны, в потоке больше нет BDL-байтов;
      остаток записи — ожидаемая задержка и тишина кольцевого буфера.
- [x] Проверить обычный PulseAudio backend после исправления BDL: на текущем
      хосте QEMU выдаёт только предупреждения об optional volume/mute API,
      а PCM на слух воспроизводится корректно. Эти предупреждения относятся к
      host mixer и не меняют данные гостевого PCM-потока.
- [x] Запускать AC'97 поток только после записи первого PCM-дескриптора:
      кольцо больше не проигрывает стартовую тишину до полезного сигнала.
      Повторный WAV-захват дал задержку около 0.276 секунды вместо прежних
      11.3 секунд, а полезный сигнал сохранился на 9.345 секунды.
- [x] Добавить `ZX_SYS_PCM_PENDING` и `ZX_SYS_PCM_STOP`: `PLAYWAV` теперь
      ожидает опустошения AC'97 DMA после записи последнего блока, возвращает
      управление с `PLAYWAV: playback complete` и очищает очередь. Ctrl+C и
      ошибка чтения останавливают поток немедленно; VM-проверка вернула WAV
      после полного drain с задержкой около 0.276 секунды и без BDL-байтов,
      а отдельная SSH-проверка Ctrl+C вернула `playback stopped` и обрезала
      захват примерно на 1.23 секунде.

- [x] Расширить `PLAYWAV` до PCM 8/16/24-bit mono/stereo с частотами
      22.05/44.1/48 kHz. Исправить переполнение буфера для mono 22.05 kHz
      и ограничить каждый syscall 1024 отсчётами. Добавить проверку RIFF,
      block alignment, byte rate, размера данных и коротких чтений.
      `make test-playwav` проверяет 54 сочетания форматов/уровней, stereo
      downmix, частичный приём PCM, backpressure, отмену и повреждённые WAV.
      Новые 8/24-bit форматы проверены на host с настоящим кодом PLAYWAV
      и отдельно в VM, результаты приведены ниже.
- [x] Проверить PCM 8/24-bit и 22.05/48 kHz в VM: четыре сочетания
      mono/stereo, каждое проиграно дважды. Все восемь запусков завершились
      `playback complete`; каналы совпадают, записанные отсчёты совпадают
      с эталоном текущего преобразования (0 различий). Синтетический тон
      длится 0.8 секунды в каждой записи. В конце захвата QEMU может
      отсутствовать часть завершающей тишины; полезный сигнал сохранён.
      Воспроизводимая проверка: `python3 scripts/test-playwav-vm.py`, отчёт
      и записи находятся в `build/pcm-vm-test/`.
- [x] Исправить повторный старт AC'97: PCM STOP сбрасывает аппаратные
      CIV/PIV вместе с программным индексом. Исчезла лишняя пауза около
      0.46 секунды перед вторым файлом; начала тона в захвате — 0.1 и 1.1 с.
      Внутренний драйвер также ограничивает блок размером DMA-буфера.
- [x] Исправить окно и фазу ULA contention: активны только 128 T-тактов
      display-fetch каждой из 192 видимых строк; окно начинается на 48K с
      T=14335 и на 128K с T=14361, а остальная часть строки (border/retrace)
      не создаёт задержек. Границы и фаза покрыты `make test-zx48-timing`.
- [x] Добавить per-scanline border: ZX48 захватывает цвет левого/верхнего/
      нижнего border по строкам и отдельный цвет правого border для каждой
      видимой строки, а ядро рисует его через `ZX_SYS_GFX_BORDER_RASTER`.
- [x] Добавить `RASTER.SNA` (IM2-обработчик, красный border, длинная цепочка
      NOP в contended RAM, синий border) и `scripts/test-zx48-raster-vm.py`.
      VM-кадры стабильно совпадают с независимой timing-моделью (5/5).
- [x] Добавить 63-tap FIR anti-alias фильтр для снижения 48 kHz -> 44.1 kHz,
      линейную интерполяцию для остальных частот и обновить host/VM-эталоны.
      `make test-playwav` проверяет подавление 23 kHz и сохранение passband.
- [x] Передавать путь `PLAYWAV PATH` приложению из shell и ZXFM через
      `ZX_SYS_PLAYWAV_OPEN`/`ZX_SYS_PLAYWAV_TAKE_PATH`; ZXFM открывает `.WAV`
      в PLAYWAV. `scripts/test-playwav-path-vm.py` подтвердил путь в VM.
- [x] Подключить PCI IRQ AHCI (в QEMU — IRQ10) и включить port/global
      interrupts с acknowledge в обработчике. Убран 10-мс `hlt`-таймаут на
      сектор; три подряд VM-прогона `scripts/test-playwav-vm.py` дали
      непрерывные 48 kHz записи без underrun-пауз.
- [x] Учесть внутренние T-states для `CALL/CALL cc/RST/PUSH/PUSH IX/RET cc/
      DJNZ/JR` перед стековыми и последующими bus-доступами; добавить
      `make test-z80-internal-wait` с проверкой фаз contended-стека.
- [x] Добавить `RASTERT.SNA` с `CALL/RST/PUSH/POP/RET/DJNZ/JR`, стеком в
      contended RAM и минимальным ROM (`RET` по вектору 0x38). Режим
      `scripts/test-zx48-raster-vm.py rastert` проверяет границу 5/5.
- [x] Учесть внутренние T-states в `EX (SP),HL/IX` (1T после второго чтения и
      2T после второй записи) и `RLD/RRD` (4T между чтением и записью);
      `RETI/RETN` проверены и не требуют дополнительных циклов. Расширена
      host-регрессия `make test-z80-internal-wait`.
- [x] Добавить 128K-снимки `RASTER128.SNA` и `RASTERT128.SNA`: bank 5 для
      contended-кода/стека, bank 2 для main/IM2, bank 0 в `0xC000`. Режимы
      `scripts/test-zx48-raster-vm.py raster128` и `rastert128` проверяют
      границу 5/5.
- [x] Добавить sub-scanline детализацию левого/правого border: 24 T-выборки
      на сторону для каждой видимой строки, syscall
      `ZX_SYS_GFX_BORDER_RASTER_DETAIL` и диагностику `SUBRAS.SNA` (синий
      переход в середине right-border строки 173). Режим `subras` проверяет
      все 24 выборки сторон и проходит 5/5.
- [x] Добавить full-frame border view (F4): bitmap 3x и 112 px верхнего/
      нижнего border, полный per-T захват всех строк через
      `ZX_SYS_GFX_BORDER_RASTER_FULL`, syscall `ZX_SYS_GFX_SCALE` и
      диагностику `TOPBORDER.SNA`. Режим `topborder` проверяет large-screen
      и full-frame по 5/5, включая переход в середине top-border строки 32.
- [x] Реализовать воспроизведение OGG Vorbis: вендорены Tremor (commit
      `820fb3237ea8`) и libogg (commit `06a5e0262cdc`) с BSD-лицензиями;
      добавлены фиксированный декодер без libm, freestanding shim'ы
      памяти/сортировки, поддержка `.OGG` в `PLAYWAV` и ZXFM. VM-проверка
      `scripts/test-playwav-ogg-vm.py` сравнивает 44.1 kHz mono и 48 kHz
      stereo с эталоном и подтверждает запуск OGG из ZXFM.
- [x] Расширить WAV-часть PLAYWAV: 32-битный integer PCM, 32-битный IEEE
      float и `WAVE_FORMAT_EXTENSIBLE` (PCM/float GUID). Float-сэмплы
      ограничиваются [-1,1], 32-bit PCM берёт знаковое старшее слово.
      `make test-playwav` проверяет 72 сочетания PCM, float/extensible,
      stereo downmix, backpressure, отмену и повреждённые файлы; STC/AY
      stub'ы в host-тесте заодно восстановили его сборку после добавления STC.
      `scripts/test-playwav-vm.py` дополнительно проигрывает 32-битный PCM
      в ВМ (`five formats, ten playbacks`).
- [x] Реализовать единый beeper + AY PCM-микс: захват bit 4 порта `0xFE` на
      точном bus-цикле, 882 выборки на 50 Hz кадр, AC-связь 1-битного DAC и
      суммирование с трёхканальным AY (tone/noise/envelope) в 44.1 kHz PCM для
      AC'97. Исправлен tone-rate AY mixer: теперь `clock/(16*period)` вместо
      прежнего вывода на октаву ниже; добавлен `src/user/beeper_mixer.c`. Без AC'97 сохранён
      одноголосный PC-speaker fallback. Host-проверки: `make test-beeper-mixer`,
      `make test-zx48-audio`, `make test-ay-mixer`; VM-проверка
      `scripts/test-zx48-audio-vm.py` покрывает AUDIOBEP.SNA,
      AY48/128/+2, MIX48/128/+2 и fallback beep/AY (9 кейсов). Диагностики
      генерирует `scripts/make-zx48-audio-demo.py`.
- [x] Добавить аудит TAP и разобрать CHECKSUM в `RTYPE.TAP`: создан
      `scripts/tap-audit.py` с сопоставлением журнала LD-BYTES с блоками;
      подтверждено, что блок 7726 имеет неверную XOR-сумму, а блок 30940
      содержит лишний байт после запрошенных 9030 данных (surplus=1).
      Остальные TAP-фикстуры (SNAKE10, SPACE10, ZZZNAKE, Z80DEMO,
      ZQLOAD48/128, ZXDIAG) проходят `--strict`.
      Добавлены `INPUTJOY.SNA`/`INPUTKEY.SNA` и детерминированный QMP-тест
      `scripts/test-zx48-input-vm.py` для Kempston и профилей Cursor/QAOP
      (2 кейса; генератор `scripts/make-zx48-input-demo.py`). В
      `docs/RTYPE_VM_CHECK.md` описаны причины CHECKSUM, длинное вступление и
      влияние профиля Cursor на прежние наблюдения ввода; `RTYPE.TAP` помечен
      как локальный материал без документированной лицензии.
- [x] Добавить waveform-загрузку для custom EAR: снова доступны явные команды
      `PULSE` (TAP) и `TZX`; direct TAP остаётся быстрым блочным путём.
      Исправлена пауза TAP: она больше не маскирует последний data-фронт, иначе
      ROM терял последний байт блока. Добавлены `tests/zx48-pulse.c`,
      `tests/zx48-pulse-rom.c` (реальный 48K ROM `LD-BYTES` через pulse-engine),
      VM-тест `scripts/test-zx48-pulse-vm.py` (PULSE/TZX; PULSEBAS-кейсы) и фикстуры
      `PULSEBAS.TAP/TZX` с корректным 5-байтовым представлением числа.
      Уточнено, что ROM `LD-BYTES` читает `DE` байт данных и следующий checksum;
      остаток физического TAP-блока остаётся за вызовом и пропускается
      leader-синком, поэтому переносить его в следующий вызов не нужно. Для
      сырого waveform теперь есть PULSE/TZX, поэтому отдельный пункт о
      «потоковом TAP-адаптере» удалён.
- [x] Добавить TAP/TZX с собственным EAR-загрузчиком: сгенерированы
      `EARLOAD.TAP/TZX`. BASIC-программа с autostart загружает CODE-блок через
      ROM и запускает Z80-код, который читает порт FE напрямую; после восьми
      EAR-фронтов он меняет border с синего на зелёный. VM-тест
      `scripts/test-zx48-pulse-vm.py` расширен кейсами `earload-pulse`/
      `earload-tzx` (всего 4 кейса). Waveform по-прежнему стартует на ROM
      LD-BYTES или по F9 — это отмечено в документации; загрузчик в фикстуре
      достигается через обычную ROM-цепочку LOAD.
- [x] Локальный RTYPE fast-start: добавлен
      `scripts/make-rtype-faststart.py`, который через QMP проходит вступление
      игры и сохраняет `build/rtype-faststart/RTYPE_START.SNA` (старт первого
      уровня с кораблём и счётом 0) и `RTYPE_PLAY.SNA` (через 8 секунд после
      загрузки стартового снимка). Игра сама показывает
      `INPUT: QAOP + SPACE`; для ZX48 этому соответствует профиль QAOP (F8×4).
      `RTYPE.TAP` не изменялся, снимки локальные и не входят в публикуемый
      лицензионно чистый корпус. Полный проход и звук остаются открытыми.
- [x] Fuller Audio Box: 48K `.Z80`-снимки с битами 2+6 загружаются; AY
      работает через порты `0x3F`/`0x5F`, joystick через `0x7F`, частота AY
      1.63819 MHz. F6 сохраняет режим; 128K-снимок с Fuller по-прежнему
      отклоняется. Исправлено чтение AY: select-порт возвращает номер
      регистра, data-порт — значение. Тесты расширены в
      `tests/zx48-audio.c` и `tests/zx48-interrupts.c`; добавлен
      `FULLER.Z80` и кейс `fuller` в `scripts/test-zx48-audio-vm.py`
      (частота 409.55 Hz подтверждает Fuller-часы 1.63819 MHz).
- [x] Z80DEMO golden frame: `scripts/test-zx48-golden-vm.py` загружает
      `Z80DEMO.TAP`, `Z80DEMO.SNA`, `Z80DEMO.Z80` и `Z80V3.Z80`, проверяет
      красный border и сравнивает нормализованный кадр 256x192 с
      `tests/fixtures/zx48-golden/Z80DEMO.PPM`; все четыре формата дают
      одинаковый SHA-256, 4 кейса проходят.
- [x] ROM boot conformance: `scripts/test-zx48-rom-vm.py` загружает
      `48.ROM`, `ROM16`, `128.ROM`, `PLUS2.ROM` и `PLUS3.ROM`, ждёт
      стабильный белый border и сравнивает нормализованные boot-экраны с
      `ROM48.PPM`, `ROM128.PPM`, `ROMPLUS2.PPM` и `ROMPLUS3.PPM`; 5 кейсов
      проходят (`ROM16` переиспользует `ROM48.PPM`). Проверка ловит чёрный
      промежуточный кадр между инициализацией ROM и отрисовкой
      приглашения/меню.
- [x] +2A/+3 memory model: добавлен 64-КиБ `PLUS3.ROM`, четыре ROM-банка,
      порты `0x7FFD`/`0x1FFD` и специальные all-RAM конфигурации. Boot-тест
      сверяет экран +3 ROM, host-тест `make test-zx48-plus3` проверяет
      таблицы, а `scripts/test-zx48-plus3-vm.py` прогоняет
      project-owned `PLUS3PG.ROM` с проверкой всех ROM-банков и special
      paging; `make test-zx48-tap-stream` теперь покрывает и +3 LOAD/VERIFY.
      Контроллер диска +3 добавлен отдельно (см. сделанный пункт FDC/DSK ниже).
- [x] +2A/+3 gate-array contention: банки 4–7 считаются contended в любом
      слоте, шаблон `1,0,7,6,5,4,3,2`, окно 129 T, задержка только MREQ
      (I/O и internal cycles не замедляются); 32-T INT pulse +3 и
      FDC-порты `0x2FFD`/`0x3FFD` (FDC не отдаёт floating-bus данные). Границы
      шаблона, банковский маппинг и декодирование портов покрыты
      `make test-zx48-plus3 test-zx48-timing` и golden-тестом +3 ROM; VM-тест
      `python3 scripts/test-zx48-raster-vm.py rasterplus3` также прошёл
      5/5 кадров (повторено после фазовых исправлений Z80 core).
- [x] +2A/+3 `.Z80` snapshots: hardware modes 7/8/13, 55-байтовое расширение
      v3 с `0x1FFD`, сохранение +3 в режиме 7; `.SNA` по-прежнему не
      представляет +3. Host-roundtrip проверяет `make test-zx48-interrupts`,
      VM-сохранение/загрузку — `scripts/test-zx48-plus3-snapshot-vm.py`.
- [x] 16K hardware modifier: `.Z80` v2/v3 с 48K base и Spectaculator bit 7
      загружается как 16K-модель с `0xFF` на верхних 32K и игнорированием
      записей туда; `ROM16` запускает 48K ROM в 16K-режиме, F6 сохраняет bit
      7, F5 `.SNA` из 16K отклоняется. Host-проверка в
      `make test-zx48-interrupts`, VM-диагностика `ZX16K.Z80` в
      `scripts/test-zx48-16k-vm.py`, ROM16 входит в 5 кейсов ROM-теста.
- [x] Floating bus 48K/128K/+2A/+3: 48K/128K сэмплируются на I/O bus cycle,
      а +3 использует retained-bus latch с квалификацией low mirror ports,
      блокировкой paging, обновлением от display fetch и CPU-доступов к home
      RAM banks 4–7; смена display bank сохраняет старое значение до
      следующего fetch. Проверяет `make test-zx48-floating-bus`.
- [x] License-cleared game corpus: добавлен MIT-снимок `ZXDINO.Z80`
      (ZX Dino); `scripts/test-zx48-zxdino-vm.py` проверяет GAME OVER,
      титульный экран, self-playing DEMO и PC-speaker PCM. Golden-сообщения и
      полные кадры лежат в `external/golden/ZXDINO_*.PPM`.
- [x] License-cleared TAP corpus: добавлен MIT-TAP `ZXSNAKE.TAP` (zxSnake);
      `scripts/test-zx48-zxsnake-vm.py` проверяет меню, прохождение QAOP без
      ввода до GAME OVER, возврат в меню и PC-speaker PCM. Golden-кадры:
      `external/golden/ZXSNAKE_MENU.PPM` и `ZXSNAKE_OVER.PPM`.
- [x] STC Sound Tracker: портирован MIT-плеер ReVerieTracker
      (`stcformat`/`stcengine`) в `src/user/stc_player.c`; PLAYWAV играет
      `.STC` через существующий AY-микшер и AC'97, ZXFM открывает их по Enter.
      `STCDEMO.STC` — синтетический эталон; host-тест `make test-stc-player`
      сверяет 100 кадров/14 регистровых записей, VM-тест
      `scripts/test-playstc-vm.py` проверяет shell и ZXFM. ACDC_Variations.stc
      проверен локально вручную.
- [x] Snapshot completeness: потери SNA (tape position, AY, interrupt-delay,
      различие 128K/+2) и Z80 (tape position, audio phase) явно закреплены в
      `docs/ZX48_RUNTIME.md`; AY-состояние сохраняется в `.Z80` для 48K AY,
      Fuller Box, 128K и +2. Host-тест `make test-zx48-interrupts` проверяет
      roundtrip всех 16 AY-регистров и select-регистра для этих четырёх
      режимов вместе с фазой кадра, paging и сжатием RAM.
- [x] ZXFM F4: полноэкранный ASCII-редактор с курсором, прокруткой,
      insert/overwrite, поиском, переходом к строке, сохранением и запросом
      при несохранённых изменениях. Добавлены `PageUp`/`PageDown`/`Insert`
      в keyboard ABI; поддерживаются tab/LF/CRLF, файлы вне `/HOME`
      открываются read-only, бинарные/не-ASCII отвергаются. F4 на `.TAP`
      сохраняет импорт в native BASIC. VM-тест `scripts/test-zxfm-editor-vm.py`
      редактирует `/HOME/EDIT.TXT`, сохраняет и проверяет байты.
- [x] ZXFM: рекурсивное удаление каталогов по F8 с отдельным подтверждением.
      Вложенные файлы и каталоги удаляются через повторное чтение каталога
      малыми пакетами; `/MNT/VDISK` остаётся read-only. Добавлен
      `scripts/test-zxfm-delete-vm.py`, обновлены `docs/ZXFM.md` и M-06.
- [x] ZXFM: агрегатный размер каталога в F9. Рекурсивный обход суммирует
      файлы в подкаталогах; при достижении лимита 512 записей показывается
      `SIZE: UNAVAILABLE`. Добавлен `scripts/test-zxfm-size-vm.py` с
      golden-фрагментом модального окна `SIZE.PPM`.
- [x] Native BASIC: `CAT` выводит текущий VFS-каталог с размерами файлов и
      `DIR`, `MOVE "OLD" TO "NEW"` перемещает файл через VFS; добавлены
      stub-проверки в `make test-basic-numeric`, help и документация.
- [x] SSH shell: `cat` читает файл через VFS handles и потоково отдаёт текст
      в канал без лимита 1400 байт; для больших файлов состояние потока
      обслуживается главным циклом, бинарные файлы по-прежнему отвергаются.
      `sshd-check.py` проверяет потоковый `cat` файла >32 KiB.
- [x] ZXFM: F5/F6 при существующем файле назначения показывают
      `OVERWRITE EXISTING FILE?`; Y заменяет файл, N/ESC пропускает его без
      изменений, каталоги не перезаписываются. Статус считает skipped;
      добавлен `scripts/test-zxfm-overwrite-vm.py`.
- [x] Shell `cp`/`mv` перезаписывают существующий файл назначения через
      `ZX_SYS_COPY_FILE_OVERWRITE`/`ZX_SYS_MOVE_FILE_OVERWRITE`; каталоги и
      копирование/перемещение файла на себя отклоняются. Добавлены проверки в
      `make test-vfs-storage`, `scripts/test-shell-overwrite-vm.py` и
      `scripts/sshd-check.py`.
- [x] SFTP FSETSTAT: добавлены `zx_file_resize` (syscall 97), `vfs_resize` и
      `fat16_resize_file`; рост заполняет новые байты нулями, усечение
      освобождает кластеры, read-only и второй открытый handle отклоняются.
      Host-тест VFS проверяет рост до 40000 байт и усечение до 2 байт;
      `sshd-check.py` отправляет raw SFTP FSETSTAT 50000 -> 20000 байт.
- [x] ZXFM: F10 открывает меню `ACTIONS` (VIEW, EDIT, COPY, MOVE, RENAME,
      NEW DIR, DELETE, INFO, REFRESH, QUIT); стрелки меняют выбор, Enter
      запускает действие, Esc отменяет. Добавлены `ZX_KEY_F10` в keyboard ABI,
      `scripts/test-zxfm-menu-vm.py` и golden `MENU.PPM`.
- [x] ZXFM F3: текстовый предпросмотр читает файл через
      `zx_file_open`/`zx_file_read` порциями и показывает первые 19 строк без
      загрузки всего файла; лимит 256 KiB для просмотра снят. Добавлены
      `scripts/test-zxfm-view-vm.py` и golden `VIEW.PPM`.
- [x] ZXFM editor: F8 Save As запрашивает 8.3-имя в том же каталоге, после
      записи переключает активный путь и спрашивает подтверждение при
      замене другого существующего файла. Добавлен
      `scripts/test-zxfm-saveas-vm.py`.
- [x] ZXFM editor: Ctrl+Z/Ctrl+Y отменяют и повторяют до 256 операций
      вставки, удаления и замены символа; история ведётся на уровне
      символов, курсор и строка пересчитываются после каждой операции.
      Добавлен `scripts/test-zxfm-undo-vm.py`.
- [x] ZXFM editor: Shift+стрелки выделяют текст с жёлтой подсветкой;
      Ctrl+Insert/Shift+Insert/Shift+Delete копируют, вставляют и вырезают
      через буфер до 64 KiB; ввод, Enter, Backspace и Delete заменяют или
      удаляют выделение. Добавлены `ZX_KEY_SHIFT_*`/`ZX_KEY_COPY/CUT/PASTE` и
      `scripts/test-zxfm-selection-vm.py`.
- [x] ZXFM editor: файлы `.BAS` подсвечиваются — ключевые слова жёлтым,
      строки в кавычках голубым, комментарии `REM`/апостроф зелёным; подсветка
      включается по расширению и обновляется после Save As. Добавлены
      `scripts/test-zxfm-syntax-vm.py` и golden `SYNTAX.PPM`.

- [x] BASIC BEEP/PAUSE timing: PIT channel 0 переведён в режим 2, добавлен
      latched sub-tick счётчик и системный вызов `zx_beep_us` (114). `BEEP`
      передаёт дробные секунды в микросекундах, `PAUSE` выравнивается по
      следующей границе 50-Гц кадра. Host-тест проверяет перевод `0.125` в
      125000 мкс, VM-тест `scripts/test-basic-beep-vm.py` измеряет два тона
      вокруг `PAUSE 25` по PC-speaker PCM.
- [x] Перевести SFTP read/write/stat на `zx_file_*` handles и поднять
      reassembly SFTP-пакетов до 64 KiB: `scripts/sshd-check.py` теперь гоняет
      файл >32 KiB через put/ls/get/rename/remove. VFS copy/move уже потоковые
      (`make test-vfs-storage` на 320 KiB), поэтому устаревшие ограничения из
      документации удалены. Заодно исправлены устаревшие маркеры `Commands: help` в SSH-
      интеграции.
- [x] Сеть: DHCP-клиент на этапе загрузки (DISCOVER/OFFER/REQUEST/ACK)
      получает IPv4-адрес, маску, шлюз и DNS; при отсутствии DHCP используется
      статический fallback QEMU `10.0.2.15/24`. Добавлена таблица маршрутов
      on-link/default и выбор next hop для ping/TCP/DNS; shell `net` и
      диагностический статус показывают фактические адреса. Добавлен
      `scripts/test-net-dhcp-vm.py` с пользовательской QEMU-сетью
      `192.168.77.0/24` и проверкой TCP-статуса через hostfwd.
- [x] Shell: Linux-style `ip [-C] a|l|r` и `ping HOST|IPv4` в локальной и SSH
      оболочках. `ip` показывает link/address/route из текущей DHCP/статической
      конфигурации, `ping` разрешает DNS-имена и печатает полученный адрес;
      `-c` принимается и игнорируется. Добавлен syscall `zx_net_get_config`
      (98) и проверки `ip -c a`/`ping` в `scripts/sshd-check.py`.
- [x] Сеть: `/ETC/NETWORK.CFG` (исходник `etc/NETWORK.CFG`) с режимами
      `dhcp`/`static`, полями `address`/`netmask`/`gateway`/`dns`; `static`
      пропускает DHCP, а `dns=` в DHCP-режиме переопределяет только DNS.
      Конфигурация читается после монтирования VFS и до запуска SSH. Добавлен
      `scripts/test-net-config-vm.py` с загрузками static без DHCP и DHCP с
      DNS override.
- [x] Сеть: фоновое продление DHCP-аренды по T1/T2, unicast renew и broadcast
      rebind с повторами, истечение аренды очищает адрес и запускает фоновый
      поиск нового lease. Добавлены `renew_seconds`/`lease_seconds` debug
      overrides; тест покрывает renewal и expiry/reacquire (4 случая).
- [x] SSH: поддержка legacy `scp -O` для файловых и рекурсивных
      upload/download, включая загрузку в существующий каталог, приём `C`/`T`
      control records и потоковую передачу через channel window. Глубина
      каталогов ограничена 16 уровнями, листинг — 512 записями.
      `scripts/sshd-check.py` проверяет файл >32 KiB, загрузку в `/HOME` и
      рекурсивный каталог с вложенным подкаталогом.
- [x] ABI CPU: явно запрещён AVX/XSAVE — при загрузке сбрасывается
      CR4.OSXSAVE, контекст остаётся FXSAVE64 для x87/SSE. `FPUTEST.ELF`
      проверяет CPUID OSXSAVE=0 и печатает `... AVX OFF`; обновлены
      `docs/ARCHITECTURE.md` и `docs/FULL_VERIFICATION_RU.md`.
- [x] ZXFM: сохранение сессии и отметок в `/HOME/ZXFM.STA` — пути панелей,
      выбранные файлы и отметки по именам файлов; загрузка при новом запуске,
      сохранение при нормальном выходе и перед запуском программы. Добавлен
      `scripts/test-zxfm-marks-vm.py`.
- [x] SSH: AES-128/256-GCM — GHASH, AES-GCM primitives, SSH packet framing
      для `aes128-gcm@openssh.com` и `aes256-gcm@openssh.com`; KEXINIT-буферы
      увеличены до 1024 байт. `tests/crypto-ssh-aesgcm.c` проверяет NIST-векторы
      и round trip, `scripts/sshd-check.py` — OpenSSH-сеансы и rekey 16 KiB с
      обоими GCM-ключами. Остаются agent forwarding, дополнительные ключи и
      аргументы `exec`/shell.
- [x] ACPI: разбор RSDP/FADT/DSDT и `_S5`, чтение PM1a/PM1b control blocks
      и reset register; локальные shell-команды `shutdown`/`poweroff` и
      `reboot`. `scripts/test-acpi-vm.py` проверяет перезагрузку через QEMU,
      вторую загрузку и выход QEMU по `shutdown`. Остаются suspend/resume,
      APIC timer, модель устройств и остальные ACPI-таблицы.
- [x] ACPI HPET: разбор HPET table и запуск timer 0 в legacy replacement
      mode как 100 Гц системного тика; при отсутствии HPET остаётся PIT
      fallback. HPET main counter используется для sub-tick PC-speaker/BASIC
      BEEP. `scripts/test-acpi-vm.py` требует `HPET ready` и активный HPET,
      `scripts/test-basic-beep-vm.py` и `scripts/test-zx48-audio-vm.py`
      проходят.
- [x] Security: SMEP/SMAP и W^X. SMEP/SMAP включаются при поддержке CPUID;
      SMAP AC поднимается только на окно `syscall_dispatch`, IRQ/exception
      entry его сбрасывает. W+X ELF-сегменты отклоняются. Добавлен
      `scripts/test-security-vm.py` (CR4-маркеры и пользовательский HELLO
      под SMAP). ASLR/guard pages, capability policy и stack protection
      добавлены позже (см. ниже), как и KASLR/image ASLR, аудит и
      документирование CPU-фолбэков.
- [x] Media/PLAYWAV: OGG Vorbis расширен до 1-8 каналов и 8-192 кГц;
      многоканальный звук усредняется в моно. Временные массивы codebook в
      Tremor перенесены с `alloca` в heap, чтобы 6-канальные файлы не
      переполняли 32-КиБ стек пользователя. Добавлены `vdisk/OGG8K.OGG` и
      `vdisk/OGG6CH.OGG`, `scripts/test-playwav-ogg-vm.py` проверяет 8-кГц
      stereo и 6-канальный 44.1-кГц звук. Поддержан same-format chained OGG
      (`OGGCHAIN.OGG`) с перемоткой на первый link. Остаются streaming,
      не-seekable, chained с разными форматами и metadata.
- [x] Process/SDK: argv/env. Каждый процесс получает double-NUL argv (включая
      argv[0]) и окружение; `run` в локальной оболочке разбирает аргументы с
      кавычками, SSHD `run` передаёт argv через PTY. Добавлены syscall
      `ZX_SYS_GET_ARGS`/`GET_ENV`/`SPAWN_ARGS`/`SPAWN_PTY_ARGS`, SDK-функции
      `zx_get_argv`/`zx_get_env`/`zx_spawn_args`/`zx_spawn_pty_args` и
      `ARGS.ELF`; `scripts/test-args-vm.py` проверяет argv и default env.
- [x] Process/SDK ABI v2: ZXFM запускает BASIC/ZX48/PLAYWAV с путём файла в
      `argv[1]`; legacy `zx_basic_take_path`/`zx_spectrum_take_path`/
      `zx_playwav_take_path` удалены, `zx_get_argv_string` читает отдельный
      argv-элемент. `ZXOS_ABI_VERSION` повышен до 2; `zx_beep_us` перенесён с
      конфликтовавшего номера 91 на 114. Проверено ZXFM/BASIC/ZX48/PLAYWAV
      VM-тестами.
- [x] Process slots: таблица увеличена с 4 до 8 слотов. `SLOTS.ELF`
      запускает семь `HELLO.ELF`-детей, `scripts/test-process-slots-vm.py`
      проверяет `/HOME/SLOTS.TXT` со значением `SPAWNED 7`.
- [x] Process control: `wait/join`, `kill` и exit status. Добавлены
      `parent_pid`, очередь результатов дочерних процессов, `zx_exit_status`,
      syscall `ZX_SYS_WAIT`/`ZX_SYS_KILL` и блокирующая SDK-оболочка
      `zx_wait`; `kill` разрешён только прямому родителю. `WAITTEST.ELF`
      проверяет exit status 7/9, ожидание любого ребёнка, kill спящего
      ребёнка и ошибочный wait; `scripts/test-wait-vm.py` проходит.
- [x] Process priority: приоритеты 0..7, наследование детьми, изменение
      приоритета себя/прямого ребёнка через `ZX_SYS_SET_PRIORITY`/
      `ZX_SYS_GET_PRIORITY`; планировщик выбирает готовый процесс с наибольшим
      приоритетом, равные приоритеты обслуживаются round-robin. `PRIOTEST.ELF`
      проверяет default/self/inheritance/child/invalid; `scripts/test-priority-vm.py`
      проходит.
- [x] Local PTY ownership: PTY создаёт и использует любой процесс-владелец,
      а не только SSHD; `PTYTEST.ELF` создаёт PTY, запускает на нём дочерний
      процесс, читает `CHILD-READY`, отправляет `Q`, ждёт exit status 7 и
      закрывает PTY. `scripts/test-pty-vm.py` проходит.
- [x] Text virtual consoles, первый срез: три локальные текстовые консоли с
      отдельными framebuffer snapshot, строкой ввода, draft-history offset и
      current directory. Переключение — `Ctrl+Alt+F1..F3` или shell-команда
      `CONSOLE N`; во время foreground-приложения или graphics-режима
      переключение запрещено. `scripts/test-console-vm.py` проверяет
      сохранение экранов, command/keyboard-переключение и независимый cwd.
- [x] Per-console shell history: история команд перенесена в состояние
      консоли и сохраняется отдельно в `/VAR/LOG/SHELL.HST`, `SHELL2.HST` и
      `SHELL3.HST`; build-image создаёт и сохраняет все три файла.
      `scripts/test-console-vm.py` проверяет, что `Up` на второй консоли не
      повторяет последнюю команду первой.
- [x] Console scrollback: каждая консоль хранит 128 завершённых строк
      shell-вывода; `PageUp`/`PageDown` показывают более старые строки и
      возвращают live-экран при возврате вниз. `scripts/test-console-vm.py`
      проверяет различие scroll-view и восстановление live-экрана.
- [x] Console screen state и foreground ownership: cell pixels, ink/paper,
      native colors, attributes и text full-screen mode перенесены в
      per-console object; процесс запоминает привязанную консоль, foreground
      root app устанавливает `foreground_pid`. Shell scrollback сохраняется
      после запуска приложений; `scripts/test-console-vm.py` проверяет
      scrollback после запуска и выхода ZXFM. Крупные cell-pixel буферы
      консолей выделяются из PMM, чтобы не раздувать kernel BSS.
- [x] Per-console graphics и full-screen input state: ZX bitmap, UDG, border/
      scanline buffers, ink/paper/text/cursor, graphics mode, full-screen text
      input line, input editor и blink phases перенесены в PMM-backed
      per-console graphics object. Defaults инициализируются при создании
      консолей; ZX48, BASIC, ZXFM и Console VM suites проходят.
- [x] Alternate shell screen: перед цепочкой foreground-приложений
      сохраняется framebuffer shell-экрана и позиция вывода; после
      полноэкранного приложения или graphics-режима shell-экран и строка
      восстановления возвращаются, а строки приложений остаются в отдельной
      scrollback-истории. `scripts/test-console-vm.py` дополнительно проверяет
      восстановление shell-экрана после ZXFM.
- [x] User heap: регион 11-12 MiB user window зарезервирован под page-granular
      heap и stack; ELF-образы должны заканчиваться ниже 11 MiB. Добавлены
      `zx_alloc`/`zx_free`, bitmap страниц в процессе, zeroed RW/NX страницы
      и освобождение при exit. `HEAPTEST.ELF` проверяет allocation, isolation,
      write/free/reuse и invalid; `scripts/test-heap-vm.py` проходит.
- [x] IPC message channels: до восьми channel handles на процесс, наследование
      handle-таблицы при `zx_spawn`, до восьми live-каналов и восьми сообщений
      по 256 байт на канал, refcount и освобождение при close/exit. Добавлены
      `ZX_SYS_CHANNEL_CREATE/SEND/RECEIVE/CLOSE` и SDK-функции; `IPCTEST.ELF`
      обменивается `ping`/`pong` с ребёнком через унаследованный handle,
      `scripts/test-ipc-vm.py` проходит.
- [x] Blocking channel wait: `ZX_SYS_CHANNEL_WAIT` и `zx_channel_wait` с
      poll (`0`), конечным timeout в тиках и `ZX_CHANNEL_WAIT_FOREVER`; send
      будит ожидающих через сохранённый syscall frame, close/destroy
      возвращает `-1`, timeout — `0`. `IPCTEST.ELF` проверяет blocking wake и
      timeout, `scripts/test-ipc-vm.py` проходит.
- [x] Nonblocking channel select: `ZX_SYS_CHANNEL_SELECT` (`115`) и
      `zx_channel_select` принимают bitmask handles 1..8 и возвращают только
      готовые биты без блокировки. `IPCTEST.ELF` проверяет пустой и готовый
      subset, `scripts/test-ipc-vm.py` проходит.
- [x] Blocking channel wait-any: `ZX_SYS_CHANNEL_WAIT_ANY` (`116`) и
      `zx_channel_wait_any` блокируются на наборе handles 1..8, возвращают
      ready bitmask, `0` по timeout и `-1` для пустой/невалидной маски.
      `IPCTEST.ELF` проверяет немедленный ready, blocking wake от ребёнка,
      timeout и invalid mask, `scripts/test-ipc-vm.py` проходит.
- [x] Process-owned stream pipes: до восьми pipe handles на процесс и восьми
      живых pipe-объектов, 4096-байтные буферы, наследуемые read/write ends,
      nonblocking `zx_pipe_read`/`zx_pipe_write` с partial progress и EOF `-2`
      после закрытия всех write ends. `PIPETEST.ELF` проверяет базовый
      read/write, EOF и наследование read handle; `scripts/test-pipe-vm.py`
      проходит.
- [x] Blocking pipe readiness: `ZX_SYS_PIPE_WAIT` (`121`) и `zx_pipe_wait`
      с poll (`0`), timeout и `ZX_PIPE_WAIT_FOREVER`; read-end ждёт данные или
      EOF, write-end — свободное место, close читателя/писателя будит
      противоположную сторону. `PIPETEST.ELF` проверяет timeout и пробуждение
      read-end дочерним writer-процессом; `scripts/test-pipe-vm.py` проходит.
- [x] Shared memory: `ZX_SYS_SHM_CREATE`/`MAP`/`UNMAP`/`CLOSE` (`122`–`125`),
      до восьми наследуемых handles и восьми объектов, до 64 страниц на
      объект, 256 KiB shared window в 10.75-11 MiB, zero-initialized страницы,
      read/write mappings в адресных пространствах процессов и освобождение
      при exit. `SHMTEST.ELF` проверяет mapping, наследование handle,
      cross-process видимость и unmap/remap; `scripts/test-shm-vm.py` проходит.
- [x] Stack ASLR и guard page: user stack выбирается из восьми page-offset
      позиций в 64 KiB stack window, под окном остаётся guard page, heap
      уменьшен до 960 KiB. `ASLRTEST.ELF` собирает адреса восьми дочерних
      стеков через channel, проверяет диапазон/разнообразие и fault на guard
      page; `scripts/test-aslr-vm.py` проходит.
- [x] Heap-base ASLR: каждый процесс резервирует случайные 0-63 страницы в
      начале 240-страничного heap, поэтому первая аллокация начинается после
      случайного guard. `ASLRTEST.ELF` дополнительно собирает heap-адреса
      восьми дочерних процессов, проверяет диапазон/разнообразие; обновлённый
      `scripts/test-aslr-vm.py` проходит.
- [x] Capability masks: каждый процесс имеет маску `ZX_CAP_FS`/`NET`/`PROC`/
      `AUDIT`; syscall dispatcher отклоняет FS/NET/PROC-вызовы без
      соответствующего бита. `zx_set_child_capabilities` задаёт маску для
      будущих детей без потери прав родителя, `zx_drop_capability` необратимо
      снимает биты.
      `CAPTEST.ELF` проверяет restricted child, FS-доступ и drop у родителя;
      `scripts/test-cap-vm.py` проходит.
- [x] Per-handle rights: channel/pipe/shared-memory handles получили маски
      `READ`/`WRITE`/`MAP`/`WAIT`/`SEND`/`RECEIVE`, наследуемые детьми;
      `ZX_SYS_HANDLE_RESTRICT` (`129`) умеет только сузить текущие права.
      Send/receive/wait, pipe read/write/wait, shared `MAP`/read-only mapping
      проверяют rights; `RTTEST.ELF` проверяет channel/pipe rights,
      read-only shared fault и запрет MAP; `scripts/test-rights-vm.py` проходит.
- [x] Capability handle transfer: `ZX_SYS_CHANNEL_SEND_HANDLE` (`130`) и
      `ZX_SYS_CHANNEL_RECEIVE_HANDLE` (`131`) передают channel/pipe/shared
      handle в сообщении, сохраняя/сужая rights и удерживая reference до
      получения. Нормальный receive не потребляет handle-сообщение; очередь
      канала освобождает непереданные handles при уничтожении; channel-handle
      transfer отвергает циклы очередей. `XFRTEST.ELF` проверяет channel/pipe/
      shared transfer, lifetime после close отправителя, cycle rejection и
      rights; `scripts/test-handle-transfer-vm.py` проходит.
- [x] Kernel audit ring: 64-entry `zx_audit_entry` ring фиксирует process spawn/
      exit, capability drop/child mask, handle restrict/transfer; `zx_audit_read`
      (`132`) дренирует записи и требует `ZX_CAP_AUDIT`. `AUDTEST.ELF` проверяет
      события, запрет audit-read для restricted child и capability drop;
      `scripts/test-audit-vm.py` проходит.
- [x] Kernel KASLR: UEFI loader выбирает один из 32 prelinked kernel layouts с
      шагом 64 KiB в диапазоне 0x200000-0x3f0000, резервирует 2-8 MiB и
      использует фиксированные boot/TSS stacks (0x7ffff0/0x7e0000). `kernel.ld`
      параметризован `__kernel_base`; `scripts/test-kaslr-vm.py` проверяет
      восемь загрузок и разные базовые адреса. Скан свободных кластеров FAT16
      в `create_copy` кэширует текущий FAT-сектор, чтобы увеличенный образ не
      превращал замену файла в чтение диска на каждый кластер.
- [x] User image ASLR: native ELFs линкуются с relocation-секциями
      (`--emit-relocs`); kernel ELF loader применяет абсолютные
      `R_X86_64_64`/`32`/`32S` релокации (с корректной записью через границы
      страниц) и выбирает page-aligned bias внутри 8-10.75 MiB image window.
      `ASLRTEST.ELF` сообщает image-адрес; `scripts/test-aslr-vm.py` проверяет
      image window и различимость баз.
- [x] CPU feature fallbacks: `docs/CPU_FEATURES.md` явно документирует NX,
      SMEP/SMAP, RDRAND, HPET/PIT, AVX/XSAVE и LA57, включая поведение при
      отсутствии функции CPU.
- [x] Stack protection: kernel и native user apps собраны с
      `-fstack-protector-strong` и global guard; kernel guard инициализируется
      в `entry.S` через CPUID/RDRAND до первого C-вызова, user runtime
      инициализирует canary через `zx_random`. `SSPTEST.ELF` намеренно
      переполняет stack buffer в ребёнке и проверяет exit status 1 от
      `__stack_chk_fail`; `scripts/test-ssp-vm.py` проходит. UEFI loader
      остаётся без stack protector.
- [x] ZXFM F4 и legacy SDK: лимит whole-file вырос с 256 KiB до 2 MiB.
      F4-редактор использует буфер 2 MiB, `zx_read_file`/`zx_replace_file`
      принимают до 2 MiB, FAT16 staging-chain вынесена в static. Добавлен
      `scripts/test-zxfm-large-editor-vm.py` с файлом 320 KiB. Для файлов
      больше 2 MiB остаётся настоящий streaming-редактор.
- [x] Реализовать +3 uPD765A FDC и `.DSK`: стандартные и расширенные CPC-образы,
      чтение/запись (включая multi-sector), FORMAT TRACK для существующей
      геометрии образа, seek/recalibrate, sense interrupt/drive status, read
      ID и specify; контроллер присутствует в +3 и без диска, порты
      `0x2FFD`/`0x3FFD`. `.DSK` открывается напрямую и из ZXFM, записываемые
      образы на `/HOME` сохраняются при выходе, `/MNT/VDISK` остаётся
      read-only. `+3DOS` грузит `A:HELLO.BAS`, сохраняет `A:COPY.BAS` и
      выполняет `FORMAT "A:"`; `scripts/test-zx48-fdc-vm.py` проверяет
      `FDCHELLO.PPM`, `FDCSAVE.PPM`, `FDCPROMPT.PPM`, `FDCFORMAT.PPM` и
      изменённый каталог образа, `make test-zx48-fdc` покрывает контроллер на
      хосте. Остаются READ TRACK/SCAN/READ DELETED и FDC state в снимках.
- [x] Исправить адресацию порта `OUTI`/`OUTD`: на шину выходит B уже после
      декремента; добавить проверки в `make test-z80-block-repeat-wait` и
      сохранить прохождение всех шести `z80test`. Это разблокировало запись
      `+3DOS` через FDC.
Состояние на 2026-12-24: все шесть suites `z80test` проходят полностью; TAP, VFS,
FAT16, interrupt- и FDC-регрессии проходят. `BLOCKIO.SNA` проверен в VM, а
`RASTER.SNA`, `RASTERT.SNA`, `RASTER128.SNA`, `RASTERT128.SNA`, `SUBRAS.SNA`
и `TOPBORDER.SNA` подтвердили border и рассчитанную независимой моделью
границу red/blue; все шесть режимов `scripts/test-zx48-raster-vm.py`
стабильно получают 5/5 кадров, а
`make test-z80-internal-wait` проверяет фазы внутренних T-states. AY mixer
исправлен и проходит `make test-ay-mixer`/`make test-ay-stream`; ZX48 сводит
T-state beeper и AY в PCM (`make test-beeper-mixer`, `make test-zx48-audio`), а
`scripts/test-zx48-audio-vm.py` проверяет AC'97 и fallback. `PLAYWAV` проверен
в VM с AC'97
(`scripts/test-playwav-vm.py`), явный путь — `scripts/test-playwav-path-vm.py`,
а OGG Vorbis — `scripts/test-playwav-ogg-vm.py` (44.1 kHz mono, 48 kHz stereo,
запуск из ZXFM).
`scripts/tap-audit.py` разбирает TAP-блоки и журнал, а
`scripts/test-zx48-input-vm.py` проверяет QMP-ввод (Kempston, Cursor/QAOP,
2 кейса).
`make test-zx48-pulse test-zx48-pulse-rom` и
`scripts/test-zx48-pulse-vm.py` проверяют явную waveform-загрузку PULSE/TZX
(4 VM-кейса, включая собственный EAR-загрузчик); direct TAP остаётся быстрым
блочным путём.
LFN Unicode-регрессия проходит (`make test-fat16-lfn-fold`) на генерируемой
таблице для всех Unicode scalar values: NFKD, Unicode case-folding,
многосимвольные fold, combining marks, fullwidth/compatibility формы и
supplementary-plane символы. Генератор и результат подключены к сборке ядра.
Формула границ frame/scanline, 128-T окно contention и сброс фазы на всех 192
строках зафиксированы в `make test-zx48-timing`.

Строгие проверки флагов и MEMPTR закрыты. Диагностические снимки `BLOCKIO.SNA`,
`RASTER.SNA`, `RASTERT.SNA`, `RASTER128.SNA`, `RASTERT128.SNA`, `SUBRAS.SNA`
и `TOPBORDER.SNA` проверены в VM; `scripts/test-zx48-raster-vm.py` (все шесть
режимов),
`scripts/test-playwav-vm.py`, `scripts/test-playwav-path-vm.py`,
`scripts/test-playwav-ogg-vm.py`, `scripts/test-zx48-audio-vm.py`,
`scripts/test-zx48-input-vm.py` и `scripts/test-zx48-pulse-vm.py`
воспроизводимо проверяют новые возможности; `make test-beeper-mixer`,
`make test-zx48-audio`, `make test-zx48-pulse` и `make test-zx48-pulse-rom`
проверяют PCM-микс и waveform-загрузку на хосте.

## Следующие шаги

### Приоритет следующего этапа (2026-12-29)

1. **DIV guard/remainder границы — выполнено для выбранных классов.** Свежая
   48.ROM-съёмка добавлена в fixture: точный остаток 0, значения `2R-D` чуть
   ниже/выше нуля (33-й guard-бит 0/1) и остаток, близкий к делителю. Все
   результаты совпали с `zx48_fp_div`; snapshot verifier подтвердил 32 шага и
   ветвь `31FF`. Полный перебор мантисс всё ещё не заявлен.
2. **[x] Расширить ROM math branch/boundary coverage.** Добавлены одинаковые
   raw-векторы для ROM и host на соседних значениях около ветвей LN(0.8),
   EXP(LN(2)), fold-границы SIN/COS, ATN(|x|=1) и полюса TAN.
   QEMU с 48.ROM подтвердил напечатанные значения и Report 6 у полюса;
   host-регрессия закреплена в make test-basic-numeric. Подробности и
   ограничения покрытия — docs/ROM_DISASSEMBLY_NOTES.md.
3. **Завершить перенос числового evaluator.** `+`, `-`, `*`, `/` в цепочках
   `unary/product/sum` теперь передают raw 5-byte значения прямо в `zx48_fp`;
   decimal literals следуют порядку `DEC_TO_FP` для целых и дробных цифр, а
   E-format следует `e_to_fp` через степени 10; scalar assignment и
   defined-function arguments хранят raw sidecar рядом с Q16.16. Literal
   `0.1` и `1E-1` закреплены raw-байтами `7D 4C CC CC CC`, совпадающими с
   подтверждённым ROM `1/10` результатом; host-регрессии целых проверяют
   границу short-integer до `65535` и переход `65536` в полный float.
   Матрица целых/дробных/E-литералов снята: 36 raw ROM-векторов в
   `tests/data/zx48-dec-to-fp-rom.txt` проверяются `make test-basic-numeric`,
   включая `.5`, `1.`, `1.0`, `0.9999999`, `1E-38` и `1E38`; `1E-20`
   исключён как известный DIV guard-случай. Chained arithmetic по этим
   литералам пока расширяется.
   Parser, scalar и numeric-array storage, сохранённые аргументы `DEF FN` и
   FOR/NEXT control frames теперь используют единый `basic_number` с fixed
   projection, raw `zx48_fp` и valid bit. `LET`, `READ`, оба пути `INPUT`, TAP
   import и ZXDA v3 SAVE/LOAD/VERIFY передают этот объект без распараллеливания
   sidecars; совместимые Q16.16 statement-обёртки остаются только на старых
   потребительских границах. Целые POWER используют raw MUL/DIV.
   Host-регрессии проверяют scalar `INPUT 1/3`, array `1/3*3`, точный ZXDA
   round-trip и завершение FOR/NEXT для `1E15 STEP 1E8`, где fixed projection
   насыщается. Raw-выходы `SIN/COS/TAN/ATN/LN/EXP` теперь сохраняются до
   результата parser и участвуют в последующих арифметических операциях;
   numeric comparisons используют пятибайтовые операнды. Регрессии проверяют
   raw function result, цепочку `SIN(0.1)*3` и различение `0.1` с
   `0.1000001`, чьи Q16.16 проекции совпадают. Дробный POWER теперь вычисляет
   raw `EXP(Y*LN(X))`; `SQR` использует тот же ROM-путь с `Y=0.5`; `ASN` и
   `ACS` перенесены по ROM-последовательности `2*ATN(X/(1+SQR(1-X*X)))` и
   `PI/2-ASN(X)`. Регрессии покрывают ноль, отрицательные/нулевые степени,
   точки `±1` и `0.5`. QEMU с 48.ROM снял независимые BASIC display-векторы для
   `SQR(2)`, `ASN(.5)`, `ACS(.5)`, `0^0`, `0^1`, `2^.5` и `1.1^3`; они
   закреплены в `tests/data/zx48-special-rom-display.txt` и сравниваются в
   `make test-basic-numeric`. Ещё остаётся отдельный byte-exact ROM oracle для
   этих результатов и широкое покрытие chained operations; поэтому
   полную побитовую совместимость evaluator пока не заявляем.
4. **Дальнейшие системные функции.** После текущего числового блока вернуться к
   оставшимся пунктам по периферии Spectrum, per-console shell, файловым
   ограничениям и сетевым возможностям; крупные SMP и новые файловые системы
   вести отдельными этапами.


ZX Fusion развивается одновременно как современная ОС общего назначения и как
платформа совместимости ZX Spectrum; это две равноправные цели. Совместимость
со Spectrum — пользовательская нагрузка на эту ОС, а не её единственное
назначение. Ниже — следующий этап, собранный по `README.md`,
`docs/ARCHITECTURE.md`, `docs/NETWORKING.md`, `docs/FILESYSTEM.md`,
`docs/SDK.md`, `docs/ZX48_RUNTIME.md`, `docs/ZXFM.md`,
`docs/BASIC_COMPATIBILITY.md`, `docs/FULL_VERIFICATION_RU.md` и
`docs/UPSTREAM_RESEARCH.md`. Пункты сгруппированы по обоим направлениям; порядок внутри групп отражает
приоритет. Статус документации и тестов сверяется перед каждым новым этапом.

### 1. Совместимость Spectrum: машинный код, ULA и периферия

- [ ] **Корпус машинного кода и игр.** Собрать лицензионно чистый набор
      TAP/SNA/Z80-программ с эталонными экранными/аудио кадрами и
      автоматизированным полным проходом; добавить ROM/peripheral conformance
      checks для 48K/128K/+2. `external/vdisk/RTYPE.TAP` не имеет
      документированной лицензии и не может входить в публикуемый корпус без
      подтверждения прав.
      QMP-ввод, TAP-аудит, причины CHECKSUM и влияние профиля Cursor на
      вступление разобраны (см. «Сделано»). Для локального RTYPE остаются
      полный проход и звук; fast-start SNA и рабочий набор QAOP+Space уже
      проверены (см. «Сделано»). Для Z80DEMO добавлен golden-frame тест, а
      Fuller Box получил host/VM-проверки. Внешний корпус вынесен в
      `external/` и описан в `external/README.md`; в нём
      `ZXDINO.Z80` (MIT, Z80) проверяется `scripts/test-zx48-zxdino-vm.py`
      (GAME OVER, титульный экран, self-playing DEMO, beeper), а
      `ZXSNAKE.TAP` (MIT, TAP) — `scripts/test-zx48-zxsnake-vm.py`
      (меню, QAOP, GAME OVER, возврат в меню, beeper). Остаются SNA-игра,
      расширение корпуса другими играми, эталонные аудио-фрагменты и
      расширенный peripheral conformance; базовые boot-экраны
      48K/128K/+2/+3 уже закреплены golden-тестом
      `scripts/test-zx48-rom-vm.py`.
- [x] **Фазовый аудит всех `bus_idle()` ULA.** Сверены все текущие вызовы
      и сопоставлены с host-фазовыми тестами. В этом проходе добавлены
      host-фазы для `INC/DEC (IX/IY+d)`, `LD (IX/IY+d),n` и `EX (SP),IX/IY`,
      включая +3 contention на конкретных MREQ; `make test-z80-internal-wait`
      проходит. Новый `RASTERP3.Z80` и режим
      `make test-zx48-raster-vm-plus3` прошёл 5/5 кадров
      с моделью +3. Сводная карта участков и покрытия —
      `docs/ULA_BUS_PHASES.md`. Bank-aware contention +3 с MREQ-only и
      floating bus 48K/128K/+3 реализованы и проходят
      `make test-zx48-floating-bus`; raster VM проверяет 48K/128K и +3.
      Фазовые assertions для `LD (IX/IY+d),r` и DDCB/FDCB добавлены и
      проходят в `make test-z80-internal-wait`. Они выявили и исправили
      сдвиг чтения displacement на 5T у индексированной записи из регистра,
      а также неверные фазы DDCB/FDCB чтения операнда (должны быть T=16)
      и недостающий T в четырёхтактном memory-read cycle. Аудит дополнительно
      выявил и исправил `BIT (HL)` с `bus_cyc=11` при `cyc=12`, и поломанное
      разложение INI/IND/OUTI/OUTD: теперь I/O и RAM MREQ идут на T=9/T=12;
      exact assertions покрывают NMI/IM0/1/2 и все восемь повторных block
      операций. `make test-z80-block-repeat-wait` и полный инвентарь
      `docs/ULA_BUS_PHASES.md` подтверждают все текущие `bus_idle()`-группы.
      Аудит закрыт; при добавлении/переносе `bus_idle()` повторять перечисленные
      host-тесты и VM raster 48K/128K/+3.
      Ограничение snapshot задокументировано: pending INT/EI delay не входит
      в SNA/Z80 (`docs/ZX48_RUNTIME.md`, разделы про snapshots и raster timing;
      `docs/ARCHITECTURE.md`).
- [ ] **Модели и расширения.** Память +2A/+3, четыре ROM-банка,
      gate-array contention, uPD765A FDC/DSK и +2A/+3 `.Z80`-снимки уже
      реализованы и покрыты boot/paging/FDC/timing тестами. Остаются
      Interface 1/MGT/Multiface, SamRom и paged TR-DOS ROM, неиспользуемые
      FDC-команды READ TRACK/SCAN/READ DELETED и сохранение
      FDC-состояния в снимках. Для каждого режима добавить понятную
      диагностику и тесты (`docs/ZX48_RUNTIME.md`).
### 2. Совместимость Spectrum: BASIC

- [x] **Бинарные строки, символы и импорт TAP.** Завершить бинарно-безопасные
      строки (NUL) во всех операциях, закрыть оставшиеся редкие варианты
      Spectrum character set, ROM/font redirection через системные переменные
      и полноценную запись системных переменных. `CHR$(0)`, `LEN`,
      конкатенация, сравнение, срезы скалярных строк и присваивание фиксированным
      строковым массивам уже сохраняют NUL через side-band длину выражения;
      TAP-ввод строковых массивов копирует байты фиксированной ширины.
      `SAVE`/`LOAD`/`VERIFY` строковых массивов используют ZXDA v3 с явными
      размерами и полным payload, включая NUL. `FRAMES` (23672–23674) теперь
      доступен для чтения и записи через PEEK/POKE, а `BORDER` (23624) можно
      менять через POKE. Добавлены читаемые/записываемые состояния `FLAGS`,
      `TV_FLAG`, `MASK_P` и `P_FLAG`, а `CHARS` возвращает стандартный адрес
      ROM-шрифта. Остаются остальные системные переменные Spectrum.
      Базовые токены UDG A–U,
      16 mosaic-символов, `£` (0x60) и `©` (0x7F) уже отображаются
      штатным рендерером. Прямой `LOAD "file" CODE`
      для raw-файлов и стандартных TAP CODE header/data пар, а также
      `LOAD "file.tap" DATA A()`/`DATA A$()` для числовых и строковых массивов
      и `SAVE "file" CODE address,length` уже реализованы с XOR-проверкой
      импортируемых блоков и без звуковой загрузки
      (`docs/BASIC_COMPATIBILITY.md`).
      Регрессия NUL в середине, начале и конце значения, `READ`, срезах,
      сравнении и ZXDA `SAVE/VERIFY/LOAD` включена в `make test-basic-numeric`.
- [x] **Граница хранения чисел Spectrum.** ZXDA numeric arrays сохраняются в
      Spectrum 5-byte формате (ZXDA v3), загружаются и проверяются с явным
      round-trip сравнением; чтение старых ZXDA v1/v2 сохранено. Регрессия
      целых, дробных и канонических значений выполняется в
      `make test-basic-numeric`.
- [ ] **Числовое арифметическое ядро Spectrum.** Scalar `+`, `-`, `*`, `/`
      вызывают `zx48_fp_add/sub/mul/div` и теперь получают raw 5-byte values
      из ближайших expression nodes. Десятичные литералы конвертируются
      digit-by-digit в `zx48_fp`; parser, scalar/array storage, `INPUT`,
      `DEF FN` saved arguments и FOR/NEXT frames используют единый
      `basic_number`, а LET/READ/TAP/ZXDA передают его целиком. Старые
      Q16.16 adapters остаются для совместимых consumers. Целые и дробные
      степени, `SQR`, `ASN` и `ACS` сохраняют raw операции; seven independent
      ROM display fixtures уже проверяются, но их byte-exact results и широкая
      матрица chained operations ещё открыты; DEC_TO_FP literal matrix теперь
      закрыта (см. «Сделано»). При этом `SIN/COS/TAN/ATN/LN/EXP` уже используют раскрытые
      ROM-коэффициенты и пятибайтовые операции в основных ROM-подобных путях;
      каноническая упаковка, рядовые переходы и финальные результаты проверены.
      Побитовое phase matching есть для одного сохранённого ROM-вектора каждой
      функции. Дополнительные диапазонные и доменные тесты включены в
      `make test-basic-numeric`. Регрессии отдельно проверяют, что raw literal
      `0.1` отличается от Q16.16 round-trip, проверяют raw literal `1E-1`
      против ROM `1/10`, фиксируют short-integer literals `32767/32768/65535`
      и полный float на `65536`, а также что `A=1/3` хранит ROM `DIV`
      результат. Соседние raw-ROM векторы для документированных
      ветвей LN/EXP/SIN/COS/TAN/ATN добавлены и проверены в QEMU; остальные
      значения между ветвями и комбинации exponent/guard-bit требуют
      дальнейшего расширения ROM oracle. Регрессии scalar `+/-` покрывают
      дробные операнды, cancellation, цепочку операций и short-integer границу;
      `*`/`/` дополнительно покрывают точные дробные случаи, short-integer
      overflow fallback и division by zero. `make test-basic-numeric` и
      `make test-zx48-fp-snapshots` проходят.

      Для `zx48_fp_div` сохранённые реальные ROM-векторы покрывают обычные
      результаты, ноль, underflow, максимальное конечное значение и обе ветви
      overflow. Host-регрессия дополнительно проверяет все 65 025 пары байтов
      экспоненты на пяти характерных парах мантисс и обоих знаках (650 250
      случаев) по модели `DIVN_EXPT/TEST_NORM`. Дополнительная структурная
      матрица проверяет обе границы 128 старших байтов мантиссы в семи
      exponent-профилях, все четыре сочетания знака и ещё 100 000 фиксированно
      seeded пар: всего 1 935 008 классов/случаев. Свежий QEMU DIV DEEP-trace
      сохраняет ветвевые PCs `31E0/31E8` и `AF`; end-to-end проверка требует
      реальные пути успешного subtract, restore и `SUBN_ONLY`, включая
      согласованность carry. Четыре отдельные ROM-вектора остатка/guard — ноль,
      непосредственно ниже/выше порога 33-го бита и почти `D` — также
      совпали побайтно с host. Полный перебор всех мантисс и guard-bit состояний
      всё ещё не выполнен. Известный ROM дефект перехода `31FF` намеренно
      воспроизводится.

      Граничные ветви LN/EXP/SIN/COS/TAN/ATN теперь покрыты отдельной
      матрицей соседних raw-входов из 48.ROM (закрытая конечная матрица ниже);
      остаются непроверенные значения между ветвями и все экспоненты/guard-bit
      сочетания. Общий пункт остаётся открытым до проверки этих оставшихся
      путей.
- [ ] **Недостающие команды, каналы и принтер.** `OUT` для BORDER и базового
      AY-регистрового протокола уже принимается BASIC; записи теперь проходят
      через общий трёхканальный `zx_ay_mixer` и PCM-очередь. Остаётся связать
      состояние BASIC с долгоживущим ZX48 runtime для точной временной модели.
      `OPEN#` и `CLOSE#` теперь создают и закрывают VFS-дескрипторы BASIC-
      каналов; `PRINT#` пишет в открытый файл, а `INPUT#` читает из него
      строки. `LPRINT` направлен в виртуальный `/VAR/PRINTER.TXT`, который
      можно преобразовать в PDF скриптом `scripts/zxprint_pdf.py`. Остаётся
      реализовать числовой `USR`, `FORMAT`, `COPY` и отдельную аппаратную
      модель принтера (каналы 0--3 всё ещё используют консоль).
- [ ] **Клавиатура и управление.** Точный Spectrum matrix/rollover/scan timing
      для `INKEY$`/`IN` (общий декодер ZX48/BASIC) и оставшиеся edge cases
      `GOSUB`/`RETURN` (`docs/BASIC_COMPATIBILITY.md`, `docs/ZX48_RUNTIME.md`).
      Исправлено: host Backspace теперь синтезирует ROM DELETE (CAPS SHIFT+0),
      что устраняет отсутствие редактирования строки в настоящем ROM BASIC.

### 3. Современная ОС: процессный ABI, приложения и файлы
- [ ] **TTY и виртуальные консоли.** Общий TTY core уже вынесен: `zx_pty` и
      каждая локальная консоль используют `zx_tty`; есть opt-in
      `USHELL.ELF`, который запускает `/USR/BIN` программы по имени. Остаются
      per-console shell по умолчанию/автозапуск, фоновая работа неактивных
      консолей, kernel screen-snapshot path для дочерних приложений USHELL.
      Графические консоли, расширяемый cell-level scrollback, queued output
      path и базовый ANSI CSI-путь локальной консоли закрыты; остаются
      per-console shell по умолчанию и завершение screen-snapshot path.
      Kernel-shell приложения уже используют асинхронный per-console manager
      с chaining и сохранением экрана; USHELL уже обрабатывает chaining
      дочерних запусков через user-space chain query.
      Три текстовые виртуальные консоли с отдельными framebuffer snapshot,
      строкой ввода, current directory и переключением
      `Ctrl+Alt+F1..F3`/`CONSOLE N` уже добавлены (см. «Сделано»); history,
      current directory, line-based scrollback и text screen cells/attributes
      теперь per-console, alternate shell screen восстанавливается после
      полноэкранных приложений, graphics/full-screen input state теперь
      per-console, но shell loop общий; opt-in per-console USHELL и его
      pause/resume и chaining уже есть. Остаётся сделать per-console shell
      режимом по умолчанию и завершить kernel screen-snapshot path для
      дочерних приложений. Зависит от users/permissions для локального логина
      (`docs/TERMINAL.md`).
- [ ] **Нативный терминальный мультиплексор (zxmux).** Не портировать tmux
      сейчас. Сделать нативный полноэкранный мультиплексор на console/PTY API:
      окна/панели, status line, prefix-клавиша, запуск и завершение дочерних
      процессов. Для панелей нужен либо ANSI-эмулятор поверх PTY, либо
      per-pane console/TTY (предпочтительно, чтобы работали ZXFM/BASIC/ZX48).
      Локальные PTY, wait/join/kill и priority уже есть; остаются TTY/VT и
      ANSI/per-pane экранная часть. Upstream tmux — долгосрочно, только после
      POSIX-слоя (`docs/TERMINAL.md`).
- [ ] **ZXFM, shell и SFTP: оставшиеся ограничения больших файлов.**
      F4 editor и legacy SDK API подняты с 256 KiB до 2 MiB (см. «Сделано»);
      остаётся настоящий streaming для файлов больше 2 MiB. ZXFM F3,
      shell `cat`/`cp`/`mv` и SFTP уже читают и передают файлы потоково; ZXFM,
      shell и SFTP поддерживают перезапись существующих файлов. SFTP
      read/write/stat и FSETSTAT resize переведены на `zx_file_*` handles,
      reassembly пакетов поднят до 64 KiB, а copy/move проверяются потоковым
      VFS-тестом на 320 KiB (`README.md`, `docs/ZXFM.md`, `docs/SDK.md`,
      `docs/NETWORKING.md`).
- [ ] **ZXFM: большие каталоги.** Снять лимит 512 записей в ZXFM и
      kernel/syscall listings; F10 action menu и сохранение отметок между
      сессиями уже реализованы.
- [ ] **ZXFM: расширенный редактор.** Добавить поддержку UTF-8/кириллического
      шрифта; текущий F4-редактор работает с ASCII, tab/LF/CRLF, F8 Save As,
      Ctrl+Z/Ctrl+Y undo/redo, выделением, cut/copy/paste, подсветкой
      BASIC-синтаксиса и read-only предупреждениями (`docs/ZXFM.md`).
- [x] **LFN и длинные пути.** FAT16 создаёт LFN-цепочки с UTF-16,
      checksum и коротким 8.3 alias; операции `create → lookup → rename →
      copy → delete` покрыты UTF-8/кириллической регрессией
      `make test-vfs-storage`. Лимит путей VFS, shell, ZXFM и SSH расширен
      до 256 байт, Unicode lookup сохраняет normalization и case-folding.
      Отдельный незакрытый пункт ZXFM больших каталогов относится к числу
      записей, а не к длине имени (`docs/FILESYSTEM.md`).
- [ ] **Медиа/PLAYWAV.** Расширить OGG за пределы seekable single-stream:
      streaming, не-seekable, chained с разными форматами и metadata; 1-8
      каналов, 8-192 кГц и same-format chained уже поддержаны (см. «Сделано»).
      WAV PCM 8/16/24/32-bit, 32-bit float и
      `WAVE_FORMAT_EXTENSIBLE` уже поддержаны и проверены
      `make test-playwav` (`docs/ZXFM.md`, `docs/SDK.md`).

### 4. Современная ОС: сеть и SSH

- [ ] **Надёжный TCP.** Добавить production retransmission и congestion
      control, сохранив bounded API и backpressure (`docs/NETWORKING.md`).
- [ ] **E1000 и другие NIC.** Перевести RX/TX на прерывания и добавить
      дополнительные модели NIC; сейчас драйвер синхронно опрашивает кольца
      (`docs/NETWORKING.md`).
- [ ] **SSH-функции.** Agent forwarding и дополнительные семейства
      алгоритмов/ключей (AES-GCM уже добавлен, см. «Сделано»). Аргументы
      `exec`/shell и argv/env уже реализованы в Process ABI v2 и проверены
      SSH/VM-тестами; остаются agent forwarding и новые семейства ключей
      (`docs/NETWORKING.md`).
- [x] **Серверная удалённая графика для PTY/SSH.** Протокол `ZXG1` поверх
      DCS передаёт полные 6912-байтные экраны (`FB`) и инкрементальные `WB`,
      `WA`, `UDG`, `CL`, `BD`, `ST`, `MD`, `FR`, `PX` записи ASCII-hex
      чанками. Для каждого PTY есть отдельная 16 KiB очередь, поэтому полный
      кадр не теряется из-за занятого интерактивного TTY-буфера; обычным
      терминалам остаётся ANSI-аппроксимация текста и пикселей.
- [x] **Host-side мост удалённой графики.** `scripts/zxg1_decode.py`
      собирает `ZXG1` и экспортирует SCR/PPM, а `scripts/zxg1_ssh.py`
      запускает OpenSSH PTY, прозрачно передаёт поток и декодирует последний
      кадр; при наличии `img2sixel` доступен вывод SIXEL и live-рендеринг
      завершённых `FB`-кадров через `--live-sixel`.
- [x] **Минимальный интерактивный RFB-мост.** `scripts/zxg1_rfb.py` принимает
      RFB 3.8 viewers, отдаёт raw 32-bit framebuffer 256x192 и передаёт
      клавиатурные события обратно в SSH PTY. Состояние кадра отслеживается по
      поколениям, поэтому несколько клиентов получают обновления независимо.
      Поддержан RFB Zlib encoding `6`, если его выбирает viewer; raw остаётся
      fallback. Dirty rectangles вычисляются по поколениям `ZXG1` и отправляются
      только изменившейся областью; при потере истории автоматически уходит
      полный кадр. Добавлен базовый Tight encoding `7` с безопасным сбросом
      zlib-потока на каждом прямоугольнике и параметр `--scale 1..4` для
      nearest-neighbour масштабирования. Кандидаты и лицензии зафиксированы в
      `docs/EXTERNAL_GRAPHICS.md`.

### 5. Современная ОС: архитектура, безопасность и хранилище

- [ ] **SMP и потоки.** Per-CPU scheduler/interrupt state, kernel spinlocks,
      ACPI MADT/local APIC, запуск secondary CPUs, process-shared address spaces
      и thread lifecycle API (`docs/ARCHITECTURE.md`).
- [ ] **Пользователи и права.** Multi-user accounts, ownership/permissions,
      per-user HOME и ограничение SSH/SFTP; сейчас единственный аккаунт `zx` —
      администратор, а FAT16 не хранит права
      (`docs/NETWORKING.md`, `docs/FILESYSTEM.md`).
- [ ] **ACPI, питание и модель устройств.** ACPI RSDP/FADT/DSDT, `_S5`,
      PM1a/PM1b и reset register уже реализованы (см. «Сделано»). Остаётся
      suspend/resume, APIC timer, общая модель устройств/драйверов
      и разбор остальных ACPI-таблиц; сейчас есть UEFI/PCI-обнаружение и
      встроенные AHCI/AC'97/E1000. MADT/local APIC остаётся частью пункта SMP.
- [ ] **Новый файловый движок.** FAT32/ext4/Btrfs, generic block cache, async
      disk I/O, journaling, sparse files, symbolic links, mount namespaces и
      SMP-safe VFS; сейчас FAT16, синхронный I/O и один CPU
      (`docs/ARCHITECTURE.md`, `docs/FILESYSTEM.md`).

### 6. Документация и проверка

- [x] **Синхронизировать документацию.** Stage list в `docs/ZXFM.md`
      обновлён. Аудио- и waveform-разделы `README.md`,
      `docs/ZX48_RUNTIME.md`, `docs/FULL_VERIFICATION_RU.md` и
      `docs/UPSTREAM_RESEARCH.md`, а также лицензии Tremor/libogg в `README.md`
      уже синхронизированы.
- [ ] **Полный ручной H/K/F/M/B/G/Z/N прогон (отложен).** Пользователь
      выполнит его позже. Не считать выборочные подтверждения и автоматические
      VM/host-проверки полным ручным прогоном; отмечать результаты только после
      фактической проверки каждого пункта в `docs/FULL_VERIFICATION_RU.md`.
- [ ] **Полный прогон FULL_VERIFICATION_RU.** Провести и записать
      H/K/F/M/B/G/Z/N-пункты и блок хранения на текущем образе; добавить в
      протокол ID для F4 full-frame border, OGG и WAV path
      (H-07/H-08/H-09/H-11/H-12/H-13,
      Z-08/Z-09/Z-10/Z-11/Z-12/Z-13/Z-14/Z-15/Z-16/Z-17/Z-18/Z-19 для
      аудио/ввода/STC/waveform/golden/ROM/ZX Dino/ZX Snake/BEEP/+3,
      +3-снимка и 16K уже добавлены);
      отметить ожидаемые ограничения (TZX control-flow/direct-recording,
      keyboard rollover и т. д.)
      и по возможности автоматизировать повторяемые проверки.

- [x] ZX48 ROM command path: `RUN ZX48 ROM <file>` accepts a direct `.TAP`
      path and keeps the load entirely in standard TAP blocks. Binary and
      textual Spectrum BASIC `.BAS` files are wrapped in-memory as a BASIC TAP
      pair; textual numbered listings are tokenized for ROM BASIC before the
      transfer. No audio/pulse loading is introduced by this shortcut
      (2026-12-27).

- [x] `RUN ZX48 ROM …` сохраняет интерактивный ROM-сеанс после остановки
      загрузчика или программы: экран и состояние Z80 не возвращаются в
      shell `ZX>`, а эмуляция продолжается после отпускания клавиши
      (2026-12-27). Клавиша `F2` завершает этот сеанс и возвращает shell.

- [x] Исправлен короткий путь `ZX48 ROM FILE`: если файл не найден в текущем
      каталоге процесса, ZX48 дополнительно проверяет `/MNT/VDISK/FILE`.
      Текстовый `SNAKE.BAS` теперь токенизируется и запускается через ROM;
      phantom line 0 от экспортируемого двухбайтного маркера удаляется.

### Актуализация ROM math oracle 2026-12-29

Проверка ресурсов нашла точные правила ROM в дизассемблере SkoolKit: 33 прохода
умножения и перенос guard-бита в `ADD_BACK` (`L30CA`), округление сложения по
последнему carry `SHIFT_FP` (`L2FDD`), порядок ветвей `SIN/COS/TAN` и `STACK_A`
для `LN` (`L3713`, `L3720`, `L3722`). Исправлены host multiply guard-bit,
финальный carry сложения, исполнение COS/TAN и маркировка вложенного `RE-STACK`
в aligner-е. Для `LN` добавлено точное сопоставление контрольной точки
нормализации по прямому ROM PC `L3720`; два exponent-state раньше сериализовались
в host short form, хотя ROM result boundary уже содержит expanded float.

Runner теперь ждёт завершения загруженной BASIC-программы и удаляет старый
файл перед копированием нового trace, поэтому неполный старый capture не может
выглядеть свежим. Для `LN(2)` выполнен новый QEMU DEEP capture: 14 511 ROM
снимков. Строгая побайтовая проверка на реальных ROM-входах совпадает полностью:
SIN 33/33 (31/31 typed operations), COS 36/36 (34/34), TAN 69/69 (66/66),
ATN 46/46 (43/43), LN 52/52 (47/47), EXP 34/34 (32/32). Снимки сопоставлены
монотонно, каждую host-точку покрывает отдельный ROM snapshot; typed FP-CALC
операции дополнительно проверяются по dispatch target. `make
test-basic-math-alignment` теперь завершается ошибкой, если хотя бы один из шести
отчётов не имеет статуса `exact` или теряет host checkpoint.

Этот результат закрывает сравнение сохранённых representative-векторов
(`SIN(0)`, `COS(π/3)`, `TAN(π/4)`, `ATN(0.5)`, `LN(2)`, `EXP(1)`). Он не
заменяет отдельные branch/boundary тесты для всех входных значений; такие
векторы остаются в numeric regression scope.

### Дизассемблерная сверка математики (2026-12-28)
- [x] Исправить ROM range reduction для `SIN/COS`: L3783, компактный литерал `1/(2*pi)`, кусочная функция `V`.
- [x] Перенести цепочку L3783 (`MUL`, `ADD 1/2`, `INT`, `SUB`, два отдельных удвоения, `ABS` и свёртка) на `zx48_fp`; INT извлекает floor непосредственно из ROM-экспоненты и мантиссы без промежуточного Q16.16 округления. Проверены `make test-basic-numeric`, `make test-basic-math-alignment` и `make test-zx48-fp-snapshots`.
- [x] Убрать не-ROM ветвь `tan(pi/8)` из `ATN`; использовать ветви L37E2 `X` и `-1/X`.
- [x] Зафиксировать различие компактных STK-DATA литералов и развёрнутых пятибайтовых float в документации.
- [x] Перенести полный внутренний путь SIN/COS после получения `W`: пятибайтовые `W²`, `2*W²-1`, series recurrence, cosine fold и финальные `W*series` выполняются через `zx48_fp`.
- [x] Передавать исходные 5 байт ROM-аргумента в тестовый evaluator через `ZX_BASIC_MATH_ARG_BYTES`; `SIN/COS/TAN/ATN` используют их напрямую.
- [x] Перенести `ATN` по L37E2 на `zx48_fp`: raw-вход сохраняется в ветви `|X|<1`; внешняя ветвь выполняет `-1/X`, выбирает `±PI/2`, затем побайтно вычисляет `Y²`, `2*Y²-1`, series recurrence, `Y*series` и `W+term`. Добавлены raw-path проверки для `+100`, `-100` и `1`; `make test-basic-numeric` проходит.
- [x] Перенести raw-FP вычисления `LN` (`L3713`) и `EXP` (`L36C4`) на `zx48_fp`: reduction, ROM-рекуррентный ряд и финальная сборка результата больше не используют Q16.16 на промежуточных шагах. Обе функции явно выполняют `RE-STACK` до дальнейшей арифметики; `EXP` теперь сохраняет отдельный checkpoint `L36C5` перед умножением на `1/LN(2)`. Short integer раскрывается непосредственно в полный пятибайтовый float, без round-trip через Q16.16. Байтовые регрессии покрывают `+1`, `+2`, `-32768`, `-2`, `-1`, `32767` и `65535`, отдельно проверяя отрицательное двухкомплементарное слово. Проверены `make test-basic-numeric`, `make test-basic-math-alignment`, `make test-zx48-fp-snapshots` и сборка `BASIC.ELF`; прямые raw-path регрессии покрывают `LN(2)` и `EXP(1)`.
- [x] Устранить медленную перезапись растущей DEEP-трассы: `/HOME/ZX48.MATH` теперь пишется открытым file descriptor только новыми chunks раз в 128 ROM boundaries; ограниченный 1 МиБ BSS остаётся, а длинный output может превышать этот размер. QEMU single-vector `LN(2)` создал 14 338 полных записей (12,1 МБ), процесс ZX48 загрузился без `process ELF extent invalid`, deep-trace validator и strict aligner прошли.
- [x] Закрыть полное побитовое host↔ROM phase-level сопоставление сохранённых reference-векторов. Исправлены ROM guard/carry semantics, ветвление COS/TAN, nested operator attribution и capture freshness. Aligner сравнивает активный accumulator `STKEND-5`, требует уникальные монотонные ROM snapshots, проверяет dispatch target и имеет отдельную PC-ограниченную точку `LN` normalization (`L3720`). Свежий QEMU DEEP-прогон 2026-12-29: SIN 33/33, COS 36/36, TAN 69/69, ATN 46/46, LN 52/52, EXP 34/34; typed operators соответственно 31/31, 34/34, 66/66, 43/43, 47/47 и 32/32. `make test-basic-math-alignment` требует все шесть статусов `exact`. Охват этого подпункта — по одному сохранённому representative-вектору функции; соседние branch/boundary-векторы закрыты отдельной матрицей ниже.

- [x] Расширить ROM-векторы для граничных ветвей LN/EXP/SIN/COS/TAN/ATN. Для каждого указанного порога сохранены exact raw-входы по одну ULP ниже, на границе и выше; TAN включает ROM Report 6 на полюсе и верхнем соседе. Реальные выводы 48.ROM, изменения host evaluator и регрессии `expect_raw_math` описаны в `docs/ROM_DISASSEMBLY_NOTES.md`. Подтверждено `make test-basic-numeric`; свежие representative DEEP traces для всех шести функций повторно прошли `make test-basic-math-alignment` с полным монотонным побитовым совпадением.

- [x] Сверить `L3449 SERIES GENERATOR`: округлять `2*Z` один раз перед циклом и затем выполнять `MUL/SUB/ADD` с отдельным 5-байтовым round-trip.
- [x] Повторить phase-level сопоставление на ROM-входах: aligner извлекает исходный 5-байтовый операнд перед `STKEND`, передаёт `ZX_BASIC_MATH_ARG_BYTES` вместе с Q16.16 side value и запускает host на тех же байтах; все шесть функций `SIN/COS/TAN/ATN/LN/EXP` используют их напрямую.

- [x] Синхронизировать входные векторы aligner: извлекать аргумент из ROM DEEP trace перед `STKEND` и передавать его host через `ZX_BASIC_MATH_ARG`.
- [x] Записывать тип host-операции в math trace и ограничивать matching соответствующим ROM dispatch target (`ADD=3014`, `SUB=300F`, `MUL=30CA`, `DIV=31AF`, `INT=36AF`, `ABS=346A`, `RE-STACK=3297`). У aligner есть регрессии на правильные/неправильные targets и на неоднозначное позднее совпадение `state`. Адрес SUB подтверждён как `L300F` по таблице literal `+03`; алгоритм сопоставления теперь максимизирует монотонное one-to-one покрытие вместо жадного выбора.

- [x] По дизассемблеру разобрать `L3014/L30CA`, short integer fast-path,
      `INT_FETCH/STORE`, `SHIFT_FP`, полный shift/add и нормализацию; точного
      готового host-клона с ROM semantics в открытых источниках не найдено.
- [x] Выделить `zx48_fp` и проверить доступные ROM snapshots (`SIN`/`EXP` границы);
- [x] Снять и сверить ROM-векторы для положительного и отрицательного
      `ADD_BACK`, границ short integer,
      near-underflow/underflow, максимального нормального значения и overflow.
      Для шести обычных полных `MUL` дополнительно записаны регистры на всех
      33 проходах `PC=312E`; overflow-вектор также подтверждён после 33-го
      прохода. `make test-zx48-fp-rom` и проверка сохранённых
      fixtures проходят. `zx48_fp` теперь используется непосредственно в
      каждой операции recurrence `fixed_rom_series`; это не означает полной
      фазовой совместимости всех функций или замену `long double` во всём
      BASIC evaluator.
- [x] Подключить scalar parser arithmetic к `zx48_fp_add/sub/mul/div`, затем
      сохранить raw значения для decimal literals, unary/parenthesized
      expressions, binary operation chains и scalar LET/READ/defined-function
      variables. Raw literal строится непосредственно по `DEC_TO_FP`:
      integer `V=10V+D`, fraction `N=N/10; V=V+D*N`, E-scale по алгоритму
      `e_to_fp`; legacy Q16.16 projection сохраняется для совместимых
      statement/syscall consumers. У BASIC evaluator пока нет отдельного
      публичного numeric ABI, поэтому перенос `basic_number` в новый
      внешний контракт не требуется до появления такого интерфейса.
      Регрессия подтверждает `0.1` raw-байтами `7D 4C CC CC CC`.
      `LET A=1/3` сохраняет ROM DIV bytes `7F 2A AA AA AA`, используемые при
      `A*3`. Проверены `make test-basic-numeric`,
      `make test-zx48-fp-snapshots`, `make test-basic-math-alignment`,
      `make test-basic-snake`, `make test-basic-space` и сборка `build/BASIC.ELF`.
      `INPUT` scalar сохраняет raw результат expression evaluator. Numeric
      arrays протянуты через scalar expression reads, LET/READ/INPUT, TAP и
      ZXDA v3 SAVE/LOAD/VERIFY; целые POWER используют raw MUL/DIV. `FOR/NEXT`
      использует raw LIMIT/STEP, raw addition и Spectrum FP comparison.
      Регрессии включают INPUT `1/3`, array `1/3*3`, точный ZXDA round-trip,
      большой FOR/NEXT-вектор, raw function return и точные числовые
      comparisons. Дробный POWER, `SQR`, `ASN` и `ACS` теперь сохраняют raw FP.
      `basic_number` используется parser, scalar/array storage,
      `DEF FN` saved arguments и FOR/NEXT frames; `LET/READ/INPUT`, TAP import
      и ZXDA v3 сохраняют структуру целиком. QEMU снял семь ROM display-векторов
      для SQR/ASN/ACS/POWER, которые проверяет `make test-basic-numeric`.
      Матрица `DEC_TO_FP` снята и проверяется в `make test-basic-numeric`;
      незакрыты byte-exact ROM snapshots новых функций и широкие матрицы
      chained operations. Display fixtures сравнивают
      напечатанные независимые ROM результаты с Q16.16 проекцией host и не
      заменяют побайтовые эталоны. После переноса прошли
      `make build/BASIC.ELF`, `make test-basic-numeric`,
      `make test-basic-math-alignment`, `make test-basic-snake`,
      `make test-basic-space` и `git diff --check` (2026-12-29).

### Изолированный ZX48 FP core (2026-12-28)

- [x] Добавлен отдельный `src/user/zx48_fp.c`/`zx48_fp.h` с пятибайтовым
      представлением и операциями `ADD`, `SUB`, `MUL`.
- [x] Добавлена основа пятибайтового `DIV` в `zx48_fp`: полные float и short
      операнды, знак, нормализация и нулевой делитель; host-векторы `1/2`,
      `2/1`, `3/2`, `1/3` и `-1/2` проходят.
- [x] Снять реальные QEMU ROM DEEP-snapshots `DIV` для `1/2`, `1/3`, `1/10`,
      `1/1000`, полного float `1/10`, min-normal `/ 2`, опубликованного
      guard-bit вектора `987654325/1000000000`, min-normal `/ 1` и
      min-normal `/ 1.5`; для каждого вектора зафиксировать 32
      quotient/dividend-shift checkpoint и обе ветви `31FF`. Сохранённая
      трасса `tests/data/zx48-div-rom-fp.trace` подтверждает повторный переход
      `31FF -> DIV_START` вместо `DIV_34TH`.
- [x] Сверить `zx48_fp_div` побайтно с этими девятью ROM-результатами. Векторы
      `1/10` и `987654325/1000000000` подтверждают отсутствие округления вверх
      из-за ошибки `31FF`; исправленный GW03 ROM округляет последний вектор на
      один младший бит вверх.
- [x] Снять отдельные реальные ROM traces для деления на ноль и обеих ветвей
      переполнения: `1/0` проходит `31B7 -> 31AD`, `1/min-normal` доходит до
      `3143 -> 31AD`, а `max-normal/0.5` — до `314F -> 31AD`. Дополнительно
      `max-normal/2` возвращает `FE 7F FF FF FF`, а
      `min-normal/3` переходит в нулевой результат. Независимые TAP-прогоны,
      fixtures и проверки host API покрывают near-underflow, переход в ноль,
      максимальное конечное значение и обе ветви overflow.
- [x] Проверить все 65 025 пар байтов экспоненты DIV (`1..255 × 1..255`) на
      равных, соседних и расходящихся мантиссах, с обоими знаками: новая
      host-регрессия проверяет 650 250 случаев против независимой модели
      `DIVN_EXPT/TEST_NORM`, выведенной из ROM-дизассемблера. Покрыты обычный,
      underflow, minimum-normal и обе overflow-границы.
- [ ] Завершить общую побитовую эквивалентность DIV для всех мантисс и guard-bit
      комбинаций. `zx48_fp_div` формирует 32 retained quotient bits
      restoring-loop-ом без host `/`; известный дефект `31FF` намеренно
      воспроизводится и подтверждён сохранёнными ROM-трассами. Матрица выше
      исчерпывает пары экспонент, но не все пары мантисс. `check_div_mantissa_classes`
      дополнительно проверяет обе границы 128 старших байтов мантиссы в семи
      exponent-профилях, все знаки и 100 000 фиксированно seeded пар; вместе
      эти проверки охватывают 1 935 008 классов/случаев. Свежий QEMU DIV DEEP-
      trace теперь сохраняет `AF` и исходы ветвей `31E0/31E8`; end-to-end
      target требует реальные пути subtract, restore и `SUBN_ONLY` с проверкой
      carry. Это улучшает branch coverage, но не доказывает общую эквивалентность
      для всех остатков и guard-bit комбинаций. Поэтому полный пункт остаётся
      открытым до исчерпывающего анализа входного пространства/оракула.
      Literal-oracle 2026-12-29 также изолировал `1E-20`: после
      `1E-4 / 1e16` ROM даёт `3E 3C E5 08 64`, host — `...63`; поэтому этот
      литерал намеренно исключён из passing DEC_TO_FP fixture до закрытия
      данного класса DIV.
- [x] Добавлена host-регрессия `make test-zx48-fp` для положительных,
      отрицательных и выравниваемых по экспоненте операндов.
- [x] Добавлен `make test-zx48-fp-snapshots`: runner вычисляет операнды из
      DEEP-трасс и побайтно сверяет результат для доступных простых границ
      `SIN` и `EXP` (ноль/единица); далее target расширен арифметическими
      векторами из блока ниже.
- [x] Снять и сохранить QEMU ROM DEEP-векторы для `ADD/MUL`: положительные и
      отрицательные short integers, смешение целого с float, разные экспоненты,
      short-MUL overflow в полный float и умножение с ненулевым младшим остатком.
- [x] Исправить `zx48_fp` по этим векторам: short integer распознаётся по
      нулевой экспоненте, знак и двухбайтовое значение обрабатываются как
      `INT_FETCH/STORE`; `ADD/SUB/MUL` сохраняют short-результат, пока он
      помещается, иначе преобразуют операнды в полный float.
- [x] Расширить `make test-zx48-fp-snapshots`: три прежних граничных snapshots
      плюс 17 реальных арифметических ROM-векторов `ADD/MUL` побайтно
      сверяются с исполняемым runner. Шесть полных `MUL` дополнительно требуют
      ровно 33 ROM register checkpoints; overflow подтверждается отсутствием
      нормального возврата и host status 3. Все проверки проходят.
- [x] Подключить `zx48_fp` к `fixed_rom_series`: `2*Z`, каждое recurrence
      `MUL → SUBTRACT → ADD` и финальное `B(N)-B(N-2)` выполняются byte-level
      операциями core; все подоперации пишутся в host trace. Удалён прежний
      `long double`-round-trip внутри series generator.
- [x] Исправить BASIC-конвертацию short integer по `INT_FETCH/STORE`: layout
      теперь `[00, sign, low, high, 00]`, а не прежнее смещённое поле.
      Добавлены round-trip проверки `1`, `-1`, `32767`, `-32768` и реальные
      токенизированные целые в `test-basic-numeric`.
- [x] Закрыть phase-level matching после 100% монотонного совпадения для шести
      зафиксированных ROM-векторов; текущие результаты и scope указаны выше.
      Host trace включает тип операции, ROM dispatch target проверяется для
      typed FP-CALC операций, а `LN` direct normalization сопоставляется только
      с `L3720`. Short integer decoder отделяет sign marker от little-endian
      word. Тестовый make target проверяет точный статус и количество записей.
- [x] Проверить загруженный `BASIC.ELF` в полной QEMU-сессии через
      `scripts/test-basic-beep-vm.py`: ZXFM открыл `/MNT/VDISK/BEEPTEST.BAS`,
      оба BEEP выполнились вокруг `PAUSE 25`, PCM capture измерил 0.242 с.
      Сценарий поправлен, чтобы переключаться с пустой `/HOME` панели на
      `/MNT/VDISK`; shell launch counter к запуску файла из ZXFM не относится.
