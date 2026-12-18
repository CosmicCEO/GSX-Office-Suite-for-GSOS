# On-device notes (ORCA/C 2.3.0 B1, GS/OS 6.0.1, CiderGS)

What the first real runs taught us. Everything here was observed in the emulator, not on hardware.

| Finding | Effect | What we did |
|---|---|---|
| ORCA/C passes a `double` in SANE extended form; the bytes at `&v` are not IEEE binary64 (1.0 printed as `00 00 00 00 00 00 00 80`) | A byte copy of a double is wrong; GSX stores numbers as IEEE | `gx_wb_f64` / `gx_rb_f64` encode and decode arithmetically (`frexp`, `ldexp`, `floor`); tested against `memcpy` for ~600k values on the host |
| A decimal literal such as `1.01` is held in extended precision | `double == literal` can be false after a correct round trip | Test code compares against a `double` variable |
| A code segment cannot pass 64 KB | One 200 KB segment fails to link ("Code exceeds code bank size") | The staging script adds `segment "NAME";` per file and splits the two largest files |
| ProDOS root directory holds at most 51 entries | Compile output filled it; "Error writing ...root" | Sources live in a `/SRC` folder, which can grow |
| No `memmem` (GNU extension) in ORCA's `string.h` | "type conflict" errors in test code | `ondevice/t.h` supplies one |
| `EXEC` only changes the shell's current language | `exec compall` gives "unknown parameters on line" | Use `execute compall` or just `compall` |
| `int` is 16 bits, `long` 32 bits | The core's explicit-width types held | No changes needed |
| Emulated runs are slow | `test_edit` (3000 random edits) takes minutes | `ondevice/t.h` can shorten the loops |

Not checked: real hardware, memory use under the Memory Manager, speed, any Toolbox code (the front end in `platform/` is still uncompiled).
