# Files the game opens - DRAFT (0.6.28q, not compiled, not tried)

Purpose: before writing a loader that swaps whole package files (.odu, .fdu, .tdu ...) for copies in `mods\`, find out
how the game reaches them. `[Debug] iLogFiles=1` writes to `RiotFix.log` (`Source/RiotDiagnostics.c`, part "Which files the game opens"):
- each open: name, access, share, disposition, handle, size (or the error);
- the first 4 reads of each file: bytes asked and position; on close: reads and bytes in all;
- each `CreateFileMapping` of a watched file.

## Known
- The texture hook (`RiotTexture.c`) works on one resource after the game has the package in memory, so it cannot
  serve other types without a reader found for each.

## Deduced (not measured)
- The editor's folder name `Interface.tdu` suggests a package is one file per type with that extension. Not confirmed.
- Swapping whole files may be enough, because the user's tools already edit whole files.

## Not known (what the log is for)
- Whether the game opens packages with `CreateFile` (or a CRT that ends there), reads them whole or in pieces, or maps
  them; whether other files hold offsets into them (then a file of another size would break); whether sizes or
  checksums are checked.
- Limits of the log: only the exe's and the level library's imports are watched. Calls from other DLLs and routes
  that do not go through these KERNEL32 functions are invisible; if the package files do not appear, suspect that.

## How to read it
Play one level, close the game, and look for lines starting `[files]`. The ones to send back: the package files
(any `.odu`, `.fdu`, `.tdu`, `.xdu`, `.sdu`, `.lvl`, `.rfl` that appear), with their reads.

## Seen in play (0.6.28s, `iLogFiles=1`, The Suffering, one level)
- Every package is a set of files named `<Package>.<ext>` with the same stem, next to each other: `.db` (about 100 to
  300 bytes, read one byte at a time), then `.odu`, `.mdu`, `.tdu`, `.adu`, `.sdu`, `.qdu`, `.xdu`, `.vdu`, `.ldu`,
  `.wdu`, `.fdu`. Not every package has every extension: `.fdu` exists only for `Interface` here (3130 bytes).
- They are opened with `CreateFile` (so the exe's import is enough to see and redirect them), read by `ReadFile`, never
  mapped. Each one starts with reads of 4, 2, 4 and 2 bytes at positions 0, 4, 6 and 10 (a header), then many small
  reads: `System.odu` closed after 18719 reads for 81846 bytes. `Unspeakable.cfg` (478 bytes) has the same header.
- An extension a package does not have is asked for three times: `_Targets\WI\<folder>\<name> (WI).<ext>` (error 3,
  the folder does not exist), then the plain path twice (error 2). A file that exists is opened once, plain, and no
  `_Targets` name is tried before it in this log. Why the game asks for the `(WI)` name is not known.
- Not seen: `Suffering.rfl`'s own imports were not found ("0 slot(s) watched"); the level's files were still logged,
  so the opens come through the exe.
- Consequence: a loader that opens `mods\<same relative path>` when it exists, at `CreateFileA`, would replace any of
  these files whole, `.odu` and `.fdu` included. Not tried. What a `.odu` or `.fdu` holds is not known.
