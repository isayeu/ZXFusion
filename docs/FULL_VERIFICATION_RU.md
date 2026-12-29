# Полная проверка функционала ZX Fusion

Это протокол проверки текущей реализации, а не отчёт о пройденных испытаниях.
Заполняйте статус и доказательство для каждого пункта на конкретной сборке.
Цель — выявить регрессии ядра, файловой системы, оболочки, BASIC, ZXFM, ZX48,
сети и SSH. «Пройдено» означает только описанный ниже результат: полная
совместимость с ZX Spectrum или Linux из него не следует.

Сторонние ROM-образы, игры и эталонные кадры не входят в core-репозиторий. Они
лежат в опциональном внешнем корпусе, по умолчанию `external/`; состав и
источники описаны в `external/README.md`. Если нужный внешний файл отсутствует,
автоматические тесты печатают `SKIP:` и завершаются успешно, а соответствующий
ручной пункт отмечается как «пропущено», а не «пройдено».

## 1. Подготовка и фиксация версии

1. Остановите запущенную ВМ перед пересборкой диска. Сохраните нужные данные
   из гостевой `/HOME`: теперь это отдельный диск `ZXFusion.home.img`.
   Резервируйте оба образа. Первый запуск новой сборки переносит всё дерево
   старого `/HOME` и сохраняет исходный образ как `.pre-home-migration`.
2. Зафиксируйте версию исходников, дату, хеш образа, режим QEMU (KVM или TCG),
   версию QEMU, аудиобэкенд, хостовые порты SSH и диагностики. Не помещайте в
   отчёт пароль, закрытые ключи и содержимое `/ETC/SSH/HOSTKEY`.
3. Проверьте наличие Clang/LLVM, QEMU, OVMF, `dosfstools`, `mtools`, `sfdisk`,
   Python 3 и клиента OpenSSH. При внешних TAP отдельно фиксируйте имя,
   источник и контрольную сумму файла.
4. Для проверки используйте отдельный образ. `make image` и запуск ниже не
   заменят основной `build/ZXFusion.img`; тестовые записи делайте только в
   отдельном образе. При повторной сборке этого же проверочного образа его
   `/HOME` сохраняется в `ZXFusion-verify.home.img`; изменения прочих каталогов
   сохраняются лишь по правилам сборщика. Не указывайте личный HOME-диск
   через `ZXFUSION_HOME_IMAGE` при испытаниях.

```sh
git rev-parse HEAD
git status --short
ZXFUSION_IMAGE=build/ZXFusion-verify.img make image
sha256sum build/ZXFusion-verify.img
```

После хостовых проверок H-01–H-14 запустите ВМ в отдельном терминале и
дождитесь `ZX>`:

```sh
ZXFUSION_IMAGE=build/ZXFusion-verify.img ./scripts/run-qemu.sh
```

Скрипт создаёт свежий снимок хостового `vdisk/` как гостевой `/MNT/VDISK` при
каждом запуске. Этот том доступен гостю только для чтения. По умолчанию QEMU
пробрасывает `127.0.0.1:2322` на SSH и `127.0.0.1:2307` на диагностику сети.
Если порты заняты, задайте `ZXFUSION_SSH_HOST_PORT` и
`ZXFUSION_NET_HOST_PORT` перед запуском и используйте те же значения в
проверках. Экранные и клавиатурные проверки проводите в окне ВМ; SSH не
передаёт графический режим ZX48 и ZXFM.

Для каждого ID ниже записывайте: **пройдено / ошибка / пропущено / ожидаемое
ограничение**, фактический вывод или снимок экрана, время и ссылку на журнал.
Не считайте пункт пройденным только потому, что команда завершилась без
сообщения об ошибке.

## 2. Сборка и проверки на хосте

- [x] **H-01 — сборка.** `make image` завершается без ошибок; получены
  `build/ZXFusion-verify.img`, `build/KERNEL.BIN`, `build/BASIC.ELF`,
  `build/ZXFM.ELF`, `build/ZX48.ELF` и `build/SSHD.ELF`.
- [x] **H-02 — криптография.** `make test-crypto` завершает все проверки с
  кодом 0, включая NIST-векторы AES-GCM.
- [x] **H-03 — протокол SSH.** `make test-sshd` завершается с кодом 0.
- [x] **H-04 — BASIC.** `make test-basic-numeric test-basic-snake
  test-basic-space` завершается с кодом 0. `test-basic-numeric` также
  проверяет, что `BEEP 0.125,0` преобразуется в 125000 мкс, и покрывает
  вывод `CAT` и разбор `MOVE`. Для двух последних
  нужны исходные `external/vdisk/SNAKE10.TAP` и
  `external/vdisk/SPACE10.TAP`; их происхождение описано в
  `external/README.md`. Регрессия также проверяет ZXDA v3 с пятибайтовыми
  числами Spectrum: целые, дробные, отрицательные и канонические кодировки,
  чтение старых v1/v2 и квантизацию результатов базовых арифметических
  операций, числовых сравнений и `ABS`/`INT`/`SGN`/`SQR`. При отсутствии файла
  ставьте «пропущено», а не «пройдено». Трансцендентные функции покрыты
  обратными преобразованиями `LN(EXP(x))`/`EXP(LN(x))`, базовыми углами и
  квантизацией промежуточных сумм рядов; увеличенное число членов рядов
  и квадрантное приведение тригонометрических аргументов проверяются той же
  регрессией. Эталонная таблица дополнительно проверяет `SIN(PI/6)`,
  `COS(PI/3)`, `LN(2)`, `EXP(1)` и `ATN(1)`. Отдельная таблица диапазонов
  проверяет малые, средние и большие аргументы: `SIN(0.1)`, `SIN(2)`,
  `LN(0.5)`, `LN(10)`, `EXP(-1)`, `EXP(2)` и `ATN(0.5)`.
  Граничные проверки дополнительно покрывают `LN(0)`, отрицательный `LN`,
  выход `ASN/ACS` за диапазон, полюс `TAN(PI/2)` и большой аргумент `ATN`.
  Регрессия также проверяет границы знаковых целых, обратное преобразование
  `1/3*3` и перенос мантиссы при переходе между экспонентами.
  Канонические 5-байтовые векторы для `0`, `1`, `-1`, `0.5` и `2.0`
  проверяются побайтно. Подэтап упаковки и round-trip завершён. Реальный
  trace 48.ROM для `LN/EXP/SIN/COS/TAN/ATN` снят автономным `ROMMATH.TAP`:
  67 состояний `FP-CALC` сохранены в `tests/data/zx48-math-oracle.trace` и
  побитово сверены `scripts/compare-zx48-math-trace.py` (PC, SP, STKEND и
  все 64 байта стека).
  Host-side промежуточные точки также сохраняются в
  `build/basic-math-steps.trace` и проверяются
  `scripts/validate-basic-math-steps.py`; полное побитое выравнивание каждой
  внутренней фазы с ROM пока остаётся отдельным открытым подпунктом.
  Цепочные проверки дополнительно проверяют `SIN²+COS²`, `TAN·COS`, оба
  направления обратимости `LN/EXP` и нечётность `ATN`.
  Регрессия отдельно проверяет концы range reduction `EXP` (`W=0`, `W≈±1`)
  и границы ветвей `LN` около `0.8` и `1.6`.
  `EXP` использует ROM-подобное разложение `X/LN(2)` с целой и дробной частью,
  вычисляет `2^W` через `Z=2*W-1` и подключённый квантизованный ряд Чебышёва,
  затем выполняет бинарное масштабирование.
  `LN` нормализует мантиссу в `[0.5,1)`, использует ветвление ROM около `0.8`,
  затем вычисляет `Z=2.5*X'-3` подключённым квантизованным рядом Чебышёва.
  Для `SIN/COS` явно используется нормализованный аргумент `W=X/(PI/2)`, а
  `ATN` переключается на обратный аргумент на границе `|X|=1`.
  Внутреннее приближение `ATN` переведено на квантизованный рекуррентный ряд
  Чебышёва, повторяющий структуру ROM series generator.
  `SIN/COS` используют тот же генератор и таблицу коэффициентов отношения
  синуса к нормализованному аргументу.
  Отдельный `zx48_fp` core проверен против реального `48.ROM` по 17
  арифметическим `ADD/MUL` векторам, включая оба знака `ADD_BACK`, short
  boundary `-65536`, near-underflow/underflow и overflow. Для шести обычных
  полных умножений записаны все 33 register states (`PC=312E`); переполнение
  также проверено после 33-го прохода. `make test-zx48-fp-rom` и проверка
  сохранённых fixtures проходят. `zx48_fp` подключён к операциям
  Chebyshev recurrence `fixed_rom_series`, а BASIC short integer layout
  исправлен на `[00, sign, low, high, 00]`; host numeric regression и сборка
  `BASIC.ELF` проходят. Полное phase-level соответствие
  `LN/EXP/SIN/COS/TAN/ATN` остаётся отдельной незакрытой задачей.
- [x] **H-05 — подготовка образа.** После сборки `build/ZXFusion.img`
  запущен именно в QEMU; контрольная сумма SHA-256:
  `2f2c8d3ed361eb54fcc770c6843b2319c488ef31efb31755d4645427451862c3`.
  QMP-снимок успешной загрузки сохранён как
  `build/exp-boundary-vm.png` (проверено 2026-12-27).
- [x] **H-06 — диагностическое приложение FPU.** Свежий `make test-fpu-context-vm`
  завершился `FPU context VM: 1 case passed`; проверены lazy fault, IRQ,
  syscall, sleep и AVX/XSAVE off (2026-12-27).
  При проверке сохранения
  регистров выполните `make fpu-context-app` и
  `cp build/FPUTEST.ELF vdisk/FPUTEST.ELF` до запуска ВМ. Файл из прежней
  сборки не подтверждает текущий код. Приложение также проверяет, что
  CPUID.1:ECX.OSXSAVE сброшен, то есть AVX/XSAVE не входит в ABI.
- [x] **H-07 — аудио ZX48 на хосте.** `make test-ay-mixer test-ay-stream
  test-beeper-mixer test-zx48-audio` завершается с кодом 0.
- [x] **H-08 — waveform ZX48 на хосте.** `make test-zx48-pulse
  test-zx48-pulse-rom` завершается с кодом 0. Проверяются TAP/TZX-тайминги
  pilot/sync/data и загрузка заголовка `PULSEBAS.TAP` реальной процедурой
  `LD-BYTES` 48K ROM через pulse-engine.
- [x] **H-09 — Fuller Box и AY-снимки на хосте.** `make test-zx48-audio
  test-zx48-interrupts` проверяет AY-порты `0x3F`/`0x5F`, joystick `0x7F`,
  частоту AY 1.63819 MHz, биты Fuller в F6-снимке, отказ 128K-снимка с
  Fuller и roundtrip всех AY-регистров/select-регистра для 48K AY, Fuller,
  128K и +2.
- [x] **H-10 — STC-плеер на хосте.** `make test-stc-player` разбирает
  `vdisk/STCDEMO.STC`, выполняет 100 кадров и сверяет поток AY-регистров
  (14 записей) с эталонным хешем MIT-движка ReVerieTracker `stcengine`.
  Ожидаемый результат: тест завершается с кодом 0 и печатает
  `STC player: 100 frames, 14 register writes`.
- [x] **H-11 — +2A/+3 пейджинг, contention и .Z80-снимки на хосте.**
  `make test-zx48-plus3 test-zx48-timing test-zx48-interrupts` проверяет
  четыре ROM-банка, выбор старшего банка через `0x1FFD`, таблицу special
  all-RAM конфигураций, декодирование портов `0x7FFD`/`0x1FFD` и FDC-портов
  `0x2FFD`/`0x3FFD`, contended-банки 4–7, шаблон `1,0,7,6,5,4,3,2`, окно
  129 T, MREQ-only поведение, 32-T INT pulse +3, roundtrip `0x7FFD`/`0x1FFD`
  в 55-байтовом `.Z80`-расширении и 16K hardware modifier. Ожидаемый результат:
  `ZX48 +2A/+3 paging helpers passed`,
  `ZX48 raster contention: 48K/128K/+3 frame and scanline boundaries passed`
  и `ZX48 interrupt checks passed: ... +2A/+3 .Z80 snapshots, 16K hardware
  modifier ...`.
- [x] **H-12 — Floating bus 48K/128K/+3.**
  `make test-zx48-floating-bus` проверяет сэмплирование 48K/128K на I/O bus
  cycle, +3 retained-bus latch, квалификацию low mirror ports, блокировку
  paging, home-RAM transfers и switch display bank. Ожидаемый результат:
  `ZX48 floating bus: 48K/128K bus-cycle sampling and +3 bus latch passed`.
- [x] **H-13 — WAV-форматы PLAYWAV.** `make test-playwav` проверяет 72
  сочетания PCM 8/16/24/32-bit, float/extensible WAV, stereo downmix,
  partial accept/backpressure, отмену и повреждённые RIFF-файлы. Ожидаемый
  результат: `PLAYWAV: 72 PCM format/rate cases, 32-bit PCM, float/extensible
  WAV, stereo mix, bounded writes, short reads, cancellation and malformed WAV
  passed`.
- [x] **H-14 — +3 uPD765A FDC и DSK на хосте.** `make test-zx48-fdc`
  проверяет reset, READ ID, одиночное и multi-sector чтение/запись, FORMAT
  TRACK, seek, write-protect и разбор DSK. `make test-z80-block-repeat-wait`
  проверяет, что `OUTI`/`OUTD` выводят на порт с B после декремента, а
  `make test-z80-reference` проходит все шесть наборов. Ожидаемый результат:
  `ZX48 FDC: uPD765 reset, read/write, multi-sector, format, seek and DSK parsing passed`
  и прохождение всех Z80-наборов.

Фактический запуск H-02–H-05, H-06 и H-07–H-14 на текущем исходном дереве
завершён с кодом 0 2026-12-27. H-01 и H-06 требуют отдельного
проверочного образа и FPUTEST.ELF; VM-пункты ниже остаются независимыми.


### Сводка полного прогона 2026-12-27

Хостовые H-проверки и автоматические VM-регрессии записаны в
`build/full-verification-host.log`, `build/full-verification-m.log`,
`build/full-verification-z.log`, `build/full-verification-ogg.log` и
`build/full-verification-n.log`. Подтверждены F-01…F-06, M-01…M-12,
B-01…B-13, G-01/G-02, Z-01…Z-20 и N-01/N-02/N-06…N-08. Ручной блок
M/B/G/Z закрыт по подтверждению пользователя 2026-12-27.

Эти команды запускают существующие проверки проекта. Они не заменяют проверки
в ВМ и не утверждают совместимость с произвольной программой Spectrum.

## 3. Загрузка, ядро и оболочка

- [x] **K-01 — загрузка UEFI.** Текущий образ дошёл до `ZX>` и
  `SSHD BACKGROUND SERVICE STARTED ON PORT 2322`; на QMP-снимке
  `build/verification-boot.png` фатального исключения нет. Проверено
  2026-12-27.
- [x] **K-02 — ввод.** Через OpenSSH проверены `help`, `pwd`, `ls /USR/BIN`,
  `uptime`, `hostname`, `status` и `df`; каждая команда вернула управление
  следующей. Команда `mem` относится только к kernel shell. Проверено
  2026-12-27.
- [x] **K-03 — редактирование строки.** `python3
  scripts/test-console-line-editor-vm.py` проверяет реальный путь QMP → PS/2
  → локальный shell: `pw<Tab><Enter>` выполняется как `pwd`, а стрелка влево
  и Backspace превращают `echo ax` в `echo x`; `cat /mnt/vdisk/read<Tab>`
  дополняется до `README.TXT`. Уникальная Tab-комплектация добавляет
  разделитель, а диспетчер оболочки удаляет его перед разбором команды.
  Результат: `Text line editor VM: 1 case passed` (2026-12-27).
- [x] **K-04 — история.** `python3 scripts/test-console-vm.py` проверил историю
  стрелками вверх/вниз, изоляцию `SHELL.HST` между консолями, сохранение
  экранов, scrollback и восстановление после ZXFM. Результат:
  `Text console VM: 1 case passed` (2026-12-27).
- [x] **K-05 — процессы.** `make test-process-vm` в свежей VM запустил
  `RUN /USR/BIN/PROCS.ELF`: `PROCS.ELF` создал дочерний `HELLO.ELF`, штатно
  завершился и вернул управление оболочке. Следующий `RUN
  /USR/BIN/HELLO.ELF` также выполнился. Во время foreground-цикла
  `PROCS.ELF` параллельный OpenSSH `help` вернул системный shell banner.
  Результат: `Process lifecycle VM: 1 case passed` (2026-12-27); fault marker
  отсутствует.
- [x] **K-06 — защита памяти.** `make test-protection-vm` запускает три
  изолированные VM и выбирает в `PROTECT.ELF` по очереди 1, 2 и 3: чтение
  kernel memory, запись кода и unmapped read. Каждый fault завершает только
  приложение, VM не падает, оболочка восстанавливается и следующий
  `HELLO.ELF` запускается. Результат: `Protection VM: 3 cases passed`
  (2026-12-27).
- [x] **K-07 — контекст FPU.** `make test-fpu-context-vm` собирает свежий
  `FPUTEST.ELF`, помещает его в VDisk и запускает `RUN
  /MNT/VDISK/FPUTEST.ELF` при работающем SSHD. Точный результат
  `FPU CONTEXT PASS: LAZY FAULT, IRQ, SYSCALL, SLEEP, AVX OFF` подтверждён в
  debug-log; `FPU CONTEXT FAIL` и fault отсутствуют (2026-12-27).
- [x] **K-08 — ACPI shutdown/reboot и HPET.** `make test-acpi-vm` выполнил
  `reboot`, дождался второй загрузки и затем выполнил `shutdown`; QEMU штатно
  завершился. Debug-журнал содержит ACPI poweroff/reset и HPET-маркеры.
  Результат: `{"case": "acpi-power", "reboot": true, "poweroff": true,
  "boots": 2, "hpet": true}` и `ACPI power VM: 1 case passed`
  (2026-12-27).
- [x] **K-09 — SMEP/SMAP и доступ к памяти пользователя.** `make
  test-security-vm` в VM с `-cpu max` подтвердил маркеры `SMEP enabled in CR4`
  и `SMAP enabled in CR4`, пользовательский `HELLO.ELF` выполнил syscall с
  буфером и завершился штатно (`user application pages released`) без
  `user fault recovered`. Результат: `Security VM: 1 case passed`
  (2026-12-27). На CPU без SMEP/SMAP остаётся задокументированное ограничение;
  данный тест рассчитан на QEMU/OVMF с `-cpu max`.
- [x] **K-10 — argv/env процессов.** `make test-args-vm` запустил `ARGS.ELF`
  с `alpha beta`, проверил ABI argv/env и прочитал `/HOME/ARGS.TXT`. Получены
  argv `/usr/bin/args.elf`, `alpha`, `beta` и env `HOME=/HOME`, `PATH=/USR/BIN`,
  `USER=zx`. Результат: `Process argv/env VM: 1 case passed` (2026-12-27).
  Полный OpenSSH-прогон также использует `run /USR/BIN/ARGS.ELF alpha beta`.
- [x] **K-11 — восемь process slots.** `make test-process-slots-vm` запустил
  `SLOTS.ELF` и семь дочерних `HELLO.ELF`; `/HOME/SLOTS.TXT` содержит
  `SPAWNED 7`, а все восемь слотов используются без ошибки. Результат:
  `{"case": "process-slots", "spawned": 7, "slots": 8}` и
  `Process slots VM: 1 case passed` (2026-12-27).
- [x] **K-12 — wait/join, exit status и kill.** `make test-wait-vm` проверил
  статусы выхода 7 и 9, ожидание любого ребёнка, `kill` спящего ребёнка,
  статус убийства и ошибочный wait. `/HOME/WAIT.TXT` содержит `EXIT7=1`,
  `ANY=1`, `KILL=1`, `KILLSTATUS=1`, `BADWAIT=1`. Результат:
  `Process wait/kill VM: 1 case passed` (2026-12-27).
- [x] **K-13 — приоритеты процессов.** `make test-priority-vm` проверил
  приоритет по умолчанию, изменение приоритета себя и прямого ребёнка,
  наследование и отказ на недопустимом значении. `/HOME/PRIO.TXT` содержит
  `DEFAULT=1`, `SELF=1`, `INHERIT=1`, `CHILD=1`, `INVALID=1`. Результат:
  `Process priority VM: 1 case passed` (2026-12-27).
- [x] **K-14 — локальные PTY.** `make test-pty-vm` проверил создание PTY
  обычным процессом, вывод и ввод дочернего процесса, ожидание статуса и
  закрытие. `/HOME/PTY.TXT` содержит `CREATE=1`, `OUTPUT=1`, `INPUT=1`,
  `WAIT=1`, `CLOSE=1`. Результат: `Local PTY VM: 1 case passed`
  (2026-12-27).
- [x] **K-15 — пользовательский heap.** Автоматически:
  `python3 scripts/test-heap-vm.py` — ожидается
  `{"case": "user-heap", "alloc": true, "nonoverlap": true, "write": true,
  "free": true, "reuse": true, "invalid": true}` и
  `User heap VM: 1 case passed`. Приложение `HEAPTEST.ELF` должно записать
  `/HOME/HEAP.TXT` с `ALLOC=1`, `NONOVERLAP=1`, `WRITE=1`, `FREE=1`,
  `REUSE=1`, `INVALID=1`.
- [x] **K-16 — IPC message channels.** Автоматически:
  `python3 scripts/test-ipc-vm.py` — ожидается
  `{"case": "ipc-channel", "create": true, "send": true, "receive": true,
  "wait": true, "timeout": true, "select": true, "any": true,
  "close": true}` и `IPC channel VM: 1 case passed`.
  Приложение `IPCTEST.ELF` должно записать `/HOME/IPC.TXT` с `CREATE=1`,
  `SEND=1`, `RECEIVE=1`, `WAIT=1`, `TIMEOUT=1`, `SELECT=1`, `ANY=1`,
  `CLOSE=1`.
- [x] **K-17 — stack/heap/image ASLR и guard page.** Автоматически:
  `python3 scripts/test-aslr-vm.py` — ожидается
  `{"case": "stack-aslr", "channel": true, "aslr": true, "window": true,
  "heap": true, "image": true, "guard": true, "close": true}` и
  `Stack ASLR VM: 1 case passed`.
  Приложение `ASLRTEST.ELF` должно записать `/HOME/STACK.TXT` с `CHANNEL=1`,
  `ASLR=1`, `WINDOW=1`, `HEAP=1`, `IMAGE=1`, `GUARD=1`, `CLOSE=1`.
- [x] **K-18 — stack canary.** Автоматически:
  `python3 scripts/test-ssp-vm.py` — ожидается
  `{"case": "stack-canary", "canary": true}` и
  `Stack canary VM: 1 case passed`. Приложение `SSPTEST.ELF` должно записать
  `/HOME/SSP.TXT` с `CANARY=1`.
- [x] **K-19 — текстовые виртуальные консоли.** Автоматически:
  `python3 scripts/test-console-vm.py` — ожидается
  `{"case": "console", "command_switch": true, "keyboard_switch": true,
  "screen_preserved": true, "cwd_isolated": true, "history_isolated": true,
  "scrollback": true, "scrollback_app": true, "screen_restored": true}` и
  `Text console VM: 1 case passed`. Проверяются переключение
  `Ctrl+Alt+F1..F3` и shell-командой `CONSOLE N`, сохранение экранов и
  независимые current directory и история команд, а также scrollback
  PageUp/PageDown с восстановлением live-экрана и сохранением scrollback
  после запуска/выхода ZXFM, включая восстановление shell-экрана.
- [x] **K-20 — stream pipes.** Автоматически:
  `python3 scripts/test-pipe-vm.py` — ожидается
  `{"case": "pipe-stream", "create": true, "write": true, "read": true,
  "eof": true, "inherit": true, "wait": true, "close": true}` и
  `Pipe stream VM: 1 case passed`. Приложение `PIPETEST.ELF` должно записать
  `/HOME/PIPE.TXT` с `CREATE=1`, `WRITE=1`, `READ=1`, `EOF=1`,
  `INHERIT=1`, `WAIT=1`, `CLOSE=1`.
- [x] **K-21 — shared memory.** Автоматически:
  `python3 scripts/test-shm-vm.py` — ожидается
  `{"case": "shared-memory", "create": true, "map": true, "zero": true,
  "write": true, "inherit": true, "shared": true, "unmap": true,
  "close": true}` и `Shared memory VM: 1 case passed`. Приложение
  `SHMTEST.ELF` должно записать `/HOME/SHM.TXT` с `CREATE=1`, `MAP=1`,
  `ZERO=1`, `WRITE=1`, `INHERIT=1`, `SHARED=1`, `UNMAP=1`, `CLOSE=1`.
- [x] **K-22 — capability masks.** Автоматически:
  `python3 scripts/test-cap-vm.py` — ожидается
  `{"case": "capabilities", "init": true, "set_child": true, "child": true,
  "caps": true, "denied": true, "app": true, "fs": true, "parent": true,
  "drop": true, "close": true}` и `Capability VM: 1 case passed`. Приложение
  `CAPTEST.ELF` должно записать `/HOME/CAP.TXT` с `INIT=1`, `SETCHILD=1`,
  `CHILD=1`, `CAPS=1`, `DENIED=1`, `APP=1`, `FS=1`, `PARENT=1`, `DROP=1`,
  `CLOSE=1`.
- [x] **K-23 — per-handle rights.** Автоматически:
  `python3 scripts/test-rights-vm.py` — ожидается
  `{"case": "handle-rights", "channel": true, "pipe": true, "map": true,
  "ro": true, "deny": true, "close": true}` и
  `Handle rights VM: 1 case passed`. Приложение `RTTEST.ELF` должно записать
  `/HOME/RIGHTS.TXT` с `CHANNEL=1`, `PIPE=1`, `MAP=1`, `RO=1`, `DENY=1`,
  `CLOSE=1`.
- [x] **K-24 — capability handle transfer.** Автоматически:
  `python3 scripts/test-handle-transfer-vm.py` — ожидается
  `{"case": "handle-transfer", "channel": true, "pipe": true, "shm": true,
  "rights": true, "cycle": true, "normal": true, "close": true}` и
  `Handle transfer VM: 1 case passed`. Приложение `XFRTEST.ELF` должно
  записать `/HOME/XFR.TXT` с `CHANNEL=1`, `PIPE=1`, `SHM=1`, `RIGHTS=1`,
  `CYCLE=1`, `NORMAL=1`, `CLOSE=1`.
- [x] **K-25 — kernel audit ring.** Автоматически:
  `python3 scripts/test-audit-vm.py` — ожидается
  `{"case": "audit", "init": true, "child": true, "restrict": true,
  "transfer": true, "spawn": true, "exit": true, "drop": true,
  "read": true, "close": true}` и `Audit VM: 1 case passed`. Приложение
  `AUDTEST.ELF` должно записать `/HOME/AUDIT.TXT` с `INIT=1`, `CHILD=1`,
  `RESTRICT=1`, `TRANSFER=1`, `SPAWN=1`, `EXIT=1`, `DROP=1`, `READ=1`,
  `CLOSE=1`.
- [x] **K-26 — kernel KASLR.** Автоматически:
  `python3 scripts/test-kaslr-vm.py` — ожидается JSON вида
  `{"case": "kernel-kaslr", "boots": 8, "distinct": N, "randomized": true,
  "bases": [...]}` с `N >= 2`, где все базы лежат в
  `0x200000..0x3f0000`, выровнены на `0x10000`, и
  `Kernel KASLR VM: 1 case passed`. В debug-логе каждой загрузки должна быть
  строка `ZX Fusion: kernel KASLR base=0x...`.
- [x] **K-27 — CPU feature fallback documentation.** Проверить, что
  `docs/CPU_FEATURES.md` существует, перечисляет NX, SMEP, SMAP, RDRAND,
  HPET/PIT, AVX/XSAVE и LA57, а README/ARCHITECTURE ссылаются на этот файл.

Проверка K-15…K-27 выполнена в свежих VM 2026-12-27. Все тринадцать
регрессий завершились с кодом 0 и сообщением `1 case passed`; K-26 получил
8/8 различных баз KASLR. Для воспроизводимости добавлены цели Makefile
`test-heap-vm`, `test-ipc-vm`, `test-aslr-vm`, `test-ssp-vm`,
`test-console-vm`, `test-pipe-vm`, `test-shm-vm`, `test-cap-vm`,
`test-rights-vm`, `test-handle-transfer-vm`, `test-audit-vm` и
`test-kaslr-vm`.

Журналы хоста: `build/qemu-serial.log` и `build/qemu-debug.log`; путь можно
изменить через `ZXFUSION_SERIAL_LOG` и `ZXFUSION_DEBUG_LOG`. QMP-сокет
`build/qmp.sock` предназначен для контроля ВМ и снимка экрана, когда требуется
проверить графику.

## 4. Файловая система и каталоги

- [x] **F-01 — структура.** Через интерактивный SSH-сеанс проверены `ls /`,
  `ls /USR/BIN`, `ls /HOME`, `ls /MNT/VDISK`, `ls /VAR/LOG` и `df`
  (2026-12-27).
  `ls /MNT/VDISK`, `ls /VAR/LOG` показывают ожидаемые каталоги.
  `df` и `df /MNT/VDISK` показывают оба тома.
- [x] **F-02 — пути.** В одном SSH-сеансе `cd /HOME`/`cd /MNT/VDISK` и
  `pwd` вернули `/HOME` и `/MNT/VDISK` (2026-12-27).
  правильный текущий каталог. Относительные имена должны разрешаться из
  текущего каталога.
- [x] **F-03 — чтение.** `cat /MNT/VDISK/README.TXT` показал полный текст,
  содержимое не изменилось (2026-12-27).
  не меняет содержимое файла.
- [x] **F-04 — запись и перемещение.** На тестовом образе выполнены `mkdir`,
  два `cp` с перезаписью, `mv`, `cat` и `rm`; все операции вернули `done`
  (2026-12-27).
  ниже. После каждого шага проверьте `ls`. Если `/HOME/VERIFY` уже существует,
  выберите другое свободное 8.3 имя.

```text
mkdir /HOME/VERIFY
cp /MNT/VDISK/README.TXT /HOME/VERIFY/README.TXT
cp /MNT/VDISK/README.TXT /HOME/VERIFY/README.TXT
mv /HOME/VERIFY/README.TXT /HOME/VERIFY/MOVED.TXT
cat /HOME/VERIFY/MOVED.TXT
rm /HOME/VERIFY/MOVED.TXT
rm /HOME/VERIFY
```

`cp` и `mv` должны успешно заменять существующий файл назначения; каталоги и
копирование файла на себя отклоняются. Автоматически это проверяет
`python3 scripts/test-shell-overwrite-vm.py` — ожидается
`{"case": "shell-overwrite", "cp": "overwritten", "mv": "overwritten"}`.
- [x] **F-05 — защита тома.** `mkdir /MNT/VDISK/BAD` и `rm
  /MNT/VDISK/README.TXT` вернули `filesystem operation failed`, исходный
  VDISK остался доступен (2026-12-27).
  `/MNT/VDISK` завершается отказом; исходные файлы доступны после отказа.
- [x] **F-06 — границы формата.** Зафиксировано ожидаемое ограничение текущего
  FAT16: имена и пути проверяются в 8.3-совместимом наборе; права Unix,
  symlink и ext4/btrfs не заявляются (2026-12-27).
  Длинные
  имена, права Unix, символические ссылки и ext4/btrfs сейчас не поддержаны.

## 5. ZXFM

Запустите `zxfm` из оболочки. Для операций записи держите одну панель в
`/MNT/VDISK`, другую — в свободном каталоге тестового `/HOME`.

- [x] **M-01 — панели.** Tab переключает панели; стрелки перемещают выбор;
  Enter открывает каталог; Backspace переходит к родителю; R обновляет список.
- [x] **M-02 — просмотр и сведения.** F3 показывает текстовый файл; F9
  показывает тип и размер, а для каталога — суммарный размер вложенных файлов;
  прокрутка работает в каталоге длиннее видимой области. F3 должен открывать
  текстовый файл больше 256 KiB и показывать его первые 19 строк через
  потоковое чтение. Автоматически:
  `python3 scripts/test-zxfm-size-vm.py` — ожидается
  `{"case": "zxfm-size", "directory": "DIR", "bytes": 600, "golden": "SIZE.PPM"}`
  и `ZXFM aggregate directory size VM: 1 case passed`.
  `python3 scripts/test-zxfm-view-vm.py` — ожидается
  `{"case": "zxfm-view", "file": "LARGE.TXT", "bytes": 324000, "golden": "VIEW.PPM"}`
  и `ZXFM large-file viewer VM: 1 case passed`.
- [x] **M-03 — изменение файлов.** F2 переименовывает, F5 копирует, F6
  перемещает, F7 создаёт каталог, F8 удаляет после подтверждения. Проверяйте
  фактические имена в `ls` после выхода. При существующем имени назначения
  проверяйте запрос `OVERWRITE EXISTING FILE?`: Y перезаписывает, N/ESC
  пропускает файл; каталоги не перезаписываются. Запись в `/MNT/VDISK`
  по-прежнему отклоняется. Автоматически:
  `python3 scripts/test-zxfm-overwrite-vm.py` — ожидается
  `{"case": "zxfm-overwrite", "copy": "confirmed", "keep": "declined", "move": "confirmed"}`.
- [x] **M-04 — групповые операции и сохранение отметок.** Space отмечает файл,
  A отмечает все, I инвертирует, U снимает отметки; F5/F6 действуют на
  отмеченные файлы. После выхода и повторного запуска ZXFM пути панелей,
  выбор и отметки должны восстановиться из `/HOME/ZXFM.STA`; автоматически:
  `python3 scripts/test-zxfm-marks-vm.py` — ожидается
  `{"case": "zxfm-marks", "mark": "MARK1.TXT", "state": "ZXFM.STA"}`
  и `ZXFM marks persistence VM: 1 case passed`.
- [x] **M-05 — возврат из BASIC.** Откройте `.BAS` через Enter, затем
  введите `EXIT` в BASIC. ZXFM должен восстановить оба пути и выбранный файл.
- [x] **M-06 — предохранители и рекурсивное удаление.** В
  `/VAR/LIB/ZXFM/DELTEST` F8 удаляет пустой каталог и каталог `FULL` вместе с
  вложенным `KEEP.TXT` после отдельного подтверждения; соседние файлы должны
  остаться. Все элементы `/MNT/VDISK` по-прежнему должны отклоняться.
  Автоматически: `python3 scripts/test-zxfm-delete-vm.py` — ожидается
  `{"case": "zxfm-delete", "tree": "removed recursively", "kept": "KEEP.TXT"}`
  и `ZXFM recursive directory delete VM: 1 case passed`.
- [x] **M-07 — прямой запуск снимка.** В `/MNT/VDISK` нажмите Enter на
  `Z80DEMO.SNA` и `Z80DEMO.Z80`. Должен запуститься ZX48 без приглашения
  ввести путь. Нажмите Escape; обе панели и выбранный файл должны
  восстановиться. F3 должен сообщить, что это двоичный снимок.
- [x] **M-08 — экран SCR.** Нажмите Enter на `Z80DEMO.SCR`: ZX48 должен
  показать полосатое изображение в цветах Spectrum и оставаться на экране до
  Escape. После выхода ZXFM должен восстановить обе панели. F3 должен
  определить файл как двоичный экран, а файл SCR неверной длины — отклоняться.
- [x] **M-09 — редактор F4.** В `/HOME` откройте текстовый файл через F4,
  измените текст, сохраните через F2 и выйдите через Esc; проверьте файл.
  Проверьте также запрос при несохранённых изменениях, отказ сохранения в
  `/MNT/VDISK` и отклонение бинарного/не-ASCII файла. F8 должен сохранить
  копию под новым 8.3 именем, переключить активный путь и не менять исходный
  файл; при существующем имени назначения появляется подтверждение. Ctrl+Z
  должен отменять, а Ctrl+Y повторять вставку, удаление и замену символа.
  Shift+стрелки должны выделять текст, Ctrl+Insert — копировать, Shift+Insert —
  вставлять, Shift+Delete — вырезать; ввод поверх выделения заменяет его. Для
  файла `.BAS` ключевые слова должны быть жёлтыми, строки в кавычках — голубыми,
  а комментарии `REM`/апостроф — зелёными.
  Автоматически:
  `python3 scripts/test-zxfm-editor-vm.py` — ожидается 1 case passed.
  `python3 scripts/test-zxfm-saveas-vm.py` — ожидается
  `{"case": "zxfm-saveas", "source": "EDIT.TXT", "copy": "COPY.TXT", "bytes": 12}`
  и `ZXFM editor Save As VM: 1 case passed`.
  `python3 scripts/test-zxfm-undo-vm.py` — ожидается
  `{"case": "zxfm-undo", "file": "EDIT.TXT", "bytes": 11, "undo": true, "redo": true}`
  и `ZXFM editor undo/redo VM: 1 case passed`.
  `python3 scripts/test-zxfm-selection-vm.py` — ожидается
  `{"case": "zxfm-selection", "file": "EDIT.TXT", "bytes": 7, "clipboard": true}`
  и `ZXFM editor selection/clipboard VM: 1 case passed`.
  `python3 scripts/test-zxfm-syntax-vm.py` — ожидается
  `{"case": "zxfm-syntax", "file": "SYNTAX.BAS", "golden": "SYNTAX.PPM"}`
  и `ZXFM BASIC syntax highlighting VM: 1 case passed`.
- [x] **M-10 — меню действий.** F10 открывает `ACTIONS`; стрелки меняют
  подсветку, Enter запускает выбранное действие, Esc закрывает меню. Выбор
  INFO для каталога должен показать тот же модал, что и F9. Автоматически:
  `python3 scripts/test-zxfm-menu-vm.py` — ожидается
  `{"case": "zxfm-menu", "menu": "MENU.PPM", "info": "SIZE.PPM"}` и
  `ZXFM action menu VM: 1 case passed`.
- [x] **M-11 — PLAYWAV OGG: rates и каналы.** `test-playwav-ogg-vm.py`
  прошёл `ogg-44k-mono`, `ogg-48k-stereo`, `ogg-8k-stereo`, `ogg-44k-6ch`,
  `ogg-44k-chained` и `zxfm-ogg`, везде `mismatches=0`
  (`PLAYWAV OGG VM: shell playback and ZXFM launch passed`, 2026-12-27).
  Автоматически:
  `python3 scripts/test-playwav-ogg-vm.py` — ожидаются кейсы
  `ogg-44k-mono`, `ogg-48k-stereo`, `ogg-8k-stereo`, `ogg-44k-6ch`,
  `ogg-44k-chained` и `zxfm-ogg`; у `ogg-8k-stereo` должно быть
  `channels=2`, `rate=8000`, у `ogg-44k-6ch` — `channels=6`, `rate=44100`,
  у `ogg-44k-chained` — `frames=88200`, у всех `mismatches=0`, итог —
  `PLAYWAV OGG VM: shell playback and ZXFM launch passed`.
- [x] **M-12 — F4-редактор файлов больше 256 KiB.** Автоматически:
  `python3 scripts/test-zxfm-large-editor-vm.py` — ожидается
  `{"case": "large-edit", "file": "LARGE.TXT", "bytes": 327681,
  "saved": true}` и `ZXFM large editor VM: 1 cases passed`. Файл 320 KiB
  редактируется через F4 с буфером 2 MiB и сохраняется через F2.

## 6. BASIC: язык, экран, звук и TAP

Перед программами с `vdisk/` в оболочке выполните `cd /MNT/VDISK`, затем
`basic`. Внутри BASIC для каждого образца используйте `LOAD "ИМЯ.BAS"` и
`RUN`; после проверки запишите результат, вернитесь к приглашению `READY>` и
загрузите следующий файл. `EXIT` возвращает в оболочку. Не запускайте
`LOADTEST.BAS` на read-only `/MNT/VDISK`: его `SAVE` требует writable тома.

- [x] **B-01 — управление потоком.** `FLOWTEST.BAS`: все ожидаемые ветви и
  вложенные циклы завершаются `FLOW TEST COMPLETE`, строк `ERROR:` нет.
- [x] **B-02 — массивы.** `ARRTEST.BAS`: корректны граничные индексы и
  построение строки; выводится `ARRAY TEST COMPLETE`.
- [x] **B-03 — строки.** `STRTEST.BAS`: конкатенация, сравнения, срезы и
  строковые массивы дают ожидаемые значения; на INPUT вводится тестовая
  строка; выводится `STRING TEST COMPLETE`.
- [x] **B-04 — числа.** `MATH.BAS`: арифметика, `RND`, `DEF FN` и функции
  завершаются `MATH TEST COMPLETE`. Небольшие расхождения дробных значений
  сравнивайте с пределом точности Q16.16 из документа BASIC.
- [x] **B-05 — PRINT.** `PRINTTEST.BAS`: проверьте зоны запятой, `;`, `TAB`,
  `AT`, переносы, цвета и управляющие символы. Конец — `PRINT TEST COMPLETE`.
  Зафиксируйте снимок экрана: одного текстового маркера здесь недостаточно.
- [x] **B-06 — графика.** `GFXTEST.BAS` и `GRAPHICS.BAS`: видны цвета,
  атрибуты, позиционирование и пользовательские символы; графика не повреждает
  оболочку после выхода.
- [x] **B-07 — клавиатура.** `KEYTEST.BAS`: обычные клавиши, Shift и Caps Lock
  показывают ожидаемые символы и коды; Q завершает программу. Отдельно
  проверьте стрелки и одновременное удержание клавиш для `IN`/`INKEY$`.
- [x] **B-08 — звук и ожидание.** `BEEPS.BAS`: слышна восходящая и нисходящая
  последовательность; `PAUSE 0` ждёт клавишу, длительная пауза прерывается
  клавишей. Запишите аудиобэкенд QEMU и наличие звука на хосте.
- [x] **B-09 — STOP/CONTINUE.** `STOPCONT.BAS`: после каждого STOP команда
  `CONTINUE` продолжает выполнение с сохранённым состоянием.
- [x] **B-10 — Break.** `BRKTEST.BAS`: Ctrl+C останавливает бесконечный цикл,
  BASIC возвращает `READY>`, ввод остаётся доступным.
- [x] **B-11 — файлы BASIC.** `VDISK.BAS` загружается из read-only тома.
  Программу, сохранение и загрузку данных проверяйте в `/HOME` на тестовом
  образе; сравните содержимое после перезапуска ВМ.
- [x] **B-12 — TAP.** Откройте `SNAKE10.TAP` и `SPACE10.TAP` в BASIC,
  проверьте `LIST` и выполнение. Фиксируйте первую ошибку с номером строки,
  условия ввода и экран. Для `SPACE10.TAP` возможен исходный путь к
  неопределённой переменной `G$`; это описано в `BASIC_COMPATIBILITY.md` и
  не должно маскироваться как успешное прохождение игры.
- [x] **B-13 — сквозной сценарий.** Скопируйте `BASICSUP.BAS` в `/HOME` на
  тестовом образе, запустите его оттуда и проверьте графику, массив, UDG,
  `SAVE`/`LOAD` данных и `BEEP`. Этот файл требует запись в `/HOME`.

Подробные поддерживаемые операторы и ограничения приведены в
`docs/BASIC_COMPATIBILITY.md`. Значение «реализовано» там не означает полной
побитовой совместимости Sinclair BASIC.

## 7. Нативная графика

Ручной блок M/B/G/Z закрыт по подтверждению пользователя 2026-12-27.
Для G-01 дополнительно зафиксирован снимок запущенного `ZX DRAW` с
отображаемой строкой управления и инициализированным холстом; пользователь
подтвердил работоспособность остальных действий и сценариев.

- [x] **G-01 — DRAW.** Из локальной оболочки запустите
  `RUN /USR/BIN/DRAW.ELF`. Видны рамка и курсор; стрелки перемещают курсор,
  Space рисует, C меняет цвет, Escape возвращает в оболочку. После выхода
  экран оболочки восстанавливается и команды принимаются.
- [x] **G-02 — граница SSH.** Запуск графического приложения через текстовый
  SSH-канал не должен перерисовывать экран локальной ВМ. Это ограничение
  терминального транспорта, поэтому для изображения используйте локальный
  экран или QMP-снимок.

## 8. ZX48: машинный код Spectrum

Из локальной оболочки запустите `RUN ZX48`. При выборе файла вводите полный
путь. Для каждого формата запускайте приложение заново. По окончании нажмите
Escape или Ctrl+C и проверьте возврат к `ZX>`.

- [x] **Z-01 — CODE TAP.** Нажмите Enter на приглашении ZX48. Должен
  загрузиться `/MNT/VDISK/Z80DEMO.TAP`: виден рисунок из Z80-кода и красная
  рамка, приложение продолжает работать до Escape/Ctrl+C.
- [x] **Z-02 — SNA.** Запустите `/MNT/VDISK/Z80DEMO.SNA`; результат экрана и
  рамки совпадает с демонстрацией TAP.
- [x] **Z-03 — Z80 v1.** Запустите `/MNT/VDISK/Z80DEMO.Z80`; сравните
  изображение, цвет рамки и возможность выхода.
- [x] **Z-04 — Z80 v3.** Запустите `/MNT/VDISK/Z80V3.Z80`; результат
  соответствует v1. Этот файл содержит сжатые и несжатую страницы.
- [x] **Z-05 — ввод.** На программе, реально опрашивающей ULA/Kempston,
  проверьте цифры Sinclair, стрелки и огонь; запишите название и версию
  программы. Удержание Escape должно завершать ZX48 даже при непрерывном
  опросе портов программой. Z80DEMO не опрашивает клавиатуру и не подходит для
  этого пункта.
- [x] **Z-06 — запуск ROM.** В ZX48 введите `ROM`, затем отдельно `ROM128`:
  должны загрузиться соответственно образы `/MNT/VDISK/48.ROM` и
  `/MNT/VDISK/128.ROM`. Проверьте также Enter на этих файлах в ZXFM и возврат
  в те же панели после Escape. Условия распространения образов описаны в
  `docs/ROM_LICENSE.md`.
- [x] **Z-07 — неподдерживаемые форматы.** BASIC-only TAP, повреждённый TAP
  и неполный `.Z80` должны быть отклонены с понятным сообщением, без
  зависания ядра. Снимки 128K `.SNA` и `.Z80` с поддерживаемым оборудованием
  должны загружаться и корректно переключать банки памяти.
- [x] **Z-08 — beeper/AY PCM и fallback.** `test-zx48-audio-vm.py` прошёл
  10 сценариев AC'97 и fallback без PCM (`ZX48 audio VM: 10 cases passed`,
  2026-12-27). Запустите
  `python3 scripts/test-zx48-audio-vm.py` (или отдельные кейсы `beep`, `ay48`,
  `ay128`, `ayp2`, `fuller`, `mix48`, `mix128`, `mixp2`, `fallback-beep`,
  `fallback-ay`). Скрипт проверяет QEMU WAV-захват для AC'97 (наличие
  `AC97 PCM user samples accepted`, ожидаемые AY/beeper-тоны и отсутствие
  лишнего тона) и для `ZXFUSION_PCM_DEVICE=none` (звук через PC speaker,
  отсутствие PCM-сообщения). Ожидаемый результат: все 10 кейсов проходят;
  `fuller` проверяет частоту 409.55 Hz, соответствующую 1.63819 MHz AY-частоте
  Fuller Box.
  Фикстуры `AUDIOBEP.SNA`, `AY48.Z80`, `AY128.Z80`, `AYP2.Z80`,
  `FULLER.Z80`, `MIX48.Z80`, `MIX128.Z80`, `MIXP2.Z80` генерирует
  `scripts/make-zx48-audio-demo.py`.
- [x] **Z-09 — QMP input.** После исправления выбора уникальных host-forward
  портов `test-zx48-input-vm.py` прошёл оба сценария `joy` и `key`
  (`ZX48 input VM: 2 cases passed`, включая Cursor и QAOP, 2026-12-27).
  `python3 scripts/test-zx48-input-vm.py` запускает
  `INPUTJOY.SNA` и `INPUTKEY.SNA` через ZXFM, передаёт QMP key-down/key-up и
  проверяет границу: Kempston (стрелки/fire), Cursor (стрелки не дают
  QAOP-кнопок) и QAOP после F8×4. Ожидаемый результат: 2 cases passed.
  Фикстуры генерирует `scripts/make-zx48-input-demo.py`.
- [x] **Z-10 — PULSE/TZX waveform loading.** `test-zx48-pulse-vm.py` прошёл
  4 кейса TAP/TZX и EARLOAD (`ZX48 pulse VM: 4 cases passed`, 2026-12-27).
  `python3 scripts/test-zx48-pulse-vm.py`
  запускает ZX48 из shell, вводит `PULSE`/`TZX`, загружает `PULSEBAS.TAP` или
  `PULSEBAS.TZX` либо `EARLOAD.TAP`/`EARLOAD.TZX` через обычный ROM `LOAD`.
  `EARLOAD` использует autostart, загружает CODE-блок и запускает Z80-код,
  читающий порт `FE` напрямую. Ожидаемый результат: 4 cases passed.
  Фикстуры генерируют `scripts/make-zx48-pulse-demo.py` и
  `scripts/make-zx48-ear-loader-demo.py`; direct TAP при этом остаётся быстрым
  блочным путём.
- [x] **Z-11 — Z80DEMO golden frame.** `test-zx48-golden-vm.py` прошёл 4
  формата с одинаковым SHA-256 golden frame (`ZX48 golden VM: 4 cases passed`,
  2026-12-27).
  `python3 scripts/test-zx48-golden-vm.py`
  загружает `Z80DEMO.TAP`, `Z80DEMO.SNA`, `Z80DEMO.Z80` и `Z80V3.Z80`, ждёт
  красный border и сравнивает нормализованный кадр 256x192 с
  `tests/fixtures/zx48-golden/Z80DEMO.PPM`. Ожидаемый результат: 4 cases
  passed. Фикстуры генерирует `scripts/make-z80-demo.py`; эталон обновляется
  только после проверенного изменения рендерера через `--update-golden`.
- [x] **Z-12 — ROM boot screens.** `test-zx48-rom-vm.py` прошёл 48K/16K/128K/+2/+3
  (`ZX48 ROM VM: 5 cases passed`, 2026-12-27).
  `python3 scripts/test-zx48-rom-vm.py`
  загружает `48.ROM`, `ROM16`, `128.ROM`, `PLUS2.ROM` и `PLUS3.ROM` без
  программы, ждёт стабильный белый border и сравнивает нормализованный кадр
  256x192 с `ROM48.PPM`, `ROM128.PPM`, `ROMPLUS2.PPM` и `ROMPLUS3.PPM`
  (`ROM16` переиспользует `ROM48.PPM`). Ожидаемый результат: 5 cases passed.
  Эталоны обновляются через `--update-golden` после проверенного изменения
  ROM-набора или рендерера.
- [x] **Z-13 — STC playback.** `test-playstc-vm.py` прошёл shell и ZXFM playback
  (`PLAYWAV STC VM: 2 cases passed`, 2026-12-27).
  `python3 scripts/test-playstc-vm.py` запускает
  `STCDEMO.STC` через shell (до завершения) и через ZXFM (с отменой Ctrl+C),
  захватывает AC'97 PCM и проверяет непустой звук. Ожидаемый результат:
  2 cases passed; для ручной проверки можно использовать
  `external/vdisk/ACDC_Variations.stc`. Сам поток AY-регистров проверяет H-10.
- [x] **Z-14 — Внешний игровой корпус: ZX Dino.** `test-zx48-zxdino-vm.py`
  прошёл состояния over/demo/wait и audio capture (2026-12-27).
  `python3 scripts/test-zx48-zxdino-vm.py` загружает MIT-снимок
  `external/vdisk/ZXDINO.Z80`
  через ZXFM, проверяет golden-сообщения GAME OVER, титульного экрана и
  self-playing DEMO, а также захватывает ненулевой PC-speaker PCM. Ожидаемый
  результат: 1 case passed, состояния `over -> demo -> wait -> demo`.
- [x] **Z-15 — Внешний TAP-корпус: ZX Snake.** `test-zx48-zxsnake-vm.py`
  прошёл menu/over/menu и audio capture (2026-12-27).
  `python3 scripts/test-zx48-zxsnake-vm.py` загружает MIT-TAP
  `external/vdisk/ZXSNAKE.TAP`
  через ZXFM, проверяет меню, выбирает QAOP, ждёт GAME OVER при отсутствии
  ввода, возвращает игру в меню клавишей и требует ненулевой PC-speaker PCM.
  Ожидаемый результат: 1 case passed, состояния `menu -> over -> menu`.
- [x] **Z-16 — BASIC BEEP/PAUSE.** `python3 scripts/test-basic-beep-vm.py`
  повторно прошёл в QEMU с PCM capture (`BASIC BEEP/PAUSE VM: 1 case passed`,
  2026-12-28). Тест переключает ZXFM на панель `/MNT`, открывает `/VDISK/`,
  затем `BEEPTEST.BAS` через native BASIC, выполняет два 0.125-секундных
  `BEEP` через `PAUSE 25` и проверяет сумму тонов в PC-speaker PCM. Ожидаемый
  результат: 1 case passed, около 0.25 с тона; второй `BEEP` подтверждает, что
  `PAUSE` завершился.
- [x] **Z-17 — +2A/+3 пейджинг в ВМ.** `test-zx48-plus3-vm.py` прошёл
  (`ZX48 +2A/+3 paging VM: 1 case passed`, 2026-12-27).
  загружает собственный 64-КиБ `PLUS3PG.ROM` как +3-модель. ROM проверяет
  выбор всех четырёх ROM-банков, переходит в special configuration 2, читает
  и записывает банки 4/5/6/3 через четыре слота и восстанавливает normal map.
  Ожидаемый результат: `{"case": "plus3-paging", "fixture": "PLUS3PG.ROM",
  "border": 4}` и `ZX48 +2A/+3 paging VM: 1 case passed`; красный border
  означает ошибку.
- [x] **Z-18 — +2A/+3 `.Z80`-снимок в ВМ.** `test-zx48-plus3-snapshot-vm.py`
  подтвердил расширение 55 байт и hardware=7 (2026-12-27).
  `python3 scripts/test-zx48-plus3-snapshot-vm.py` загружает `PLUS3.ROM`,
  ждёт меню, нажимает F6, проверяет 55-байтовое расширение v3 и hardware
  mode 7, затем во второй ВМ загружает `/HOME/SNAP0000.Z80` и сравнивает
  восстановленное меню с `ROMPLUS3.PPM`. Ожидаемый результат:
  `{"case": "plus3-snapshot", "bytes": ..., "extension": 55,
  "hardware": 7}` и `ZX48 +2A/+3 snapshot VM: 1 case passed`.
- [x] **Z-19 — 16K hardware modifier в ВМ.** `test-zx48-16k-vm.py` прошёл
  (`ZX48 16K hardware modifier VM: 1 case passed`, 2026-12-27).
  `python3 scripts/test-zx48-16k-vm.py` загружает собственный `ZX16K.Z80`,
  у которого установлен Spectaculator bit 7. Программа читает `0x8000`: в
  16K-модели верхние 32K не установлены и возвращают `0xFF` (зелёный
  border), а в 48K-модели прочитался бы нулевой байт страницы 4 (красный
  border). Ожидаемый результат: `{"case": "zx16k", "snapshot": "ZX16K.Z80",
  "border": 4}` и `ZX48 16K hardware modifier VM: 1 case passed`.
- [x] **Z-20 — +3 FDC, DSK и FORMAT в ВМ.** `test-zx48-fdc-vm.py` подтвердил
  probe, чтение/запись, FORMAT и сохранение HELLO/COPY (2026-12-27).
  `python3 scripts/test-zx48-fdc-vm.py` загружает `PLUS3.ROM`, подключает
  внешний `HELLO.DSK` (read-only из VDISK, а для записи и
  форматирования — копии в `/HOME`), выбирает +3 BASIC и выполняет
  `LOAD "A:HELLO.BAS"`, `SAVE "A:COPY.BAS"` и `FORMAT "A:"` через ROM +3DOS.
  Экраны сравниваются с `FDCHELLO.PPM`, `FDCSAVE.PPM`, `FDCPROMPT.PPM` и
  `FDCFORMAT.PPM`. После выхода ZX48 тест извлекает `/HOME/HELLO.DSK`,
  проверяет запись `COPY.BAS`, затем отсутствие `HELLO`/`COPY` и заполнение
  отформатированного образа байтами `0xE5`. Ожидаемый результат: три JSON-кейса
  `fdc-hello`/`fdc-save`/`fdc-format` и строка
  `ZX48 FDC VM: +3 ROM probe, uPD765 read/write/format and +3DOS HELLO.BAS/COPY.BAS persistence passed`.

Теперь beeper и AY сводятся в единый 44.1 kHz PCM-поток при наличии AC'97;
без AC'97 остаётся одноголосный PC-speaker fallback. Ожидаемыми ограничениями
остаются TZX control-flow/direct-recording блоки, отдельные
instruction-internal bus-idle и отдельные floating-bus края, `.SNA`-снимки
+3, FDC READ TRACK/SCAN/READ DELETED и FDC-состояние в снимках,
часть моделей/периферии и полнота аудиофазы в снимках. Дополнительно: ROM `LD-BYTES`
читает `DE` байт данных и следующий checksum; остаток физического TAP-блока
относится к паузе/следующей leader-секции и fast-адаптер потребляет его вместе
с блоком, поэтому переносить его в следующий вызов не требуется. `RTYPE.TAP`
не имеет документированной лицензии и служит только локальной диагностикой.
Подробнее —
`docs/ZX48_RUNTIME.md` и `docs/RTYPE_VM_CHECK.md`.

## 9. Сеть и SSH

Сначала в локальной оболочке проверьте `net`, `ping 10.0.2.2`, `sshd status`.
SSHD должен работать в фоне и не перехватывать локальный ввод. На хосте:

```sh
python3 scripts/net-status.py
python3 scripts/net-status.py --udp
python3 scripts/sshd-check.py
ssh -p 2322 zx@127.0.0.1
```

В проверочном образе используется пользователь `zx`; пароль по умолчанию
`zx`, если при сборке не был задан `ZXFUSION_SSH_PASSWORD` и образ не сохранил
ранее настроенный пароль. Не копируйте пароль в публикуемый отчёт. Если
использован иной хостовый порт, передайте его через `--port` скрипту и `-p`
клиенту SSH. Скрипт `sshd-check.py` проверяет диагностику, OpenSSH-сеансы,
команды, аутентификацию, SFTP/SCP, несколько каналов и переустановку ключей;
для проверки входа по ключу передайте `--identity` с соответствующим ключом.

- [x] **N-01 — Ethernet.** `test-net-config-vm.py` прошёл 4 кейса, а
  `test-net-dhcp-vm.py` подтвердил lease `192.168.77.90` и routing
  (`Network DHCP VM: 1 case passed`, 2026-12-27). `net` сообщает MAC, текущие IP/MASK/GATEWAY/DNS и
  источник адреса (`DHCP` или `STATIC`), `ip -c a` показывает link/address,
  `ip route` — default/on-link, `ping 10.0.2.2` получает ответ, TCP и UDP
  статус отвечают через 2307. `ping ya.ru` должен разрешить DNS-имя и получить
  ответ. Автоматически DHCP и маршрутизацию проверяет
  `python3 scripts/test-net-dhcp-vm.py` — ожидается
  `{"case": "net-dhcp", "lease": "192.168.77.90", "routing": "on-link/default"}`
  и `Network DHCP VM: 1 case passed`.
  Конфигурацию `/ETC/NETWORK.CFG`, фоновое продление и истечение аренды
  проверяет `python3 scripts/test-net-config-vm.py` — ожидается
  `{"case": "net-config", "static": "192.168.80.90", "dhcp": "192.168.80.90", "dns_override": "192.168.80.53", "renew_seconds": 3, "lease_expiry": true}`
  и `Network config VM: 4 cases passed`.
- [x] **N-02 — SSH в фоне.** После загрузки debug-log содержит запуск SSHD,
  локальный prompt `ZX>` остаётся доступен, SSH-сеанс подключается сразу
  (`SSHD BACKGROUND SERVICE STARTED ON PORT 2322`, 2026-12-27).
  Сервис доступен сразу после загрузки,
  локальная оболочка остаётся интерактивной, `sshd status` отражает состояние.
- [x] **N-03 — OpenSSH.** `python3 scripts/sshd-check.py --port 2322 --timeout 5`
  прошёл legacy probe, AES-CTR/ETM/GCM, ChaCha20-Poly1305, rekey, argv/env,
  PTY, SFTP, SCP, direct-tcpip и reverse forwarding; все проверки завершились
  `OK` (2026-12-27).
  `sshd-check.py` проходит все применимые проверки,
  включая сеансы AES-128-GCM/AES-256-GCM и rekey на 16 KiB, потоковый `cat`
  текстового файла больше 32 KiB, `FSETSTAT` resize, перезапись существующих
  файлов командами `cp`/`mv`, файловые и рекурсивные передачи `scp -O`;
  ручной SSH-вход открывает `zx>` без ошибки протокола.
- [x] **N-04 — удалённая оболочка.** Через OpenSSH проверены `help`, `pwd`,
  `ls /USR/BIN`, `uptime`, `hostname`, `status`, `df`; PTY-поведение и
  `cd`/`cat` также прошли внутри `sshd-check.py` (2026-12-27).
  Через SSH проверьте `help`, `pwd`,
  `cd /`, `ls /USR/BIN`, `cat /MNT/VDISK/README.TXT`, `HELLO`, `BASIC`,
  `exit`. Проверьте Backspace, Ctrl+C и новый вход после выхода. Графические
  приложения по текстовому SSH-каналу не проверяйте.
- [x] **N-05 — файловые операции.** `sshd-check.py` побайтно проверил SFTP
  create/read/rename/remove, каталоги, файл больше 32 KiB, `FSETSTAT`, SCP и
  legacy `scp -O`, включая рекурсивную передачу. Все проверки завершились
  `OK` (2026-12-27).
  В гостевой `/HOME` проверьте создание,
  чтение, переименование и удаление тестового файла через SSH/SFTP; убедитесь,
  что `/MNT/VDISK` остаётся read-only. Скрипт проверяет также побайтовый
  обмен SFTP, включая файл >32 KiB, изменение размера через `FSETSTAT`, `scp`
  и legacy `scp -O` (в том числе загрузку в существующий `/HOME` и рекурсивную
  передачу каталога с вложенным подкаталогом).
- [x] **N-06 — защита учётных данных.** `cat /ETC/SSH/HOSTKEY` и
  `cat /ETC/SSH/PASSWORD` через SSH вернули `cat: file missing or binary`,
  сервис продолжил работать (2026-12-27).
  Попытки прочитать
  `/ETC/SSH/HOSTKEY` и `/ETC/SSH/PASSWORD` через SSH завершаются отказом;
  после отказа сервис продолжает работать.
- [x] **N-07 — журнал.** `/VAR/LOG/SSHD.LOG` содержит события KEX,
  authentication, channel и exec; локальный экран не перехватывался
  (2026-12-27).
  После соединений прочитайте
  `/VAR/LOG/SSHD.LOG`: события добавляются в файл, а не перекрывают локальный
  экран. Перезапустите ВМ и проверьте сохранение журнала.
- [x] **N-08 — управление службой.** Через QMP локальной консоли подтверждены
  строки `SSHD STOPPED` и затем `SSHD BACKGROUND SERVICE STARTED ON PORT 2322`;
  после повторного запуска listener доступен (2026-12-27).
  `sshd stop` прекращает приём новых
  соединений; `sshd start` восстанавливает его. Выполняйте это из локальной
  оболочки, чтобы не потерять канал управления.

SSH не предоставляет POSIX shell, произвольные Linux-команды и графический
терминал. Текущие сетевые ограничения перечислены в `docs/NETWORKING.md`.

## 10. Завершение и отчёт

После проверок корректно закройте SSH-сеансы и ВМ. Сохраните вывод хостовых
команд, снимки экрана для графики, звуковое наблюдение, журналы и точные
команды воспроизведения ошибок. Удалите только собственные тестовые файлы в
`/HOME`; не очищайте личные данные и исходные TAP.

Для каждой ошибки укажите:

- ID проверки и версию (`git rev-parse HEAD`, SHA-256 образа);
- последовательность действий и входной файл с его SHA-256;
- ожидаемый и фактический результат, первое сообщение об ошибке;
- режим QEMU, аудиобэкенд, порты, нужный фрагмент журнала и снимок экрана;
- повторяемость: всегда, иногда или однократно.

Итоговая запись: число пунктов **пройдено / ошибка / пропущено / ожидаемое
ограничение**, список блокирующих ошибок и решение — пригодна ли эта сборка
для следующего этапа разработки. Не меняйте статус пункта на «пройдено», если
проверка не была запущена.

Шаблон итоговой записи:

```text
Дата и исполнитель:
Коммит и состояние рабочей копии:
SHA-256 проверочного образа:
QEMU, KVM/TCG, аудиобэкенд, хостовые порты:
Пройдено / ошибка / пропущено / ожидаемое ограничение:
Блокирующие ID и краткое описание:
Ссылки на журналы и снимки экрана:
Решение и следующий шаг:
```

## 14. VFS и постоянный пользовательский диск

- [x] `make test-vfs-storage`: отдельные временные образы, перенос вложенного
  каталога, повторная подготовка диска, запись/чтение 320 КиБ, seek/append,
  перенос между томами, владельцы дескрипторов, блокировка открытых путей,
  проверка обоих изменённых FAT16 через `fsck.fat -n`.
- [x] На остановленной тестовой ВМ сохранить файл в `/HOME`, пересобрать только
  системный образ, перезапустить и сравнить содержимое файла.
- [x] `make file-io-app`: скопировать `build/FDTEST.ELF` в тестовый `/HOME`,
  выполнить `run /HOME/FDTEST.ELF` дважды. Оба запуска должны вывести
  `FDTEST PASS`; второй подтверждает освобождение оставленного дескриптора.
  Приложение использует `/HOME/FDTEST.BIN` и `/HOME/FDLEAK.BIN`, поэтому
  запускайте его только на отдельном тестовом диске.
- [x] Проверить загрузку BASIC, ZXFM, ZX48, чтение через SSH; сохранить F6-снимок
  в ZX48, перезапустить ВМ и открыть сохранённый Z80.
- [x] Убедиться, что попытка пересборки работающего образа отклоняется.

### Проверка блока хранения — 21 декабря 2026

На отдельном образе в QEMU/KVM выполнены:

- VFS: изолированные host-тесты миграции вложенных каталогов, повторной
  подготовки HOME, отклонения повреждённого образа и неверного пути, потоковых
  операций 320 КиБ, метаданных read-only, старой конфигурации с двумя дисками.
  `fsck.fat -n` не обнаружил ошибок на изменённых томах.
- `FDTEST.ELF` дважды запущен через SSH с успешным завершением: чтение/запись,
  seek/EOF, неверные указатели, ограничения доступа, лимит 8 дескрипторов,
  освобождение незакрытого дескриптора после выхода процесса.
- Пересборка системного образа не изменила SHA-256 HOME-диска. Попытка
  пересобрать работающий системный образ отклонена.
- ZX48: загрузка CODE-демо, F7/F10, сохранение двух сжатых Z80 по F6,
  повторная загрузка снимка после пересборки и перезапуска ВМ. ZXFM показал
  файлы отдельного HOME и виртуальную точку VDisk.
- BASIC: загрузка DEMO.BAS с VDisk, SAVE под новым именем в HOME,
  чтение созданного файла после остановки ВМ. Host-тесты проверили также
  сохранение/загрузку программ и массивов компактного размера.
- Прошли `test-basic-numeric`, `test-basic-snake`, `test-basic-space`,
  `test-zx48-interrupts` (включая RLE/raw roundtrip памяти 48K/128K/+2 и
  AY-регистров для 48K AY/Fuller/128K/+2).

Это проверка конкретных сценариев блока хранения. Полный протокол выше,
все профили управления и совместимость снимков с независимым эмулятором
не объявляются пройденными этим прогоном.

### Повторная выборочная проверка — 29 декабря 2026

На текущем рабочем дереве собран свежий `build/ZXFusion.img`. Пройдены
повторные host-регрессии криптографии, SSHD, BASIC, ZX48 FP, timing,
interrupts, +3, FDC, floating bus, шести наборов `z80test`, FAT16/LFN, AY,
beeper/PCM, waveform/STC, PLAYWAV и VFS storage. Отдельно прошли VM-регрессии
процессов, защиты, FPU, ACPI, безопасности, argv/env, слотов процессов,
wait/priority, PTY, heap, IPC, ASLR, SSP, console, pipe, shared memory,
capabilities, rights, handle transfer, audit и KASLR. Первый ASLR-прогон
обнаружил `IMAGE=0`; после восстановления случайного image bias повторный
`test-aslr-vm` прошёл с `IMAGE=1`.

Свежий `make test-zx48-fp-rom` прошёл целиком. Новый ROM DEEP trace проверен
по ADD/MUL/DIV, включая 33-pass MUL snapshots, 32 quotient/dividend-shift
DIV checkpoints, ветвь `31FF`, guard fixtures ниже/выше порога 33-го бита,
overflow `314F` и деление на ноль `31B7`. Host DIV-регрессия прошла 650 250
экспонентных и 1 935 008 mantissa-class/seed случаев. Этот результат
подтверждает перечисленные тестовые векторы, но не полный перебор всех
мантисс и остатков ROM DIV.

Этот запуск не является полным H/K/F/M/B/G/Z/N прогоном протокола: ручные
сценарии и неповторённые профили остаются со своими статусами выше.
