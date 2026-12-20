# SimpleOS direct filesystem read integrity

[Executable specification](../../../../../../test/03_system/os/simpleos/feature/simpleos_file_facade_read_integrity_spec.spl)

## Guest fixtures

Provision a writable test image with a mounted FAT32 root. Place these files
in the root before running the spec. All lengths are in bytes and contain no
implicit newline.

- `/RANGE.TXT` contains 4094 ASCII `a` bytes followed by `abWXYZ`.
- `/EMPTY.TXT` is empty.
- `/EXACT.TXT` contains 1,048,576 ASCII `a` bytes.
- `/LARGE.TXT` contains 1,048,577 ASCII `a` bytes.
- `/MISSING.TXT` is absent.

## REQ-003 — Bounded direct filesystem reads

1. Measure the range fixture and read six bytes starting at offset 4094.
   Expect 4100 bytes and the boundary marker `abWXYZ`.
2. Read ten bytes starting at offset 4098 and one byte starting at offset
   4101. Expect `YZ` and empty text.
3. Open the missing and empty files for measurement and reading. Expect size
   -1 and nil for the missing file, and size 0 and empty text for the empty file.
4. Measure files at and above 1 MiB. Expect the exact size and -1 respectively.
   A positional read crossing the cap returns only the byte below the cap.
