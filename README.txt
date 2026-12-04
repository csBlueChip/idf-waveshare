WAVEDEMO - Waveshare ESP32-S3-LCD-1.47B resource demo
=====================================================

Firmware 0.8.9, ESP-IDF v6.1. Command UI over BLE, telnet or web.


1. UI
----------

Interfaces (one active at a time, boot choice in NV sys.ui):

  BLE      Nordic UART Service, device name from NV ble.name. Connect from
           a BLE terminal app, not the phone's / PC's Bluetooth menu:
           pairing is refused ("pairing not supported"). The client counts
           as connected (splash, <<UI CONNECT>>) once it subscribes to TX
  TELNET   Wi-Fi AP, telnet port NV telnet.port (23)
  WEB      Wi-Fi AP, web UI at http://<wifi.ip>/ (port NV web.port,
           80; captive portal unless NV web.captive 0)
  UART     UART0 on the header (NV uart.tx / uart.rx, default TX GPIO43,
           RX GPIO44), 8N1, NV uart.baud
  USB      USB-C port (the chip's USB-Serial/JTAG)

At start-up the LED flashes for 100 ms: sys.aron colour if sys.autorun is 1,
else sys.aroff. The interface starts at the end of start-up, after the
onBoot script (sys.autorun 1); until then only the Boot screen.

Rules:

  - One command per line, words separated by spaces.
  - Command names are case-insensitive.
  - Success replies OK; failure replies ERR <reason>.
  - Unknown commands reply: ERR unknown |<line>| (in a script: $.ok 0,
    $.err = unknown |<line>|)
  - '#' starts a comment; "\#" is a literal '#'.
  - Blank and comment-only lines are ignored silently.
  - Text arguments (TEXT, TLEN, PRINT, DEBUG, FAPP; FWRITE in scripts):
      text starts after one separating space; further spaces are kept
      "text" or 'text'   quoted (leading spaces before the quote dropped);
                         \" inside "..." / \' inside '...' = the quote;
                         anything but blanks after the closing quote = ERR
      \"text / \'text    not quoted, starts with a quote
      escapes            \n new line, \\ \# \$ literal; \1..\9 font
                         (TEXT / TLEN only, dropped elsewhere)
      colour             (PRINT / DEBUG; ANSI codes, see ANSI below)
                         \iN ink, \pN paper; N a digit or a letter:
                         0/k black 1/r red 2/g green 3/y yellow 4/b blue
                         5/m magenta 6/c cyan 7/w white 8/d default (a
                         script's INK / PAPER); 9 or l before 0..7 /
                         k..w = light (bright): \ir \ilr \i91 \pb \pd;
                         \ip = \id\pd. Lower case only. They end with
                         the line. Bad ones (\ix, \iR, \ild): ERR. FAPP /
                         FWRITE drop them; TEXT / TLEN ignore them
      glyph              (PRINT / DEBUG / FAPP / TEXT; text graphics)
                         \gX, X a code: 7 8 9 / 4 5 6 / 1 2 3 corners,
                         tees, cross (keypad layout), - | lines, #
                         chequer, < > ^ v arrows. The UI draws it with
                         its GFX table; the console, files and the LCD
                         get the ASCII one. Bad X: ERR
    '#' starts a comment, except inside quotes or as \#.
  - Max line 200 chars, max 18 arguments.
  - All I/O is ASCII ('^' is used for degrees), except glyphs a UI's GFX
    table sends (e.g. UTF-8 box drawing) and the utf8 sections GFX SHOW
    reads (converted to glyphs).
  - The screen updates after every command (see SCR AUTO).


2. COMMANDS
-----------

General

  HELP                          the groups, one line each: name, then its
                                commands A-Z (SYSTEM CONSOLE OUTPUT FILE
                                SCREEN DRAW TEXTBOX SENSORS HARDWARE
                                SCRIPTS)
  HELP group                    every form of the group's commands, A-Z,
                                one line each: "form - what it does"
  HELP command                  that command's forms. Colours: command,
                                first keyword, other arguments, text
                                (none where <dev>.ansi.ui is 0).
                                ERR no command or group x
  ALIAS                         UI aliases, one name=text per line
  ALIAS ADD name text           add / replace an alias (stored in
                                /sys/alias.cfg; quotes optional on both:
                                ALIAS ADD nvg "NV GET $1")
  ALIAS DEL name                remove it (from the file too)
  ALIAS LOAD                    read /sys/alias.cfg again; skipped lines:
                                "warning: line 4: ls ignored (built-in
                                command)"
  Aliases: a UI line (any UI) whose first word is an alias is
  replaced: $1..$9 = the arguments, $* = all of them; without any $n / $*
  the arguments are appended ("fm x" -> "FILES WEB x"). Names: 1..15
  letters, digits, '_', not a command; text max 63; up to 32. Not chained
  (the replacement is not looked up again); scripts never use them.
  INFO                          chip, memory, MACs, firmware, partition,
                                App (image size of the OTA slot, %), Boot
                                (boot count), reset reason, timestamp,
                                Clock (date and time, or "not set"),
                                Script (name running|paused, or none),
                                uptime, SD card size
  WAIT ms                       pause 0..60000 ms, 1 ms resolution
                                (blocks the client's other commands)
  REBOOT                        reply OK, then restart
  CLOCK                         ts:20261201_143005 epoch:1796135405
                                time:14;30;05 set:1 date:2026-12-01
                                (one line, date last; ':' in a value is
                                sent as ';'). Not set: uptime -
                                ts:b002A_261005 epoch:94205 time:26;10;05
                                set:0 date:b002A (hours may pass 23)
  CLOCK +format                 the same, date in that strftime format,
                                e.g. CLOCK +%a %b %e %H:%M:%S %Y ->
                                date:Tue Dec  1 14;30;05 2026
  CLOCK n                       set the clock: n = local time, seconds
                                since 1970 (2020..2100); ERR bad time.
                                A client can send the line <<TIME n>>
                                instead (any interface and mode, no
                                reply, not a command)
  MEM                           RAM: internal / PSRAM free, lowest, largest
                                block; each task's lowest free stack
  PRINT text                    reply text (text rules: section 1)
  DEBUG text                    text to the console, as dbgf()
  PRINTG text                   reply text drawn: every code character
                                (7 8 9 4 5 6 1 2 3 - | # < > ^ v, see
                                glyph above) is a glyph; \n new line,
                                \iN.. \pN.. colour (as PRINT), \x = x
                                literally: PRINTG "|foo\|bar|"
  GFX                           text graphics table per UI:
                                uart:ascii usb:ascii telnet:ascii
                                web:utf8 ble:ascii
  GFX UART|USB|TELNET|BLE name  set it (NV <dev>.gfx.ui): ascii | dec |
                                utf8 | utf8:variant (variant max 26)
  GFX MODE name                 the current UI, this session only (also
                                the web UI, e.g. GFX MODE ascii)
                                Both: name is a built-in or a table of
                                the loaded file, else ERR file not found:
                                /sys/graphics.cfg / ERR no table x in
                                /sys/graphics.cfg (NV SET / IMPORT: the
                                form only; a missing table: utf8)
  GFX LOAD [file[.cfg]]         tables from SD:/sys/file (default
                                graphics.cfg; bad lines: warnings; ERR
                                file not found: /sys/x.cfg). Built in:
                                ascii, dec, utf8 (= utf8:dbl.thn.50); a
                                missing code gives ascii, a missing
                                utf8:x the built-in utf8
  GFX SHOW file[.gfx]           section names of SD:/images/file.gfx
                                on one line, space separated
  GFX SHOW file[.gfx] name      print section name (case-insensitive) as
                                its type says. file.gfx (max 64 KB, lines
                                max 200): [type|name] ... [/name]
                                sections (the first of a name counts);
                                outside them blank lines and # comments.
                                Section lines are literal (# too):
                                  txt   as PRINT: \gX \n \\ \# \$ colour
                                  gfx   as PRINTG: codes -> glyphs, \x
                                  utf8  UTF-8 box drawing of any style,
                                        shades and arrows -> the glyph of
                                        that shape; other non-ASCII: ?;
                                        escapes \iN.. \pN.. \\ only
                                Non-ASCII only in utf8 sections. Errors
                                name the line; ERR file not found:
                                /images/x.gfx, ERR no section x. In a script: as PRINT
                                (INK / PAPER); GET $v = GFX SHOW file
                                gives the names
Data files (name = letters, digits, '_', max 31). <data> = the data/
folder in the home of the script started by RUN / LOAD: SD:/scripts/data,
or SD:/sys/data for a /sys/ script; on the UI SD:/scripts/data.
FAPP / FCAT / FSTAT / FDELETE always take the full name:
                                UI                    script
  name.txt, name.var            <data>                <data>
  /sys/name.txt, /sys/name.var  SD:/sys/data          ERR (no folder)
  name.nvram                    SD:/sys/name.nvram    /sys/ scripts only
  (no extension, /sys/name.nvram, other extensions: ERR file: ...)

  FAPP file text                append text plus a new line to the file
                                (folders and file created; e.g. FAPP
                                log.txt booted, FAPP keep.var $$n=1)
  FCAT file [start [count]] [>DEBUG]
                                show the file, from line start (1-based),
                                count lines (default: to the end); e.g.
                                FCAT notes.txt 5 3; to the console with
                                >DEBUG; CR dropped, non-ASCII shown as '?',
                                lines over 200 chars split
  FDIR [txt|var|nvram|*]        list the files, one line each:
                                  rw  1.2K notes.txt
                                (ro red / rw green, size blue, name green,
                                names from column 10; size: bytes to 999,
                                else ii.f / iii + K M G in 1024s; no
                                colours in a script), then the
                                count (default *: all three). txt / var:
                                SD:/scripts/data, then SD:/sys/data as
                                /sys/name.txt; full names, as FCAT takes
                                them. No limit
  FSTAT file                    size:ro or size:rw (ro = read-only, set on
                                a PC); in a script the reply goes to $.ret
  FDELETE file                  delete the file (not a read-only one)
  In a .nvram file FCAT shows a line starting with '!' as
  !key=[redacted].
  The script commands FWRITE / FREAD / FTELL / FSEEK / FCLOSE (section 9)
  use .txt files only, given without .txt.
  No SD card, a missing file or a read-only file is an ERR.

  LOG                           show where logs go (section 7):
                                log:AUTO debug:0
  LOG UART|USB|BOTH|AUTO        set it (this boot only; default AUTO)
  LOG DEBUG [device]            log volume of every device / one, as
                                field:value words: ble:4 wifi:4 web:4
                                sd:4 script:4 imu:4 sys:4 (one: ble:4)
  LOG DEBUG device n [SAVE]     set it 0..4 (this boot; SAVE: also in
                                /sys/debug.cfg) - section 7
  LOG DEBUG SAVE                show the old /sys/debug.cfg, then write
                                all current settings to it
  LOG DEBUG ALL n [SAVE]        every device to n (SAVE: as LOG DEBUG
                                SAVE); LOG DEBUG ALL lists them (every
                                LOG DEBUG form replies the line above)
  ANSI                          colour codes per interface, one line:
                                print.uart:1 print.usb:1 print.telnet:1
                                print.web:1 print.ble:0 debug.uart:1
                                debug.usb:1
  ANSI PRINT|DEBUG              that half only
  ANSI PRINT ALL|UART|USB|TELNET|WEB|BLE 0|1
                                PRINT colour on that UI (NV <if>.ansi.ui,
                                stored, at once); 0 = escapes stripped
  ANSI DEBUG ALL|UART|USB 0|1   DEBUG colour on the console on that port (NV
                                <if>.ansi.con)
  EVENTS                        show which events the client receives:
                                BTN:1 IMU:1 UI:1 SYS:1 SCRIPT:1 TIMER:1
  EVENTS src 0|1                src = BTN IMU UI SYS SCRIPT TIMER ALL; 0 = the client
                                gets no <<src ...>> events (this boot only;
                                in a script EVENTS sets its own sources)

Timers (src/timer.h): three owners - the UI (the client), the running
script, the game engine - each with its own timers 1..max (UI 3, script 6,
engine 6), so their numbers never collide.

  TIMER                         list the set timers, one per line:
                                n:1 on:1 first:500 rpt:500 next:120
                                (on the UI: every owner, + owner:ui|script|
                                engine; in a script: its own)
  TIMER n                       that timer's line
  TIMER n ms [msRpt]            fire once after ms (1..86400000), then every
                                msRpt (if > 0)
  TIMER n STOP|0                stop it (still listed, on:0)
  TIMER MAX                     max:6 (on the UI: ui:3 script:6 engine:6)
  TIMER FREE [min]              n:x = the first timer from min (default 1)
                                not running; n:0 = none free
  TIMER SCRIPT|ENGINE ...       (UI only, also !! in dev mode) the running
                                script's / the engine's timers: same forms;
                                ERR no script / no engine
  A tick goes to the timer's owner: a script gets TIMER n [cnt] (ON TIMER,
  WAIT EVENT), the engine its tick call, the client <<TIMER n [cnt]>>
  (EVENTS TIMER 0 mutes it). cnt = ticks merged while the last one was not
  taken yet. An owner's timers are cleared when it ends: the script's at
  its end, the engine's when it stops, the UI's with the session.

Interface

  UI                            show the interfaces: active:<name>
                                default:<name> (NV sys.ui)
  UI BLE                        switch to BLE
  UI TELNET                     reply SSID/PWD/IP/PORT (telnet.port), switch
                                to telnet
  UI WEB                        reply SSID/PWD/URL (with :port unless 80),
                                switch to web UI
  UI UART                       reply BAUD/PINS, switch to the UART UI
  UI USB                        switch to the USB serial UI
  UI MSC                        MSC Wait screen: no UI; hold BOOT
                                to start USB disk mode (as FILES)
  UI <interface> DEFAULT        the same, and make it the boot default:
                                stores NV sys.ui, replies sys.ui=<name>
                                (already on it: only stores)
  UI DEFAULT                    the current interface becomes the boot
                                default (sys.ui=<name>)
  UI HINT                       the command box hint as it was set ("" =
                                none): GET $old = UI HINT ... UI HINT $old
  UI HINT text                  set it: PRINT rules (quotes, \gX ...),
                                colour removed; UI HINT "" = none ("command").
                                The client gets <<HINT text>> (<<HINT>> =
                                none): the web UI always, another interface
                                after it sends the line <<HINT ON>> (off:
                                <<HINT OFF>>; no reply, not a command; on:
                                the current hint is sent). Never muted by
                                EVENTS. A script / the game engine keeps
                                the hint it found and puts it back when it
                                ends; a new session starts with none.
  (The next interface in the loop: BOOT double press on the Wait screen.)
    Events (to the client):
    <<UI CONNECT fw:0.7.91>>    first message of a new session (firmware
                                version)
    <<UI DISCONNECT>>           session ended (no client left to see it;
                                for scripts)
    <<UI LINK UP>>              a Wi-Fi device got an IP (every join)
    <<UI LINK DOWN>>            the last Wi-Fi device left (the session is
                                dropped: for scripts)
    A client only sees LINK UP when another device joins, i.e. with
    wifi.maxconn > 1 (default 1).

LED

  LED colour                    RGB LED colour

  Colours are one word:
    0        black (= 0,0,0; LED 0 = off). Only the single digit: 00 or
             000 are errors
    r,g,b    three decimals 0..255, e.g. 255,128,127
    RRGGBB   six hex digits, either case, e.g. FF807F (a 6-digit word is
             always hex)
    @h,s,l   HSL, whole decimals: hue 0..359 degrees, saturation and
             lightness 0..100 %, e.g. @0,100,50 = red, @27,83,47 = the UI
             orange (converted to the nearest r,g,b)
  Used by LED, CLS, the drawing commands, TINK, TCLS and the NV colour
  keys. Anything else: "ERR colour must be 0, r,g,b, RRGGBB or @h,s,l".
  The screen shows 16-bit colour (RGB565): each channel is rounded to the
  nearest level (32 for red / blue, 64 for green).

Screen

  CLS colour                    clear to colour, reply W:172 H:320
  ROT                           current rotation and size: rot:1 W:320 H:172
  ROT n                         drawing rotation n mod 4 (0/2 portrait,
                                1/3 landscape); screen unchanged; replies
                                W:320 H:172
  BL n                          backlight level 0..scr.bl.steps (0 = off);
                                the steps are perceptually even (CIE L*:
                                duty = Y(L), L = 100 x n / steps)
  SCR AUTO 0|1                  update screen after every command (default 1)
  SCR UPD                       update screen now
  SCR FLIP                      show flip setting: NONE, P, L or PL
  SCR FLIP P|L|PL|NONE          device upside down: P swaps ROT 0/2,
                                L swaps ROT 1/3; applied now, this boot
                                only (off at every boot: for a board
                                mounted upside down put SCR FLIP in
                                /sys/onBoot.s, sys.autorun 1)
  SCR SHOT                      save screen as /scrshots/<timestamp>.png
  SCR SHOT name                 save screen as /scrshots/name.png
                                (name: letters, digits, '_', max 31; see 4)
  SCR SHOT [name] -f            same, overwrite if it exists
  SCR TR                        show transitions: "x > y" (one-shot >
                                persistent), "x" if y is CUT, "> y" if no x
  SCR TR name args              one-shot transition for the next update
  SCR TR CUT                    next update instant
  SCR TR NONE                   cancel one-shot (persistent is used)
  SCR TRP                       show persistent transition
  SCR TRP name args             persistent transition for every update
  SCR TRP CUT                   persistent off (NONE = CUT)
  SCR TR NONE NONE              cancel one-shot and set persistent CUT
                                (same as SCR TRP NONE NONE)

  Transitions (ms = 10..10000, T|B|L|R = side the new image enters from,
  relative to ROT; either case, or as arrows for the way it moves:
  v = T (moves down), ^ = B, > = L, < = R):

    PUSH ms T|B|L|R             old slides out, new slides in (full screen)
    FADE ms                     colour blend (changed area only)
    WIPE ms T|B|L|R             hard edge sweeps in (full screen)
    DISSOLVE ms                 pixels flip in random order (changed area only)

  Updates caused by text typing never use a transition.

Graphics (current rotation, clipped to screen, colours 0..255)

  PLOT x y colour               pixel
  LINE x1 y1 x2 y2 colour       line (Bresenham; the same pixels whichever
                                end comes first)
  BOX x y w h colour            rectangle outline
  FBOX x y w h colour           filled rectangle
  TRI x1 y1 x2 y2 x3 y3 colour  triangle outline
  FTRI x1 y1 x2 y2 x3 y3 colour filled triangle
  CIRC cx cy rad colour         circle outline
  FCIRC cx cy rad colour        filled circle

Text boxes (n = 1..32; a box keeps the rotation it was created in)

  TBOX n x y w lines [speed] [font] [lead]
                                define box: pixels, height in lines;
                                speed = typing ms/char (0 = off); font
                                default 1 (0 = 1); lead default = the
                                font's own. Ink and paper AUTO, scroll off
  TBOX n                        report the box, e.g.
                                n:1 rot:0 x:10 y:10 w:150 lines:2 speed:0
                                font:1 lead:2 h:50 cx:0 cy:1 scroll:0
                                ink:auto paper:auto
                                (':' splits words in scripts: after
                                GET $t = TBOX 1 the values are $t[2],
                                $t[4] ...; colours auto | none | RRGGBB)
  TBOX n SET x|y|w|l|s|d|f v    change one property (l lines, s speed,
                                d leading, f font 0 = 1; cy in the report
                                is the cursor's line, from 1)
  TSCRL n 0|1                   auto-scroll at the bottom (default 0)
  TYX n line x                  move cursor: line 1..lines, x pixels from
                                the box's left edge
  TEXT n text                   print at cursor (text rules: section 1;
                                \1..\9 = font, this TEXT only)
  TLEN n text                   width in pixels TEXT n text would take on
                                an endless line (widest line if \n);
                                nothing drawn
  TINK n colour|AUTO|NONE       text colour. AUTO (default): black or white,
                                contrasting with the CLS colour. NONE: the
                                letters show what is under them
  TPAPER n colour|AUTO|NONE     background for text drawn from now on.
                                AUTO (default): the CLS colour. NONE: only
                                the letters are drawn, over what is there
                                (both NONE: nothing drawn)
  TCLS n [colour|AUTO]          set the paper (if given), fill the box
                                with it, cursor 0,0; paper NONE: filled
                                with the AUTO colour (NONE is an ERR)
  FONT                          list fonts: n name height fw|prop
  FONT n                        details of font n, e.g. n:1
                                name:DejaVu_Sans_Mono height:24 baseline:19
                                lead:2 maxw:12 prop:0 first:32 last:126
                                (spaces in the name -> '_')

Images (PNG in /images on the SD card)

  IMG                           list the first 20 PNGs (sorted, ignoring
                                case) as "n name"; more: "(20 of n images)"
  IMG name|n                    draw image at 0,0 (n: 1..20; a name finds
                                any image, also past the first 20)
  IMG name|n x y                draw image at x,y (-1000..1000)
  Images: any PNG type and size, clipped at the screen edges (172 x 320,
  320 x 172 at ROT 1/3). Alpha is blended with what is on the screen
  (0 = not drawn, 255 = solid), so PNGs work as sprites. Interlaced PNGs
  are refused.

Sensors

  ACC                           accelerometer (g): aX:0.012 aY:-0.003 aZ:1.001
  GYR                           gyroscope (dps): gX:0.152 gY:-0.297 gZ:0.049
  TEMP                          IMU temperature: ^C:23.4 ^F:74.1 ^K:296.6
  BAT                           battery voltage: Vb:4.12 (charging cannot
                                be detected: the charger is not wired to
                                a GPIO; no battery reads like full)

  Values are replied only (on-screen display is commented out in the code).

IMU (QMI8658A; see section 8)

  IMU                           status, one line: acc:4 arate:224 gyr:512
                                grate:224 tap1:0 tap2:0 tap3:0 still:0
                                motion:0 wom:100 sigmo:0 sigmo_rep:0
                                orient:NONE orient_auto:0
  IMU ACC [range rate]          accel range 2|4|8|16 g, rate 28..896 Hz
                                (alone: range:4 rate:224; also IMU GYR)
  IMU GYR [range rate]          gyro range 16..2048 dps, rate 28..896 Hz
                                (stored in NV, applied now)
  IMU RESET                     chip reset, NV settings, all detectors off
  IMU TAP s d t                 tap events: single, double, triple 0|1
  IMU TAP NONE                  all off
  IMU MOTION [0|1]              event when movement starts
  IMU STILL [ms]                event after ms of quiet following a motion
                                (0 = off, max 60000)
  IMU SIGMO [ms [REPEAT]]       significant motion: still moving ms after
                                the movement began (0 = off, 100..60000);
                                REPEAT: again every ms while it keeps moving
  Without arguments these reply their settings as field:value words:
    IMU TAP     single:1 double:0 triple:0
    IMU MOTION  en:0
    IMU STILL   ms:100
    IMU SIGMO   ms:100 repeat:1
    IMU ORIENT  mode:L auto:1
    IMU WOM     mg:100
  IMU STEP ...                  ERR not implemented (the chip's pedometer
                                never counts; see section 8)
  TAP cannot run with MOTION, STILL or SIGMO: switching one on while the
  other is on replies ERR naming what is on (e.g. "TAP cannot run with
  MOTION, SIGMO (turn them off first)", "MOTION cannot run with TAP (IMU
  TAP NONE first)"). MOTION, STILL and SIGMO work together.
  IMU ORIENT [NONE|P|L|ROT] [AUTO]
                                orientation events (P portrait only, L
                                landscape only, ROT all); AUTO also turns
                                the picture 180 deg when ROT is upside down
  IMU SET [key value]           show (one line of key:value words) / store
                                + apply the imu.* tuning keys (tap.thr
                                tap.gap orient.hold orient.flat still.thr
                                mot.thr wom step.thr step.min; step.*
                                unused while STEP is not implemented)
  IMU WOM [thr]                 wake-on-motion threshold 1..255 mg (NV)
  IMU SLEEP [SCR|RAD|CPU] [thr] sleep until motion or BOOT (default SCR;
                                thr overrides imu.wom for this sleep)
  IMU CAL                       gyro gain calibration (keep still ~1.5 s):
                                cod:0x00 result:pass gcal:1a3f,207c,4e12
                                (fail: gcal:none). On pass the X,Y,Z gains
                                are stored in NV imu.gcal and applied at
                                every boot and IMU RESET. Gains drift (PCB
                                stress, temperature, age): re-run CAL now
                                and then; NV SET imu.gcal "" drops them
  IMU TEST                      accel + gyro self-test, one line:
                                acc:pass ax:310 ay:295 az:402 gyr:pass
                                gx:420 gy:388 gz:451 (mg / dps; pass|fail,
                                none = no result)
  CAL and TEST results are appended to SD:/imu/imu_cal.log, one line
  each: "<timestamp> : CAL|TEST <reply>", e.g.
    20261116_181005 : CAL cod:0x00 result:pass gcal:1a3f,207c,4e12
    20261116_181140 : TEST acc:pass ax:775 ay:665 az:678 gyr:pass ...
    b002A_001523 : CAL result:timeout
  (no card / write error: warning on the console, reply unchanged)
  IMU DEBUG [0|1]               to the console, each line starting with
                                ms since boot: the chip's raw event status
                                (STATUS1, TAP_STATUS, hex) on every change,
                                CTRL8 on every reconfiguration and a copy of
                                every <<IMU ...>> event; this boot only
                                (default 0)
  IMU REC ms                    record to the UI (max 3000 ms on BLE
                                and UART, 60000 ms on telnet/web/USB)
  IMU REC ms name|* [-f]        record to /imu/name.csv (* = timestamp;
                                name: letters, digits, '_', max 31),
                                max 600000 ms; -f overwrites an existing file

  Detectors (TAP MOTION STILL SIGMO ORIENT) are off at every boot and
  are not stored. Events arrive unprompted:

    <<IMU TAP>> <<IMU 2TAP>> <<IMU 3TAP>> <<IMU MOTION>> <<IMU STILL>>
    <<IMU SIGMO>> <<IMU ORIENT 0..3>> <<IMU ORIENT FLAT>>
    <<IMU WAKE>>

Buttons (n = 1..count of NV btn.gpio, default 10 on GPIO 0 2 4 5 6 7 8 9
10 11; 1 = BOOT, tact only; TOUCH only on GPIO1..14)

  BTN                           global timings and which buttons are on,
                                one line: deb:30 long:600 dbl:300 rpt:0
                                b1:1 b2:0 ... bN:0 (N = buttons in NV
                                btn.gpio)
  BTN *                         BTN n for every button, one line each
  BTN n                         one button: n:2 gpio:2 type:tact|touch|off
                                short:1 long:0 double:0 t_deb:30
                                t_long:600 t_dbl:300 t_rpt:0
  BTN LIST                      the enabled buttons, e.g. 1 2 5
  BTN n s l d                   enable tact button n: short/long/double 0|1
  BTN n s l d TACT|TOUCH        same, choose switch or touch pad
  BTN n 0 0 0                   disable button n (its timings are kept)
  BTN SET deb|long|dbl|rpt ms   global timing: used when a button's own
                                timings are unset (all 0)
  BTN n SET deb|long|dbl|rpt ms timing for button n only (an active one:
                                else ERR button not enabled)
  BTN * SET deb|long|dbl|rpt ms the same for every active button
  BTN n RESET | BTN * RESET     button n / every button off, timings 0
                                (the next BTN n s l d takes the global ones)
  BTN RESET                     as BTN * RESET, and the global timings
                                back to NV btn.deb/long/dbl/rpt
  BTN CAL                       recalibrate touch pads (hands off)

  Timings: deb debounce, long long-press, dbl double-click window,
  rpt repeat (boot values: NV btn.deb/long/dbl/rpt).
  Events arrive unprompted:

    <<BTN n SHORT>>             a short press; when it is sent:
                                  short only      at the press
                                  short + long    at release, if released
                                                  before long
                                  short + double  when dbl has passed with
                                                  no second press
    <<BTN n DOUBLE>>            a second press within dbl (double on)
    <<BTN n DOWN>>              long on: held for long (once)
    <<BTN n REPEAT>>            long on, rpt > 0: every rpt ms after DOWN
                                while held
    <<BTN n UP>>                long on: released after a DOWN
    typematic SHORT             short only, rpt > 0: at press, at long,
                                then every rpt ms

Settings (stored in flash, used at the next boot)

  NV GET                        list all settings (sorted by name)
  NV GET key                    show one setting
                                - the value only, e.g. NV GET scr.bl -> 20
  NV GET prefix                 every key starting with prefix, as
                                key=value lines (NV GET btn, NV GET wifi.p)
                                (NV is privileged: GET shows secrets such
                                as wifi.pwd in clear)
  NV SET key value              check and store; value * = the key's
                                default (also in .nvram files)
  NV SET btn.gpio 0 2 4 ...     same, for the button GPIO list
  NV RESET                      all settings to defaults (except sys.bootcnt)
  NV RESET key                  one setting to default
  NV EXPORT name                write /sys/name.nvram (name: letters,
                                digits, '_', max 31; wifi.pwd is written
                                as !wifi.pwd=...: FCAT shows [redacted];
                                keys sorted by name)
  NV IMPORT name                load /sys/name.nvram (all lines checked,
                                nothing stored if any is bad; sys.bootcnt
                                is skipped: "warning: sys.bootcnt ignored";
                                a leading '!' on a line is ignored; a value
                                of exactly [redacted] - copied from FCAT or
                                the viewer - is skipped, the key keeps its
                                value: "warning: wifi.pwd ignored
                                (redacted)"; keys this firmware does not
                                have are skipped: "warning: scr.pflip
                                ignored (unknown)")
  In values "\#" stands for '#'.

USB disk

  FILES                         SD card becomes a USB drive (backlight
                                30 %, LED flickers disk.read/disk.write
                                colour on access); reboots on eject,
                                unplug or no PC within 30 s. Shows
                                /sys/usbdrive.png if present (PNG, max
                                172x320 and 512 KB), else the built-in
                                image

SD card manager (web UI only)

  FILES WEB                     from the web UI: the page opens
                                http://<wifi.ip>/fm (built-in page, or
                                SD:/sys/fm.html if present):
                                folder tree left, files right (name,
                                size, date); Download, View, Upload,
                                Delete (file, or empty folder), Rename
                                (a path starting with / moves it), New
                                folder, Exit. Refused if a script runs
                                or no card. The screen shows "SD CARD
                                MANAGER" and the URL. Already on: the
                                page is just re-opened.
  FILES WEB STOP|EXIT           leave it (any interface). While it lasts
                                every command but FILES WEB [STOP|EXIT]
                                (all interfaces) is
                                refused: "ERR SD manager active"; no
                                onWait / onConnect scripts. Also left by
                                the page's Exit button, a BOOT short
                                press, or REBOOT. No time-out.
  FILES FMEXPORT                write the built-in page to
                                SD:/sys/fm_builtin.html (replaced). To
                                customise: edit it, save as sys/fm.html;
                                delete fm.html to go back to the built-in.
  Upload: the Upload button (several files) or drop files on the list;
  progress bar; a file is written as name.upl and renamed when complete
  (a broken upload leaves nothing); replacing a file asks first.
  Read-only (ro) files cannot be deleted, renamed or replaced.
  View (or double-click): images PNG ICO JPG JPEG GIF BMP WEBP SVG;
  text TXT CSV S ION VAR CFG NVRAM C H SH CSS (line numbers - Lines
  toggle -, Wrap toggle, tab width 4; first 256 KB; non-ASCII shown as
  '?'; .s, DESCRIPT.ION and key=value files .var .cfg .nvram are
  syntax-coloured; .nvram "!" lines show !key=[redacted], as FCAT -
  Download gives the real file); HTML HTM HTML (rendered with
  scripts off - "JS off" red / "JS ON" bold green toggle - and a Source
  toggle; relative links and images do not load). Other files:
  double-click downloads. A click selects a row; double-click opens a
  folder, or ".." to go up. Buttons show icons and words (icons only when
  a toolbar would wrap; hover for the name). Descriptions from
  DESCRIPT.ION: hovering a list row, a tree folder or the path bar shows
  it (a folder: its entry in the parent's DESCRIPT.ION, else its own "."
  line); the status line reads "1 folder, 9 files | <description>" for
  the selected row or the folder opened (the description in its own
  colour, status.desc in syntax.cfg). FAT HIDDEN entries are grey,
  SYSTEM dark blue, in the list and the tree.
  Info (i in a circle, key I): add / edit / remove (empty) the
  DESCRIPT.ION description of the selected entry, or the folder's "."
  line with nothing selected. Delete keeps a record: the entry's line
  gets a '*' in front (ignored for descriptions). Rename (F2) asks
  Rename: (the name part selected; a path starting with / moves it) and
  Desc: (the current description); the entry follows the new name / the
  new folder's DESCRIPT.ION, a changed Desc is set there, cleared removes
  it; same name + changed Desc only updates the description. A refused
  rename shows why in a dialog. Names with
  spaces are written in quotes; other lines, CRLF / LF and non-ASCII
  bytes are kept (read with /fm/get, written with /fm/put).
  Create (page with a +, key N): asks name: (default <timestamp>.txt, all
  selected; no / or \) and Desc: (optional DESCRIPT.ION description), then
  creates an empty (0 byte) file in this folder; an existing name is
  never replaced ("<name> exists").
  Keys (F1 or ? shows them; F1 also in the viewer / editor): Up/Down move (list or tree), Tab switches tree /
  list, Left/Right fold / unfold (tree), Enter open / View / Download,
  Ctrl+Enter Download, Backspace parent, F5 Refresh, + New folder, N Create,
  Ctrl+U Upload, F2 Rename, I Info, E Edit, Del Delete, Ctrl+X Exit; viewer:
  L lines, W wrap, E Edit, Ctrl+Enter Download, Esc close; editor: Tab
  inserts a tab, Ctrl+S Save, Esc close.
  Edit (text and HTML files): a plain text box. Files over 256 KB or with
  non-ASCII / NUL bytes are refused; CRLF files show a warning (saved with
  LF). Save (Ctrl+S) always asks for the name (SaveAs:, the file name part
  selected) and the description (Desc:, prefilled from DESCRIPT.ION; same
  file: a changed text updates the entry, cleared removes it; new name:
  the text, if any, becomes its entry) - Enter keeps the name, a new name
  saves a copy (handy for read-only files and trial edits); an existing
  name asks "replace?", a read-only one asks for another name. Saved like
  an upload (name.upl, renamed when complete). Closing (or Esc) with
  unsaved changes asks: Save (over the file being edited, no name asked,
  DESCRIPT.ION untouched; then close - if it fails, the editor stays),
  Discard, or Cancel. Enter = Save.
  Viewer extras: Import (lightbulb, /sys/*.nvram files) = NV IMPORT, with a
  "reboot now" choice and the result (warnings / error) in a dialog; Run (play, .s files in /scripts or /sys) asks for
  the arguments, leaves the SD manager and runs the script once the
  web UI page is back (or after 5 s), so its output shows there.
  Saving, uploading, deleting or renaming /sys/debug.cfg reloads the log
  volumes at once.
  FILES SYNEXPORT               write the built-in viewer colours to
                                SD:/sys/syntax_builtin.cfg (with
                                comments listing every highlighted word
                                and all registered commands); edit, save
                                as sys/syntax.cfg (key=#rrggbb lines; a
                                key left out keeps its colour; a bad
                                line: the page says which, and uses the
                                built-in colours). Read when the page
                                opens and on Refresh.

Scripts (SD:/scripts/name.s; language: SCRIPTING.txt, section 9 here)

  RUN name [args]               start name.s (OK at once, output follows);
                                system scripts: RUN /sys/name
  CALL file.fn [args]           run only function fn of file.s, args as
                                its parameters (OK at once, output
                                follows; <<SCRIPT file.fn END>>); e.g.
                                CALL shapes.drawPoly 6 86 160 40 255,0,0 1.
                                ERR not found / no function fn in file
  LOAD name [args]              load and pause before the first line
  STOP [NOW]                    stop the script; NOW also cuts a long
                                command short (IMU REC, screen transition)
  PAUSE / CONT                  pause after the current line / resume
  STEP [IN|OUT]                 (paused) next line / into a call / out
  BPT [[file:]n | DEL ALL|#n|[file:]n]
                                breakpoints (kept until reboot)
  VARS / STACK                  (paused) variables / call stack
  LIST                          no active script: (engine mode) the RAM
                                scripts first as "ram size name", then every /scripts/*.s,
                                then /sys/*.s as /sys/name, as FDIR:
                                ro|rw size name, then the count (no limit)
  LIST [name [from [to]]]       list a script with line numbers
                                ('>' paused line, '*' breakpoint)
  While a script runs only STOP, STOP NOW and PAUSE work, also as
  !!STOP, !!STOP NOW, !!PAUSE (other lines reply "ERR script running").
  While INPUT waits only the !! forms are commands: any other line,
  "stop" included, is the input text.

Game engine (engine mode; API for engine writers: GAME_API.txt)

  GAME START game [args]        start the built-in engine (src/engine/) on
                                SD:/games/game/ ("quoted words" = one arg);
                                ERR already on / no client. From then on
                                every typed line and every event goes to
                                the engine, not to the commands.
                                Demo: GAME START demo [player] [reset]
                                (reset: a new game - the player's
                                slot.sav and log.txt deleted). Pictures
                                SD:/images (landscape: it turns the
                                screen only if needed, back at the end)
  GAME STOP                     end engine mode (the engine saves; 5 s
                                grace); ERR no engine
  GAME words                    (scripts) a request to the engine; GET $v =
                                GAME words gives its answer; ERR no engine
  In engine mode:
    !!DEVMODE password|off      dev mode for the session (NV game.devpwd,
                                else the version password); then !!command
                                runs a system command and events are shown
                                too; !!STOP NOW flushes the engine's input
    The client may drop: the game waits 60 s for it on the same
    interface, else it ends. A UI switch, FILES and REBOOT end it first.
    Demo game: log on|off, log colour none|ansi|ipn|ipl, log gfx
    utf8|ascii|gc, log esc single|double (log.txt format, gameStdout).
    RAM scripts: the engine can keep scripts parsed in RAM (gameScript /
    gameScriptFile, GAME_API.txt section 6); in engine mode they are used
    instead of the card file of that name (also by !!RUN / !!CALL in dev
    mode), LIST shows them first ("ram  1.2K hello") and messages name
    them ram:name. The console logs each run: script x: load n ms, run n ms.
    Scripts the engine runs are looked for in SD:/games/game/scripts/
    first; while one runs it owns the typed lines.


3. NV VARIABLES
---------------

  key          default         range / meaning
  -----------  --------------  ------------------------------------------
  wifi.ssid    CS_wave_xx-yy-zz  Wi-Fi SSID, 1..32 chars, no spaces, ':', '|';
                               default: last 3 octets of the Wi-Fi AP MAC
                               (lower-case hex, as INFO "MAC: Wi-Fi")
  wifi.pwd     ChangeMe_nnnn   Wi-Fi password, 8..63 chars, no spaces, ':', '|';
                               default: nnnn random 1000..9999, made and
                               stored each time the default is set (first
                               boot, NV RESET, RESET!, reset.nvram, "*")
  wifi.ip      192.168.4.1     AP address, must be a host in wifi.cidr
  wifi.cidr    /24             AP netmask /8../30
  wifi.pwr     8.5             Wi-Fi TX power 2..20 dBm (0.25 steps; not BLE)
  wifi.gw      1               1 = DHCP offers a gateway (phones then open
                               the captive portal); 0 = none (engineering)
  wifi.maxconn 1               Wi-Fi clients at a time 1..4
  ble.name     CS_wave_xx-yy-zz  BLE device name, 1..29 chars, no spaces, ':', '|';
                               default: last 3 octets of the BT MAC (INFO
                               "BT"; usually one more than the SSID's)
  ble.pwr      9               BLE TX power -24..20 dBm, rounded to a step:
                               -24 -21 -18 .. 15 18 20 (not Wi-Fi)
  sys.ui       BLE             interface at boot: BLE|TELNET|WEB|UART|USB|MSC
                               (RESET! cannot be a boot choice)
  uart.baud    115200          UART UI speed: 9600|19200|38400|57600|115200|
                               230400|460800|921600 (read when UART UI starts)
  uart.tx      43              UART TX GPIO (next boot): 2..11, 43, 44 (not
                               0: BOOT, always button 1);
                               not in btn.gpio, not uart.rx. The chip's own
                               start-up messages always use GPIO43
  uart.rx      44              UART RX GPIO (next boot), same rules
  ser.echo     1               1 = serial UIs echo what you type
  uart.ansi.ui 1               colour codes (PRINT \i \p, INK / PAPER) on
  usb.ansi.ui  1               that UI; 0 = stripped (the terminal or app
  telnet.ansi.ui 1             cannot show them). The web UI decodes
  web.ansi.ui  1               them itself (colours: ansi.* in syntax.cfg)
  ble.ansi.ui  0
  uart.ansi.con 1              the same for DEBUG lines on the console
  usb.ansi.con 1               (see ANSI)
  uart.gfx.ui  ascii           text graphics table of that UI (GFX):
  usb.gfx.ui   ascii           ascii | dec | utf8 | utf8:variant
  telnet.gfx.ui ascii          (tables: SD:/sys/graphics.cfg; the web UI
  ble.gfx.ui   ascii           uses utf8)
  web.name     (empty)         web page title, 0..32 chars, no spaces;
                               empty: "wavedemo". SD:/sys/uiname.txt (first
                               line, spaces allowed) wins over it
  web.port     80              web UI port 1..65535
  game.devpwd  (empty)         game engine dev-mode password (secret), 0..31
                               chars; empty: derived from the firmware
                               version (GAME_API.txt section 8)
  web.captive  1               1 = captive portal: DNS answers every name,
                               unknown URLs redirect to the web UI;
                               0 = no DNS server, unknown URLs get 404
  telnet.port  23              telnet UI port 1..65535
  scr.bl     20              backlight level at boot, 0..scr.bl.steps
  scr.bl.steps 20            backlight levels 2..100 (BL n: n of steps,
                             perceptually even; next BL / boot)
  btn.deb    30              global debounce 0..200 ms
  btn.long   600             global long-press 50..5000 ms
  btn.dbl    300             global double-click window 50..5000 ms
  btn.rpt    0               global repeat 0..5000 ms
  btn.touch  0.015           touch threshold ratio 0.001..0.5
  btn.gpio   0 2 4 5 6 7 8 9 10 11
                             button n -> GPIO (next boot): 1..10 GPIOs from
                             0, 2..11, 43, 44, the first 0 (BOOT); no
                             repeats, no UART pin. GP3 is allowed (a
                             strapping pin: don't hold it at reset)
  web.hist   50              web UI history entries 10..500
  disk.read  0,255,0         LED colour for USB disk reads
  disk.write 255,0,0         LED colour for USB disk writes
                             (colour keys: 0, r,g,b, RRGGBB or @h,s,l, kept
                             as typed)
  imu.arange 4               accel range 2|4|8|16 g
  imu.arate  224             accel rate 28|56|112|224|448|896 Hz
  imu.grange 512             gyro range 16|32|64|128|256|512|1024|2048 dps
  imu.grate  224             gyro rate 28|56|112|224|448|896 Hz
  imu.wom    100             wake-on-motion threshold 1..255 mg
  imu.tap.thr 1.3            tap peak 0.1..7.9 g (one decimal)
  imu.tap.gap 500            max gap between taps of a burst 100..2000 ms
  imu.mot.thr 100            motion threshold 32..2000 mg (31.25 mg steps)
  imu.still.thr 64           quiet threshold 32..2000 mg (31.25 mg steps)
  imu.step.thr 200           step peak-to-peak 50..2000 mg
  imu.step.min 10            steps before counting starts 1..255
                             (step.*: unused, IMU STEP not implemented)
  imu.orient.hold 500        orientation must hold 0..5000 ms
  imu.orient.flat 30         FLAT within 5..80 degrees of horizontal
  imu.gcal                   gyro gains X,Y,Z from IMU CAL: xxxx,yyyy,zzzz
                             (hex; empty = chip defaults)
  run.files  4               data files with a position per script 1..16
                             (when the script has no .FILES n)
  sys.autorun 0              1 = run the system scripts (onBoot ...);
                             not used yet (scripting to come)
  sys.aron   0,255,0         LED flash (100 ms) at start-up when autorun 1
  sys.aroff  255,0,0         same when autorun 0 (black = no flash)
  sys.bootcnt 0              boot counter (read-only: no NV SET / RESET key;
                             exported; NV IMPORT ignores it with a warning;
                             kept by NV RESET)

  Fixed (not in NV): Wi-Fi channel 6;
  one telnet client / one web page at a time.


4. SD CARD
----------

FAT32, 4-bit SDMMC. Also reachable from a PC with FILES.
The project's sd/ folder is a ready card layout (folders, example scripts,
system scripts, favicon): copy its contents to the card. Every folder has a
DESCRIPT.ION file describing its files (the firmware ignores them).
The card may be pulled and inserted while running (no card-detect pin:
it is checked at each use). Commands then reply "no SD card" (or "write
failed" if it was pulled during a write); a re-inserted card is mounted
at its next use.

  /scripts/             scripts name.s (RUN)
  /games/               game engine data: /games/<game>/ (GAME START game;
                        scripts/ searched first for its scripts). demo/:
                        world.txt (img / imglit / floor), scripts/riddle.s;
                        pictures and sprites in /images; per player
                        <player>/slot.sav and log.txt (made by the game)
  /images/              PNG images for IMG (name.png: no spaces,
                        not all digits, unique ignoring case) and text
                        images for GFX SHOW (name.gfx; demo.gfx)
  /scrshots/            screenshots from SCR SHOT
                        (default name = timestamp, e.g. b002A_001523.png)
  /imu/                 recordings from IMU REC ms name|* (.csv);
                        imu_cal.log: IMU CAL / TEST results
  /sys/                 settings files from NV EXPORT / for NV IMPORT,
                        (name.nvram: key=value lines, '#' comments,
                        !key=value = secret: FCAT shows [redacted]),
                        splash.png (shown when a client connects) and
                        usbdrive.png (FILES screen; built-in if missing),
                        fm.html (optional: replaces the built-in SD card
                        manager page; FILES FMEXPORT writes fm_builtin.html),
                        syntax.cfg (optional: viewer colours; FILES
                        SYNEXPORT writes syntax_builtin.cfg),
                        default.nvram (all NV defaults: NV IMPORT default),
                        debug.cfg (log volume per device, section 7),
                        system scripts onBoot.s onWait.s onConnect.s
                        (NV sys.autorun 1; by hand RUN /sys/onBoot);
                        data/ (data files of /sys/ scripts)
  /www/                 web files served in WEB mode (http://<wifi.ip>/path
                        -> /www/path; / -> /www/index.html if present;
                        no caching, no folder listings)
                        Reserved: /www/cfg and /www/ws are never served
                        (the built-in /cfg and /ws always win).

  Note: .nvram files hold the Wi-Fi password in plain text (FCAT
  redacts it; the file itself is not encrypted).

Created automatically when first needed: /scrshots/, /sys/, /imu/,
/scripts/data/ and /sys/data/ (FAPP, FWRITE, VARS SAVE; FDIR / FCAT show
them).

Timestamp (automatic file names, INFO, $.time): once the clock is set (web
UI or SD manager page connected, CLOCK n, or a client's <<TIME n>>) YYYYMMDD_HHMMSS, e.g.
20261113_142530 (the PC's local time); before that bNNNN_hhmmss = boot
count in hex (NV sys.bootcnt, +1 every boot) and time since boot, e.g.
b002A_001523 = boot 42, 0 h 15 min 23 s. The clock is lost at every
reboot. A name already taken gets _1, _2 ... added.
Each time the clock is set the event <<SYS TIME 20261113_142530
adj:+3>> is sent (adj = seconds the clock moved; adj:new = it was not
set; EVENTS SYS 0 hides it; scripts: EVENTS SYS 1 / ON SYS fn).

File names given to commands that create files (IMU REC, SCR SHOT, NV
EXPORT) follow the script rule, so a script can use them: letters, digits
and '_' only, max 31 characters, the extension optional and not counted.
Anything else: ERR name: letters, digits, '_' (max 31).
Create /images/ and /www/ yourself (missing = none).


5. CONNECTION SCREENS
---------------------

  Boot        SCR AUTO 1, black, backlight scr.bl, boot square (a
              random-colour square on the bottom edge of the glass), Wait.
  Wait        ROT 0/2 -> 1/3, SCR AUTO 0, details fade in (0.2 s),
              IMU ORIENT (below).
  Connect     IMU ORIENT (below), SCR AUTO 0, ROT 0, fade
              to black (0.2 s), /sys/splash.png
              fades in (0.8 s; "sys/splash.png" printed if missing),
              SCR AUTO 1.
  Disconnect  SCR AUTO 1, fade to black (0.2 s), Wait.
  (also on UI switch)
  Disk mode   (UI MSC, BOOT held) /sys/usbdrive.png, ROT 0; IMU ORIENT
              (below).
  IMU ORIENT on these screens - the firmware sets it only when the system
  script does not run (sys.autorun 0, or the file is missing):
    screen      firmware default   set instead by (autorun 1)
    Wait        L AUTO             onWait before
    Disk mode   P AUTO             onWait after (runs on the switch)
    Connect     P AUTO             onConnect before
    RESET!      L AUTO             (always the firmware)
  A script's setting stays until something changes it (e.g. L AUTO from
  onWait before lasts through the splash unless onConnect before sets
  another).
  Fade times: UISCR_FADE_OUT_MS, UISCR_FADE_IN_MS, UISCR_SPLASH_FADE_MS
  in src/uiscr.c. The UI command waits 300 ms before switching (its
  reply must reach the client); a BOOT double press switches at once.

  UART / USB have no connect signal: the first line received (even an
  empty one) is the connect; the session lasts until UI switch or REBOOT.

  Fades are internal: SCR TR / TRP settings are not changed.

  Details (font 1, orange on black; the interface after "UI  : " in white):

    WEB / TELNET              BLE
    UI  : WEB:80              UI  : BLE
    SSID: <wifi.ssid>          Name: <ble.name>
    Pwd : (hold BOOT)
    IP  : <wifi.ip> <wifi.cidr>
    WiFi: Waiting... | Link Active

    UART                      USB
    UI  : UART                UI  : USB - Serial
    Baud: <uart.baud> @8N1
    Pins: Tx:43 Rx:44

    MSC
    UI  : MSC - Flash Drive
    BOOT: hold to start       (white after the labels)

    RESET!
    UI  : RESET!
    MODE: NVRAM               (the selected mode only, in white: NVRAM,
                              Script or FULL; no SD card: "NVRAM - no
                              backup", the only mode)
    BOOT: TAP=mode, LONG=OK

  - "Link Active" (white): a device has joined the Wi-Fi and has an IP;
    back to "Waiting..." when the last one leaves.

  - The firmware version (e.g. 0.7.91) is shown bottom right, in grey,
    on every built-in Wait screen (not the SD manager screen, nor a
    screen an onWait script draws instead).

  - BOOT (GP0) on any Wait screen:
      long press (btn.long)  show the Wi-Fi password until released;
                             MSC: start USB disk mode (as FILES)
      double press           next interface: WEB -> TELNET -> BLE -> USB
                             -> UART -> MSC -> RESET! -> WEB
                             (second press within btn.dbl of the first
                             release; this session only, sys.ui unchanged)
  - RESET! screen (reached only by double press; not a sys.ui value or
    UI command; no interface runs and onWait is not run):
      tap                    next mode (after btn.dbl, so a double press
                             still moves on to WEB); starts at NVRAM
      long press             "Long press again..."; a second long
                             press within 5 s of releasing the first does
                             it; a tap or 5 s cancels
      NVRAM                  settings exported to SD:/sys/<timestamp>.nvram
                             (as NV EXPORT; timestamp see 4), every key
                             reset to its default except sys.bootcnt,
                             reboot. Export fails: "No backup: <reason>",
                             reset anyway.
                             No card: reset without a backup.
      Script                 run SD:/sys/onReset.s ($arg = SCRIPT) as a
                             system script, then back to RESET!
      FULL                   export, reset, run onReset.s ($arg = FULL),
                             reboot (no onReset.s: error, nothing done)
  - SD:/sys/reset.nvram at boot (before NV is used): settings exported to
    SD:/sys/b<boot>_<uptime>.nvram, every key to its default (except
    sys.bootcnt), then the file's settings (empty file = defaults only);
    renamed reset.done (a failed export is logged; the reset goes ahead).
    A bad file changes nothing and is renamed reset.bad. Results in the log. Without any of these: USB +
    esptool.py --chip esp32s3 erase_region 0x9000 0x10000 (NVS).
  - Lines too long for the screen end in '~'.


6. WEB UI
--------------

  - Join the AP; phones open the portal by themselves (needs wifi.gw 1
    and web.captive 1), or browse to http://<wifi.ip>/ (add :port when
    web.port is not 80).
  - Replies scroll as a page (works in Android's sign-in window); the
    input line and Send stay at the bottom. The page is always 2 px
    taller than the window, so it (and the "^" list) can scroll even
    when empty. While the "^" list is open the page is kept at least 1 px
    off the top, so Android doesn't take a downward swipe as pull-to-refresh.
  - Replies start at the bottom of the reply area, just above the input
    line; older lines move up and the page scrolls once it is full.
  - The input text is 16 px (smaller makes iOS zoom the page in when the
    input gets the focus); the page never scrolls sideways.
  - Sent commands are echoed as "$ cmd".
  - Enter sends; Up/Down recall history; "^" (left of the input) lists
    history - tap a command to put it in the input.
  - History is kept in the browser's local storage (max web.hist
    entries); it is never sent to the board. A line already in it moves
    to the end (exact match, case included); a line starting with a
    space is sent but not kept.
  - F5 clears the reply box. F1 shows the keys (Esc closes).
  - Mirror: a box always in the top right shows the board's screen,
    upright for the current ROT (also with SCR FLIP; the ORIENT AUTO view
    flip is not shown). Its title bar says Mirror; "v" / "^" rolls it
    down / up (rolled up by default); drag the bottom-left corner to
    resize it (aspect kept: portrait at ROT 0/2, landscape at 1/3, at
    the same scale - a 172 x 320 box turns into 320 x 172; the
    corner is 36 px on touch screens, 14 px with a mouse; not drawn).
    Rolled / size are kept in the browser. Its frame is the board's LED
    colour, softened (70 % LED + 30 % grey #999; 6 px, 2 px rolled up;
    LED off = black #000000): the board sends
    <<LED r,g,b>> when the page connects and when the LED changes (at most
    every 100 ms; not shown, not an event). While it is rolled down the
    board sends each screen update's changed area
    (binary WebSocket frames: 'M', rotation 0..3, x y w h u16 LE in the
    native 172 x 320 panel, RGB565 u16 LE; bands of at most 16 KB, merged
    while the link is busy); <<SCR ON>> / <<SCR OFF>> from the page start
    / stop it (not commands). BLE / telnet / UART / USB: see "LCD mirror on
    the serial, BLE and telnet UIs" below.
  - Page source: assets/index.html (embedded in the firmware).

  LCD mirror on the serial, BLE and telnet UIs (BLE, TELNET, UART, USB;
  src/uimir.h):
  - A client app opts in by sending the line <<SCR ON>> (and out with
    <<SCR OFF>>); no reply, not a command. A plain terminal never sends
    it, so it never gets binary data. Off again when the session ends
    (connect, disconnect, UI switch) or the USB host goes away.
  - While on, between whole text messages, each band of a screen change:
      0x1F 'M' len16 payload       len16 = u16 LE, the bytes of payload
      payload = rotation (1 byte), x y w h (u16 LE, native 172 x 320),
                w x h RGB565 (u16 LE) - the web frame without its 'M'
    Bands: at most 16 KB (USB, telnet), 4 KB (UART), 2 KB (BLE); BLE sends one
    update at most every 500 ms. If a frame cannot be sent whole (USB
    host not reading), the mirror turns off: send <<SCR ON>> again.
  - Text first: before each band the board waits while a reply or event
    is waiting, or one was sent in the last 50 ms (so a reply such as
    HELP comes out whole); a band still goes at least every 500 ms. Also <<LED r,g,b>> lines (at the start,
    then when the LED changes, at most every 100 ms).
  - 0x1F never appears in text: uiSendText sends it as '?', and GFX LOAD
    refuses it in table entries. Telnet: frames go out raw (no "\r\n",
    0xFF not doubled), so the app must use plain TCP, not the telnet
    protocol. With NV ser.echo 1 the typed <<SCR ON>>
    is echoed back (a text line).
  - Files in /www on the SD card are served first; /www/index.html
    replaces the built-in page. /cfg and /ws are always built in
    (settings and the command WebSocket) - a custom page needs /ws.
  - Anything not found redirects to the web UI page (web.captive 1;
    with 0 it gets 404 "not found").
  - Reconnect: the page checks /cfg first (2 s limit) and only then opens
    the WebSocket (3 s limit), retrying every 2 s; leaving or reloading
    the page closes it. One page at a time: a newer page takes over.
  - When the last Wi-Fi device leaves, the board closes all its web
    connections and shows the Wait screen.
  - Heartbeat: after 3 s with nothing received the page sends <<PING>>;
    the board answers <<PONG>> at once (even while a command or script
    is busy; neither is shown, scripts never see them). No answer within
    3 s: "[disconnected - no reply]" and the page reconnects.
  - REBOOT closes the page first (WebSocket code 4001): "[disconnected -
    device rebooting]", then it reconnects. (FILES stops the web UI
    when it starts: plain "[disconnected]".)
    A custom page should do the same with <<PING>> and code 4001.


7. SERIAL UI (UART / USB) AND CONSOLE
---------------------------------------

  Terminal: 8N1 at uart.baud (UART) or any speed (USB). Replies end in CR LF.
  Input lines end on CR, LF or CR LF. Typed characters are echoed when
  ser.echo is 1 (turn the terminal's local echo off, or ser.echo 0);
  Backspace / DEL erases. Control and non-ASCII characters are ignored.

  [Startup Complete - UART UI active]   (or USB) is the last line at boot
                         when a serial UI is active; press Enter three
                         times on an empty line to see it again.

  +++  then 1 s with no input (no Enter)   [debug enabled, --- to stop]
                         logs also come out on the UI port
  ---  then 1 s with no input              [debug disabled]
  With Enter instead, +++ / --- are ordinary (unknown) commands. Debug
  also ends on a UI switch or REBOOT.

  Log routing (ESP_LOGx and dbgf()), LOG AUTO (the default):
    UI = UART          logs on USB
    UI = USB           logs on UART
    BLE/TELNET/WEB     logs on both
    debug on           logs on both, including the UI port
  LOG UART / USB / BOTH fixes the port(s) instead, even the UI port (debug
  on still adds the other); LOG AUTO goes back. This boot only.
  When UART is not the UI it runs at 115200 for the logs.

  Log volume per device, from /sys/debug.cfg at boot (no file: all 4):
    0 off, 1 errors, 2 +warnings, 3 +info, 4 +"DBG ..." lines (full)
    BLE  WIFI  WEB  SD  SCRIPT  IMU  SYS (= every other tag); the tags in
    each group are listed in debug.cfg. dbgf() / DEBUG text always shows.
    LOG DEBUG BLE 0 (this boot), LOG DEBUG BLE 0 SAVE (also in the file),
    LOG DEBUG SAVE (old file shown on the UI and the monitor, then
    replaced by the standard header and all current settings).
    A device missing from the file stays at 4.
    The card is mounted early (before the LCD, I2C and IMU start), so
    only messages before that are not filtered.

  Not routed (always both ports, from the build-time console): ROM and
  bootloader messages, start-up messages before the log hook, crash
  reports, and any plain printf inside ESP-IDF.

  FILES takes over the USB port: a USB UI session ends there
  (followed by the usual reboot).

  Code: dbgf("fmt", ...) - printf-style log line, '\n' added, max 200
  chars, any task (not interrupts). See src/log.h.

8. IMU
------

  Chip: QMI8658A on I2C 0x6B; INT1 = GPIO13 (wake line), INT2 = GPIO12.
  Events are polled every 20 ms.

  TAP s d t     The chip reports each tap; firmware counts taps closer than
                imu.tap.gap into a burst. The n-th tap of a burst reports
                its order if enabled; after the highest enabled order the
                count restarts. Two quick taps: 1 1 0 -> TAP, 2TAP;
                1 0 0 -> TAP, TAP; 0 1 0 -> 2TAP. Taps less than 100 ms
                apart are lost. Works best at imu.arate 224 or more.
                Alone only: the chip's tap engine reports nothing while
                MOTION / STILL / SIGMO run (checked with IMU DEBUG).
  Engines       Turning a detector on or off reconfigures the chip with
                the sensors off (~100 ms); switching engines while the
                sensors run can leave the tap engine stuck. Changing only
                which tap orders report does not touch the chip.
  MOTION        One event when movement starts. Re-armed after quiet
                (STILL ms, or 1 s if STILL is off).
  STILL ms      Only after a MOTION (event or not): quiet for ms.
  SIGMO ms      Timed here: a motion session starts with the first movement
                after quiet (as MOTION) and ends after quiet (STILL ms, or
                1 s if STILL is off). SIGMO when movement is still seen ms
                after the start; once per session, or with REPEAT every ms
                (timed from the last SIGMO) until the session ends. (The chip's own engine
                times from its first movement and quiet does not restart
                it: "move, rest, move" fired at once. Kept, switched off:
                IMU_SIGMO_CHIP 0 in imu.c.)
  STEP          Not implemented: the chip's pedometer never counted on the
                board (no step flag at 56 or 224 Hz, any imu.step.min). The
                code is kept, switched off (IMU_STEP_ENABLE 0 in imu.c).
  ORIENT        From gravity; reported after imu.orient.hold ms. The
                number is the ROT that shows upright (SCR FLIP included).
                AUTO (view flip): when the side up is the current ROT
                turned 180 deg, the panel shows the whole picture turned
                180 deg (re-sent, instant); back to normal when ROT is
                up again. ROT, drawing, text boxes and SCR SHOT are not
                changed. A 90 deg turn (ROT mode) only sends the event.
                ORIENT without AUTO, NONE or IMU RESET end the view flip.
                The Wait, disk mode and connect screens set ORIENT
                themselves unless a system script does (section 5).
  SLEEP         The IMU goes to wake-on-motion (accel only, 21 Hz).
                SCR: backlight and LED off; commands still work (IMU
                     commands reply ERR IMU asleep; LED colour is stored
                     and shown at wake).
                RAD: as SCR, and the radio off (client dropped; it reconnects
                     after the wake, so <<IMU WAKE>> is not seen).
                CPU: deep sleep; wake = reboot (BOOT or motion).
                Wake: motion above thr, or BOOT pressed.
  CAL           Gyro X/Y/Z gain calibration; the chip loses it at
                power-off/reset, so the firmware stores it (imu.gcal)
                and writes it back at boot and IMU RESET.
  TEST          Self-test: accel > 200 mg, gyro > 300 dps on every axis.
  REC           Accel + gyro through the chip FIFO at the rate (needs
                imu.arate = imu.grate). CSV: a '#' comment line with the
                time and settings (gcal X/Y/Z or none), the header line,
                then the samples, all 3 dp, padded so the decimal points
                line up (pandas: comment='#' or skiprows=1):
                # 20261116_181005 arange:4 arate:224 grange:512 grate:224 gcal:1a3f/207c/4e12
                         t,      ax,      ay,      az,        gx,        gy,        gz
                     0.000,  -0.125,  -0.820,   0.197,    -1.640,    12.640,     1.840
                (t ms from start, g, dps). Blocks other
                commands while recording. "ERR FIFO overflow" if the
                client or card was too slow (samples lost).


9. SCRIPTS
----------

  Full language: SCRIPTING.txt (quick reference: SCRIPTING_REF.txt).
  Examples: the project's sd/ folder (sd/scripts/, sd/sys/).

  - PRINT goes to the client; DEBUG to the console.
    <<SCRIPT name END[|value]|STOPPED|ERR ...|PAUSED ...>>
    tell the client what (value: RETURN / EXIT value, SCRIPTING.txt)
    happened (END / STOPPED / ERR only once the script has gone: a RUN or
    CALL sent on it is accepted. Name = file.fn when only a function runs: UI CALL, the
    system scripts' before / instead / after; EVENTS SCRIPT 0 hides them).
  - UI EVENTS (in the script, default 1) sets what else the client sees:
      3 everything, 2 no command replies / OKs, 1 also no events of the
      sources the script turned on, 0 also no command ERRs.
  - Event sources start off in every script: EVENTS src 1|0, ON src fn
    (on) / ON src OFF (off), TIMER n ms ... (on). Events of sources that are
    off are not queued and go to the client as usual.
  - System scripts, NV sys.autorun 1 (start-up LED flash: sys.aron green,
    sys.aroff red):
    In SD:/sys/ (by hand: RUN sys/onBoot, LIST sys/onBoot, BPT sys/onBoot:4):
      onBoot.s       at the end of start-up, before the interface starts
      onWait.s       FN before / instead / after around each Wait screen
      onConnect.s    FN before / instead / after around the connect splash
    While onBoot or onWait runs, holding BOOT for 3 s sets
    sys.autorun 0 and reboots (a broken system script can't lock you out).
    onWait before/after and all of onConnect run while the UI
    waits: the new client's lines are taken after onConnect ends.
  - Data files in scripts (<data>/file.txt: SD:/scripts/data, or
    SD:/sys/data when the script started by RUN / LOAD is a /sys/ one;
    CALLed library code uses its caller's folder):
      FWRITE file text        write the text (no new line added) at the
                              file's position, overwriting / growing it
      FREAD $v file n|EOL     read n bytes (1..200) or to the end of the
                              line (CR/LF dropped); past the end: $.ok 0,
                              ERR "over-read n" (n = bytes missing); EOL at
                              the end of the file: ERR "EOF"
      FTELL $v file           the position
      FSEEK file START | END [n] | SET n | OFFS n | TAG text
                              (TAG: to the line after the first line
                              equal to text; trailing blanks ignored)
      FCLOSE file             forget the position
    POSITIONS COUNT FROM 1: byte #1 is the first byte; an empty file has
    size 0 and the first byte written is #1; the end of the file is
    size + 1 (FSEEK END = END 0). END n = size + 1 - n; results are kept
    within 1 .. size + 1. A file starts at 1 when first used; up to
    run.files (NV, default 4) or .FILES n (top of the script, 1..16)
    files at once; all are closed when the script ends.
  - VARS SAVE name [$a $$b ...] writes <data>/name.var (a new
    file each time). WITHOUT A LIST, SAVE STORES THE GLOBALS ONLY ($$);
    locals are saved only when listed.
    VARS LOAD name [$a $$b ... | ALL] sets the listed variables (all when
    there is no list); a listed name not in the file is an error.
  - BPT! in a script with no client connected: the USB serial port is the
    UI while it is paused (VARS, STEP, CONT ... typed there).
  - STOP NOW cuts IMU REC and screen transitions short; an image decode
    still finishes.
  - PC tests of the interpreter: tests/scrtest (sh run.sh).

