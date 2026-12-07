# Models — how the game reads them, and what RiotFix does with that

First game only (PIH, `SUFFERING.EXE`). **Proven** = read in Ghidra or measured in the running game (RiotFix.log of 0.6.47a/b).
**Not proven** is said where it applies.

## Proven

- A model is a resource with an id `0x000G_IIII` (package, resource; the editor writes `3_00fb`), stored in the model
  object at `+4`. One model is made of chunks that share its id, each read by its own function.
- `mdu_RegisterReaders` (0x483C90, reached through the vtable slots 0x5917E8, 0x5919E8 and 0x591C50 of three model
  classes) fills a descriptor table, 0x24 bytes per chunk, with the chunk type and its reader:
  0x200 header (0x483850), 0x203 vertices (0x483100), 0x204 faces and UVs (0x482710), 0x214 (0x482880),
  0x207 static info (0x484020), 0x208 skinned (0x47AD70), 0x211 batches (0x483C40).
- A reader is `thiscall(model, stream)`. The stream is the texture reader's class (vtable 0x590FC0): base at `+0x10`,
  position at `+0x14`, limit at `+0x1C`. It runs from 0 to the limit and holds exactly the chunk's payload, without a
  chunk header: the sizes and first bytes of 3_00FB and 3_00FC match the editor's "export bin" files.
- Vertices (0x203): `u16 n`, then `n` x 3 floats and `n` x 4 bytes of normal, so `2 + 16 n` bytes.
- The chunks 0x214 and 0x208 are also called, on another thread, with an empty window; the real reads come later on the
  main thread. A chunk 0x216 in an exported model is never asked for by the game.
- A replacement with another number of vertices, faces and batches is accepted by the readers (3_00FB: 70 -> 76
  vertices; played).

## What RiotFix does

`[Modding] iModLoader=1` (default): a reader is given the bytes of a file from the mods folder instead of the game's chunk,
the way the texture reader is. The window of the stream is put back as it was once the reader returns. Nothing in the game's
files is changed.

Files: `mods\<any folders>\<package>_<resource>\<chunk>.bin` (the editor's layout, e.g. `mods\FX\3_00fb\0203.bin`), or
`<package>_<resource>.<chunk>.bin` in any folder (the names the dumps have). Hexadecimal, any case. Chunks of one model
may be given in part, but the ones given must agree with the game's others (that is the maker's to keep). A vertex chunk
whose size is not `2 + 16 n` is refused; a file that cannot be read is written to the log and the game's chunk stays.

Tools: `[Modding] iLogLoadedFiles=1` writes every chunk the game reads to RiotFix.log (id, chunk, size, first bytes);
`iDumpChunks=1` writes what each reader is given to `RiotFix.Models\` next to the log, ready to be edited and put in mods.
