ZX FUSION VDISK
This host folder is mounted read-only as /MNT/VDISK in QEMU.
Copy 8.3 named files here and restart the VM to refresh the listing.

LANGUAGE TEST SUITES
FLOWTEST.BAS - IF, GOTO, GOSUB, FOR/NEXT, colon statements
ARRTEST.BAS - numeric arrays, indexes and map-string building
STRTEST.BAS - strings, slices, comparisons, fixed string arrays
MATH.BAS - arithmetic, DEF FN, RANDOMIZE and RND
GFXTEST.BAS - PRINT TAB, BRIGHT, INVERSE and UDG glyphs
KEYTEST.BAS - INKEY$, key codes, Shift and Caps Lock
BEEPS.BAS - BEEP sound and PAUSE timing/key behavior
BASICSUP.BAS - cross-feature integration check (run from writable disk)

INTERACTIVE CHECKS
STOPCONT.BAS - use CONTINUE at each STOP prompt
BRKTEST.BAS - press Ctrl+C to break the running loop
LOADTEST.BAS - data-array persistence using GOLFCOURSE (run from writable disk)

EXAMPLES AND UTILITIES
DEMO.BAS, GESS.BAS, GRAPHICS.BAS
FMTEST.BAS, VDISK.BAS, GOLFSET.BAS

ZXFM BASIC RETURN CHECK
Open a BAS file with Enter or F4. Type EXIT in BASIC.
ZXFM resumes with both directories and the selected file restored.
