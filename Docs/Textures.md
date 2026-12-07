# Textures — how the game loads them, and what RiotFix does with that

Everything here is first game (PIH, `SUFFERING.EXE`) unless said otherwise. **Proven** = read from the executable or
measured in the running game. **Hypothesis** = deduced, still to be tested in the game.

## Proven

- A texture is a resource with an id `0x000G_IIII`. `G` is the package (5 = Interface, 592 resources) and `IIII` the
  resource number; the editor writes it `5_0457`. The id is stored in the texture object at `+4`. Measured: the font
  object's page ids `00050457` / `00050458` are the editor's `5_0457` (128x128, DXT5, 16 432 bytes in the `.tdu`
  = 48 + 16 384) and its neighbour.
- Load path: `0x463D30` (request `{id, type, flag, category}`, an id whose high word is 0 is refused) creates the object
  through the manager (slot +0x3C), builds a descriptor through the texture class's slot +0x18 (`0x4493A0`: chunk
  type `0x40` and the reader `0x448FC0`), and hands both to the load queue (`0x468F30`). Reading happens on another
  thread: the queue's job (`0x468130`) opens the resource and the loader thread calls the reader through
  `call [job+0x40]` (`0x468604`) with a stream built on its own stack.
- The stream (class vtable `0x590FC0`) is a window on memory: base `+0x10`, position `+0x14`, limit `+0x1C`; its 32-bit
  read (`0x465650`) takes 4 bytes at base + position. Measured on `5_0168`: base `0x5DC970` (a static buffer in the
  exe), position 0, limit `0x8030`.
- The stream starts at the chunk's 48-byte header (matches the editor's documentation field by field): width, height,
  bytes per row (= width x bpp / 8), bpp (4 = DXT1, 8 = DXT5 or 8-bit palette), alpha bits, -1, flags (0x200 =
  compressed), a float (256.0), type (2 = DXT1, 3 = DXT5, 0 = palette), then a list of u32 ending in 0 (2, 1, 0).
  The pixel blocks follow at `+0x30`. `5_0168`: 256x256, 128 per row, 4 bpp, flags `0x20A`, type 2.
- The reader (`0x448FC0`, only with `config+0x10 == 0`, which was measured 0) reads width, height, bytes per row, bpp
  and the other header fields through the stream, creates the texture with `0x4476D0(width, height, bpp, flags,
  palette)`, locks it (object slot +0x6C), reads `bytes per row x height` bytes straight into it, unlocks it. It does
  not flip, convert or recompress anything.
- The texture size is read from the object on every draw and UVs are `pixel / size`, so a texture of another size
  than the original works as long as the object says so.
- The global texture filter (`0x49A620`): 0 = point, 2 = trilinear, anything else = bilinear. No per-glyph filter.
- Font glyph record (14 bytes), UV table (4 bytes per row: y, a byte of unknown use, height) and the font object are
  in the notes of the font work (`+0x24` hash chains by `(code*3)&0x7F`, page ids at `+0x224`, UV table at `+0x230`,
  glyphs at `+0x23C`).

## Hypotheses

- The rows of the payload are stored bottom to top (the editor's documentation says so). Stage 2 must check this in
  the game first (swap `5_0457` for its own exported `.dds`).
- Alpha bits 0 / 1 / 4 / 8 select a creation flag set (`0x41`, `0x10041`, `0x40041`, `0x80041`); the exact effect on
  blending is not known. A true-alpha atlas would use 8.
- The offset at `+0x54` of the object (the exponent of the header's float) is a mip bias.

## 5_014c: the console's button glyphs

Used by no PC font and by nothing the editor can show ("Find refs" is empty): it is the page of button glyphs that the
console .fdu files hold, and the PC .fdu has none. So the PC game never asks for it (it is absent from the load log of a
menu session) and it exists in the Interface package: a resource that can be filled by a loose file and used by a font
that RiotFix gives a page and glyphs. The Xbox .fdu carries these glyph codes, all with the flag for "page 1" of its
font: `E00E E00F E010 E011 E016 E017 E101` (the rectangles of the first six are 21 px wide on a 64x64 sheet).

## Plan

1. **Stage 1 (0.6.28d):** `[Modding] iLogLoadedFiles=1` writes every texture load to `RiotFix.log`. Proven in a menu session
   (203 loads on one thread): the layout above, `5_0457` / `5_0458` 128x128 DXT5 with flags `0x500020A`, a run of
   256x256 DXT1 backgrounds, no `5_014c`.
2. **Stage 2 (0.6.28e/f, proven in the game):** loose files, `[Modding] iModLoader` and `iFlipTextures`. The `.dds` is
   converted in memory (`RiotTextureFormat.c`, tested outside the game by `Scripts/TextureFormatTest.py`) and the
   stream's window is pointed at it for the original reader. The mods tree is scanned recursively (0.6.28f), so it can
   mirror the game's (`mods\COMMON\Interface\Interface.tdu\5_0457.dds`). **Proven in play** with `5_0457` (the small
   font, 128x128 DXT5) exported from the editor, passed through PNG and recompressed as BC3 without mips: with
   `iFlipTextures=1` the hint lines in the Graphics Settings menu draw correctly, with `iFlipTextures=0` they are scrambled.
   So the rows are stored bottom to top and `iFlipTextures=1` (default) is right for a DDS made top-down. Not yet tried: a
   size other than the original's, and a reload through the cache.
3. **Stage 3 (0.6.28j, a test build; the icons themselves were proven in play in 0.6.28g/h/i):** the controller-button
   atlas is carried in the DLL. `Scripts/ButtonAtlas.py` cuts the 27 icons out of `Assets/PlaystationButtons.png`,
   puts each in a cell that starts on a 4-pixel boundary with a gutter of 2 (the sheet's own layout had none), bleeds
   the colour into the transparent pixels and compresses the 256x256 page as BC3 into
   `Source/RiotButtonAtlasPlayStation.c`. `RiotButtons.c` hooks the font loader's one call site, gives every font a third
   page, `5_014c`, whose texture `RiotTextureProvide` answers with that atlas, appends one row and one glyph record per
   icon (code `0xE300 + 0x100 * family + input`; PlayStation is family 2), and `RiotPad.c` puts those codes in the
   pad's name rows.

   Proven in play: the game loads `5_014c` by itself when a font names it; the icons draw in the text's colour model;
   a glyph is drawn at its size in texels times the text scale (0.6.28h: 40-high icons came out twice as large and
   overlapped the next line, the row offset -7 moved them up and cut the top of R1).

   **Why the page is declared half its size (0.6.28j, read from the code, to be proven in play).** The glyph drawing
   method (vtable slot 0x80 of the texture object, `0x44A780`) draws a quad of (source width x scale) by (source height x
   scale) and passes the source rectangle and the object's fields +0x20 and +0x24 (width and height; deduction: the
   divisor of the texture coordinates) to the quad routine `0x58A630`. So size on screen and area sampled come from the
   same numbers, and a 40x40 icon is drawn 40 units wide. The reader `0x448FC0` stores the chunk's width and height in
   +0x20/+0x24, makes the texture from them (`0x4476D0`) and copies the pixels; afterwards the drawing is the only reader
   seen. RiotFix therefore overwrites the two fields with half the real size once the reader has returned (only for the
   embedded page, only if they hold the real size), and the glyph table is written in half units: an icon of 20 units
   samples 40 texels. To prove in play: the log line `Textures: ... is 256x256 but declared 128x128`, sharp icons the
   size of the letters, no stray texels at the edges. Unknown: any other reader of +0x20/+0x24 (a device reset would
   read the stream again through the same hook, which declares again).

   The vertical offset (row byte +2) is read at `0x48A58B`, sign-extended, multiplied by a float and added to a base (the
   draw sequence `0x48A5F0`), rounded and passed as the quad's Y: `[Controller] iControllerIconOffset` is in units.

## Font pages (static reading of PIH, not yet measured in play)

- The font loader (`0x488F..0x4892xx`) reads the page list as raw 32-bit values from the stream into the array at
  `+0x224`; they are **resource ids** (e.g. 0x00050457), not objects. Count at `+0x228` and `+0x22C`.
- `0x488820` (a virtual method of the font class, vtable entry next to `0x488800`/`0x489590`) walks that array
  (count `+0x22C`) and calls `0x4640A0(id, 1, flag, 1)` on the manager `0x5C8BD0` for each page: that looks like the
  request that makes the pages load. **Hypothesis** until measured.
- The draw code (`0x48A4D1`) takes page `n` as `[+0x224][n]` (0 when `n >= [+0x22C]`), asks the manager at `[0x5B5144]`
  (slot `+0x44`) for the object with that id and draws only if `object+0xE & 3 == 3`. The glyph record's byte
  `+0xD` is the page index and bit 7 of `+0xA` is tested on the draw path.
- Consequence for stage 3 (hypothesis): appending the id `0x0005014C` to the array and raising `+0x228`/`+0x22C`
  should be enough for the page to load (through our stage-1/2 hook) and be drawn, once glyph records point at it.

### Measured and decoded (PIH, 2026-11-29)

- Two font objects seen at the draw site `0x48A4E7`: `1116DD6C` has one page, `00050459`, 8 table rows, 142 glyphs;
  `1116DB28` has two pages (the first is `00050457`), 12 table rows, 142 glyphs. In both, `+228 = +22C` = page count and
  the array is allocated at exactly that size, so a new page needs a new array from the game's allocator `0x4E4910`.
- The font's stream loader is `0x488F90` (thiscall, one argument, `ret 4`); its only caller is the call at `0x4894F9`
  inside the font's chunk reader, which afterwards does `or [font+0xE], 8`. That call is the place to hook (the
  same way as `RedirectCall`): call the original, then grow the arrays.
- Glyph record, 14 bytes, read from a 10-byte stream record (code `0x489277`..`0x489327`, draw `0x48A4D1`):
  `+0` next in the hash chain, `+4` u16 code, `+6` u16 index of a row of the line table, `+8` u16 x in the page,
  `+0xA` and `+0xB` bytes (low 6 bits, signed: added together by the measuring code, so side spacing; bit 7 of
  `+0xA` selects the untinted colour, which keeps the text's alpha and sets RGB to white), `+0xC` width,
  `+0xD` page index (the draw pass for page `n` draws only glyphs whose `+0xD == n`).
  Line table row, 4 bytes: u16 y, a byte of unknown use, byte height. The text's row of a glyph is `row.y`..`row.y+height`.
- Not measured: what `+0xA`/`+0xB` bits 6 and 7 of `+0xB` do, and the byte at row `+2`.

## Second game

The same code exists (registration `0x44F760`, reader `0x44F1C0`) but the object and stream layouts have not been
checked, so the hook is not applied there.

### 0.6.28k - Xbox art, one shared page

All families live in ONE atlas page (`5_014c`, 512x512 texels, declared 256x256 to the game, Shrink 2), built by
`python3 Scripts/ButtonAtlas.py PlayStation=Assets/PlaystationButtons.png Xbox=Assets/XboxButtons.png` into
`Source/RiotButtonAtlas.c`. The font gets one glyph record per icon of every family (codes `0xE300 + 0x100*family + input`,
Xbox 0xE4xx, PlayStation 0xE5xx); RiotPad puts the codes of the pad in the hand into the hints. Glyph x fits one byte, so
the declared page must stay <= 256 units. Xbox cells are only a guide: an artwork belongs to the cell holding most of it
(LT pokes into the next cell). Not yet proven in play: the Xbox art, and device reset.

Noted for later (minor, not a bug seen in play): the Xbox RB glyph is cut as 22x18 while LB is 22x14, and the atlas preview
shows a stray mark at the RB cell's lower right - probably leftover pixels in `Assets/XboxButtons.png` that CutIcons took
into the icon. Check the cut of `PadRightShoulder` when the art is next touched.
