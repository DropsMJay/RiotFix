# Porting the console's pad as a real device

The plan for native controller support: not keys faked for the game, but a third input device in the engine's own
device array, so the engine answers presses, releases, holds, analog values, menus and rumble itself, exactly as it
did on the Xbox. `Docs/XboxInput.md` holds what the Xbox build does; this file holds what RiotFix will do and why,
with the measurements the design rests on and the order of the work.

**measured** = read out of the binaries. **inferred** = a reading not yet proven. **to measure** = a question stage 0
answers in play. Nothing here has been tested in play yet.

## 1. What the engine already does for a device (measured, The Suffering)

The input manager keeps an array of devices at `0x5B5418`, two entries of 0x28 bytes, ending at `0x5B5468`:

| field | what it holds |
|---|---|
| +0 | the device object |
| +4 | its state: 0, 1 or 2 (slot 1 returns 2 when the device is ready; 2 is the state the per-frame update polls) |
| +8 | its number of inputs, the stride of one row of samples |
| +0xC | another buffer the manager keeps |
| +0x10 | the samples: rows of one float per input, read as `[+0x10] + 4 * (inputs * row + input)` |
| +0x18 | how many rows are kept |
| +0x20 | when it was last polled (`timeGetTime`) |

Each entry's device is reached through a 20-slot interface. Of those, 11 slots are the same function for the keyboard
and the mouse, so they are the base class's; only 9 differ:

| slot | keyboard | mouse | what a pad must do |
|---|---|---|---|
| 0 | `0x410050` | `0x4103C0` | destructor: nothing (the object lives as long as the game) |
| 1 | `0x40FE00` | `0x4103E0` | become ready; **returns 2** on success, -1 on failure |
| 2 | 0x101 | 0x10 | number of inputs: the pad's 27 |
| 3 | 0x100 | 0x0E | how many of them may be bound: 24 |
| 4 | `0x40FB50` | `0x4104C0` | close: nothing |
| 5, 6 | shared | shared | is it open / open it; **slot 6 must answer 2**, see the state machine below |
| 7 | `0x40FE90` | `0x4100C0` | poll: write one float per input |
| 8 | `this+0x110` | `this+0x34` | where those floats are |
| 13 | `ret 4` | `0x410500` | keyboard does nothing; the pad does the same |
| 15 | `0x58CD00` | `0x58D2F0` | the input names: 6-byte rows of `(code, 32-bit string id)`, see below |

The shared ones: 5 and 6 (is open / open, through a handle at +0xC), 9 (**0.0** for both, the press threshold per
input — the pad's own thresholds go here), 10, 11 and 12 (all return 1), 14 (names the input, through slots 15 and 2),
16 (nothing), 17 (**1.0**), 18 (**0.05**, the floor the rumble mixer compares against), 19 (rumble, thrown away by
both PC devices; what arrives is described below).

**A name row is not three words (measured).** The row slot 15 hands out is six bytes, but only the first two are the
input's code: the reader at `0x40C690` takes a **dword** from the row's second byte (`mov eax, [eax+2]`) and treats
**-1** as "this input has no name". So the last four bytes are one 32-bit string id, which is why the keyboard's own
nameless row 0 (`0x58CD00`) carries 0xFFFF in both of its last words and every named row carries a small id and a
zero. An id that is neither -1 nor a real entry is not refused anywhere: the game looks it up, takes what the lookup
leaves behind and calls a method on it. The mouse's table is worth the same note - 14 rows for the 16 inputs slot 2
claims, while slot 14 bounds-checks against slot 2 - so a device must never be asked about an input it cannot bind.

**Slot 19's argument (measured).** The mixer (`0x40F7D0`) works out the frame's two motor levels, zeroes either one
below slot 18's floor, copies them into one of the engine's growable arrays and hands that array whole to slot 19 on
every device (`0x40FAC1`). The array is three words - `{ the floats, how many fit, how many there are }`, the shape
`0x4D1600` fills - and it goes on the stack by value, which is the 12 bytes the slot clears on return. The Xbox
build's own rumble slot (`0x1B0F00`) reads it the same way and settles the rest: **level 0 is XINPUT_FEEDBACK's left
motor and level 1 its right**, which are SDL's low and high frequency ones, and both are scaled by the float at
`0x2A7F80`, **45874.5** rather than 65535 - the console holds its motors to seven tenths of what they can do.

**Values are plain:** the keyboard writes 1.0 for a pressed key and 0.0 for a loose one. There is no dead zone and no
scaling in a device; all of that belongs to the binding record.

**The state machine is the whole of it.** The manager keeps a state per device in the array and polls only a device
whose state is 2 (`0x40C9E6`):

- state 0: it calls slot 5, and anything but zero moves the device to state 1;
- state 1: it calls slot 6 and **makes the answer the new state**, so an answer of 1 leaves it at state 1 for ever;
- state 2: it polls the device twice a frame.

Answering 1 from slot 6 is what made the pad work in the menus and nowhere else: slot 1 answers 2, so the pad began
at state 2 and was read; loading a level put the devices back to state 0, and from there the pad could climb to
state 1 and no further, so the engine stopped reading it. The log said it plainly once it was asked to count - "the
engine read the pad 0 times" while the pad itself was reading 1.000 - and the code said why.

## 2. What a binding record is (measured)

The lookup (`0x40C3D0`) walks the manager's table at +0x28, then the one at +0x2C, in rows of 20 bytes, to the first
row of the asked action; the query (`0x40D1A0`) then walks on while the rows keep that action. A row is:

`{ Action, Device, Code, Low, High }` — Device being the array index, Code the device's input number.

For each row of the action the query works out, with the raw value `v` of that input (`0x40C470`, by mode: 0 the
newest sample, 1 the largest of the kept rows, 5 their average):

```
if v <= Low            ->  0
else                   ->  v = (v - Low) / (1 - Low)
if |High| != 1         ->  v = sign(v) * |v| ^ |High|
if High < 0            ->  v = 1 - v
```

and returns the largest result of the action's rows. So the record carries the range, the curve and the inversion:
**an inverted axis is a record with a negative High**, and no code of ours is needed for any of it.

The table in `Suffering.rfl` at `0x10167520` is not this live table: it holds the defaults, and its rows read
Low = -1.0, High = 1.0, which would make a loose key read 0.5. **Measured in play**: every live record reads
Low = 0.0, High = 1.0, so a pad record is `{ action, 2, input, 0.0, 1.0 }`, or High = -1.0 for an inverted one.

**Measured in play** too, both tables are in use, so neither is free: +0x28 holds the player's 99 bindings and lives
on the heap, +0x2C holds 25 rows of the engine's own debug keys and lives in the executable. Our rows therefore go
into a copy of the first table with the pad's rows appended, installed at +0x28. That pointer is the game's to
change - it rebuilds the table when the bindings are loaded or edited - so RiotFix checks each frame that +0x28 is
still its own table and rebuilds it when the game has replaced it.

## 3. The design

**A pad device of our own, in the array.** A C struct with the 20-slot interface of section 1 and its own float
array, filled from SDL in slot 7 with the Xbox's own numbers (section 2 of `Docs/XboxInput.md`): 27 inputs, a radial
dead zone of 0.3 rescaled to 0..1, thresholds of 0.2 for buttons and 0.55 for triggers given out by slot 9.

**The array has to move.** It has room for two entries, and the memory right after it is in use (`0x5B5468` onwards
holds other data). So RiotFix puts a three-entry array in its own memory, copies the two static entries into it, puts
the pad in the third, and repoints the executable's 30 references. Every one of those is an instruction operand — an
address inside a `mov` or a `cmp` — so this is a table of immediates, not written assembly. It happens at attach,
before any game code runs, and the engine then initialises all three entries itself.

Two kinds of reference, and the difference is what makes or breaks it: 24 **fields**, which name the array or one
field of it (+0, +4, +8, +0xC) and simply move, and 6 **bounds**, the addresses loops stop at, which are a starting
field plus one entry per device and therefore have to grow by a whole entry. The first build of this stage missed
one bound — the end of the loop at `0x40BC50`, which is the loop that gives every device its state, its input count
and its buffers — so that loop ran for the keyboard alone and left the mouse with none of them, and the game hung.
RiotFix now checks every site holds the address it should before writing anything, and sweeps the game's code
afterwards: a single four-byte value still pointing into the old array and the whole change is put back.

**The buttons become records.** RiotFix builds a table from the live one with the chosen layout's rows (Device = 2)
appended, and installs it at +0x28, rebuilding it whenever the game replaces that table with one of its own.

**Layouts:** ten of them, the five Xbox tables renumbered to PC action ids (`Docs/XboxInput.md` section 6) and the
five PS2 ones RiotFix already uses, chosen by `[Controller] sLayout`.

**Rumble** needs nothing but the pad: the engine's mixer already calls slot 19 on every device in the array
(`0x40FAC1`), so our slot 19 passes the two motor levels to `SDL_RumbleGamepad`, in the console's order and with the
console's ceiling. The mixer asks every frame with the levels it wants playing *now*, not with events, so RiotFix
sends them on only when they change, and asks for 250 ms: longer than a frame, so an ordinary frame refreshes an
effect rather than restarting it, and short enough that a stall lets the motors fall quiet on their own.

**Walking with the stick** also needs nothing but a record. The engine's own speed code (`Suffering.rfl`
`0x10045DE3`) takes `1 - value` of the speed action when it is bound. If the pad exposes an input that reads
`1 - magnitude` while the stick is pushed and **0 while it rests**, then a record binding the speed action to it
gives: stick resting → 0 → run (nothing is moving anyway); stick at half → 0.5 → half speed; stick full → 0 → run.
LShift keeps working, because the query takes the largest result of the action's rows. The resting value is what makes
this work: an input that read 1.0 at rest would hold the player at a walk for ever.

**What goes away:** the key injection and the stick-answering hook of 0.2.x, once stage 3 proves out. Until then both
paths exist and `[Controller] Native` chooses.

## 4. Order of work, with the test that closes each stage

0. **Measure in play** (`[Debug] iLogBindings`): log the live records of a few actions with their Low and High, the
   three fields the manager fills in each array entry, and which of +0x28 / +0x2C is free. Read-only; nothing to
   break. *Closes when the log answers all three questions.*
1. **Move the array** to three entries, the third holding a pad with 27 inputs filled from SDL, with no record
   pointing at it. *Closes when the game plays exactly as before and the log shows the manager filling in entry 2's
   stride, samples and state, with its values moving as the sticks and buttons do.*
2. ~~Fill the values from SDL~~ — done with stage 1, since reading SDL was already proven by the 0.2.x controller.
3. ~~**Install the records** of one layout (Double Stick) and turn the old path off.~~ **Closed in play**: the pad
   moves, looks, fights and works the menus through the engine. Three bugs were found and fixed there, all three in
   section 1's state machine or in the record groups: slot 6 answering 1 instead of 2, the first-group test looking
   before the row instead of before the group, and two menu actions never bound - going into an item (`0x3FC`, the
   keyboard's Enter) and scrolling a long list (`0x3F2`/`0x3F3`, the mouse wheel). Closing a menu is `0x403`, the
   keyboard's Escape; the console that puts it on triangle is the PS2, whose table RiotFix cannot read, so that one
   button rests on a player's report and not on a measurement.
### The crash of the native pad: cause and fix

A save loaded into one place crashed every time the pad was a device of the engine, always identically: a jump to
an address equal to one of our own input codes, from the engine's screen walk. It is **the game's own fault**,
uncovered rather than caused, and it is fixed by two bytes and a re-aimed branch. Found in `SUFFERING.EXE`, not in
the `.rfl` where the stack pointed.

**The cause.** A hint carries markers - `To turn crank handles, press and hold <Use>, then use <LadderMove> to
rotate crank forward and backward` - and the expander at `0x40DEA0` replaces each with the keys bound to it. For
every record of the action it appends that record's code to a list kept **per device**, and the array of those
lists is built a few instructions earlier with a count of two:

```
0040E059  push 2                      ; two devices: the keyboard and the mouse
0040E05B  push 0xC                    ; twelve bytes each
0040E0B8  mov  eax, [edi+4]           ; the record's device
0040E0BB  cmp  eax, -1 / je 0x40E10A  ; the only device it refuses
0040E0C0  lea  esi, [eax+eax*2]       ; device * 3 dwords
0040E0F9  mov  ecx, [esp+eax*4+0x80]  ; that device's list - read past the end for device 2
0040E100  mov  [ecx+ebp*4], edx       ; and the record's code written through it
```

The pad is device 2. Reading one element past a two-element array hands the expander whatever the frame holds
there, and the code of the record is written through it. `<LadderMove>` covers 0x409 and 0x40A, so the loop runs
over two actions and the second pass reaches the frame's return address - which is why the jump target was always
one of our input codes (3 on the left stick, 7 on the right), and why one action alone never crashed. A player
could reach the same fault without any patch by binding three keys to walking forwards and three to backwards.

**The fix.** The test at `0x40E0BB` already exists to refuse a device; it just refuses the wrong set. `cmp eax, 2`
with an unsigned `jae` refuses device 2 and above and still refuses -1. The branch must also be re-aimed from
`0x40E10A` to `0x40E107`: `0x40E10A` is **past** the `add edi, 0x14` that steps to the next record, so refusing a
record and landing there reads it again forever. That cost one build and a hang that took the task manager -
harmless in the original, where the test never matched, and an endless loop the moment it matches something real.
Three byte values change, no instruction moves, no assembly is written. Hints name the keyboard, as they did
before the pad existed. `[Controller] iFixHintDeviceList=0` puts the fault back.

**What it took, and what it refused.** Seven explanations were tried and refused by test before this one: the
number of records; records moving when ours are inserted; a text buffer overrun; the forty-by-three hint matrix
(hooked, and the crash survived); nameless rows (`NameStringId` gave every input a real string and the crash
stayed); the input itself (`ForceCode`, `iSwapSticks`); and one picture drawn for a stick pair (`SplitWalkSticks` -
the interface atlas, texture 5_014c, does hold a stick icon, but splitting the pair across two sticks changed
nothing). What found it was comparing with the Xbox build, which has a pad and therefore a working version of the
same path - and that comparison is what showed the expander was in the executable all along.

4. ~~**Rumble** through slot 19.~~ **Closed in play.** That diagnostic earned its keep: the first run showed the
   engine reading the pad 240 times in two seconds and asking for rumble **not once**, which pointed away from
   our slot and at the mixer. The mixer shakes only the devices named in a two-slot list inline in the input
   manager (`+0x6C`, length at `+0x74`), its constructor fills both slots with -1, and the one write to that
   length in the whole executable is that constructor - so **the PC build has no rumble at all**, patch or no
   patch. The pad now lists itself there each frame (the engine empties the list when it resets). Measured
   afterwards: the list held one slot, both entries -1, and the mixer then arrived 120 times in two seconds
   asking for levels of its own, 0.315 and 0.543 on the two motors at one hit, 0.378 and 0.614 at another.
5. ~~**Walking** with the speed record of section 3.~~ **Closed in play.** The engine does the work; we only had
   to answer. At `Suffering.rfl+0x10045DD0` the player's speed is read as

   ```
   10045de3  push 0x411                   ; the speed action
   10045def  call [edx + 0x94]            ; is it bound to anything?
   10045dfc  je   0x10045e1b              ; no -> the other path
   10045e07  push 0x411                   ; yes: read its value, mode 1
   10045e0d  call [eax + 0x98]
   10045e13  fsubr dword ptr [0x1014b628] ; speed = 1.0 - value    (the constant reads 1.0)
   ```

   so the pad reports **1 minus how far the move stick is pushed** and the subtraction hands the push back as the
   speed: at the edge 1 and runs, half way 0.5 and walks. The push is the radial length of the stick halves, with
   the dead zone already taken out, which is the console's measure. One trap, and the reason the input reports
   **0 at rest and not 1**: the engine answers an action with the *largest* value among its records, so a resting
   stick reporting 1 would pin the speed at zero for the keyboard too, and walking on foot would break the moment
   a pad was plugged in. Reporting 0 at rest leaves the keyboard's own walk key deciding. This is also why the
   walk value is an input of its own (`PadWalkAmount`, index 27) rather than a reuse of the stick-magnitude
   input, which must keep reporting the magnitude itself. `[Controller] iAnalogWalk=0` goes back to always running.
6. ~~**The input names for the game's own help text.**~~ **Closed in play.** The list array is RiotFix's own with
   room for three devices (section 7), slot 14 is ours, and the two calls that turn a string handle into text are
   answered from the plugin per pad family (section 7b). What remains under this heading is the layouts: **the
   other nine**, and `[Controller]` options revisited. *Closes when each layout plays as its console screen
   says.*
7. **The button glyphs**, so a hint draws the button instead of spelling it, per family. The engine's half is
   proven - a font carrying the console's glyphs drew them from our codes - so this is data, in memory, and the
   shape of it is known:
   - the font object's three arrays grow: texture references at `+0x224` with its count at `+0x228`/`+0x22C`,
     the line table at `+0x230` with `+0x234`/`+0x238`, the glyph records at `+0x23C` with `+0x240`. The 128
     hash chains at `+0x24` have to be rebuilt afterwards, by the same `(code * 3) & 0x7F` the loader uses
   - the codes come from the `0xE2xx` block, not the console's `0xE00E`-`0xE017`, so they collide with no
     keyboard scancode (the fault in 7a)
   - the pixels go over `5_014c`, the 64x64 sheet the PC build still carries and nothing references, as DXT5
     blocks held in the DLL. Cells must sit on 4-pixel boundaries or a block bleeds one icon into the next,
     which is what the first transplant showed on screen
   - artwork exists for Xbox only, inside the game. PlayStation and Switch have to be drawn
   - **still to measure**: where a texture reference becomes a D3D texture at draw time (`0x48A200` is the
     candidate), and whether the reference array is rewritten after the first draw - if it is, growing it once
     at load is not enough

   *Closes when a hint on a DualSense draws the Cross glyph with no bleed, and the same build spells the same
   button with `[Controller] sButtonNames=off`.*

## 7. Why the pad was not named in a hint, and what it took (measured, closed in play)

A hint that names an action - "Use Mouse4, Enter or E to open lockers." - is built by the expander at
`SUFFERING.EXE+0x40DEA6`. The chain, read in the executable:

```
0040e0b8  eax = record.Device
0040e0bb  cmp eax, -1                  ; RiotFix patches this to "cmp eax,2 / jae 0x40E107"
0040e0c0  esi = Device * 3
0040e0c3  ebp = [esp + esi*4 + 0x88]   ; the device's list: Count
0040e0ca  ecx = [esp + esi*4 + 0x84]   ;                    Capacity
0040e0d1  esi =  esp + esi*4 + 0x80    ;                    {Data, Capacity, Count}
0040e0e4  call 0x4D1600                ; grows the list when it is full
0040e100  Data[Count] = record.Code
...
0040e244  call [device_vtable + 0x38]  ; row = name table + input*6   (slot 14, 0x40E500)
0040e24b  si = *(word *)row            ; the row's first word: the input's code
0040e25b  bucket = (code * 3) & 0x7F   ; a hash set of codes that are drawn, not spelled
0040e26c  in the set  -> 0x40E29D: write the code into the text as a character, two bytes wide
0040e280  not in it   -> id = *(dword *)(row + 2), then the string manager
```

Two things follow.

**The pad was skipped on purpose, and that was ours.** The lists are growable, so their size was never the limit;
what is limited is how many of them there are. `[Controller] iFixHintDeviceList` bought safety by refusing device
2 and above, so the pad was never collected and never named. **Closed in play in 0.6.28**: the array is now
RiotFix's own with room for three devices, the guard is raised to match, and a hint names the pad. What follows is
the measurement that got there, kept because the arithmetic is the whole of the work.

The frame, read from the prologue at `0x40DE80` (`push -1` / `push 0x57E03B` / `push fs:0` / `mov fs:0,esp` /
`sub esp,0x88`, then `push ebx,esi,edi,ebp`). Offsets are from `esp` in the body, and the epilogue agrees:
`add esp,0x94` after four pops, and `ret 8`.

```
esp+0x00..0x0F   saved ebp, edi, esi, ebx
esp+0x10..0x7F   locals
esp+0x80..0x8B   lists[0]  {Data, Capacity, Count}
esp+0x8C..0x97   lists[1]
esp+0x98         saved fs:0, the previous SEH frame      <- lists[2].Data would land here
esp+0x9C         the SEH handler, 0x57E03B               <- lists[2].Capacity
esp+0xA0         the __try level                         <- lists[2].Count
esp+0xA4         return address
esp+0xA8         first argument                          (0x40DECB reads it, which confirms the layout)
```

An earlier note here said `esp+0xA0` was "a local the function clears at `0x40DF1A`". That is wrong. The eight
writes to `esp+0xA0` - `0`, `1`, `2`, `3` and `0xFFFFFFFF` at `0x40DF1A`, `0x40DF7E`, `0x40E06E`, `0x40E175`,
`0x40E3EF`, `0x40E41E`, `0x40E446` and `0x40E4A2` - are the compiler tracking which `__try` block is live. So a
third device does not graze a local: **it writes its three fields over the entire exception record**, handler
pointer included. That is why the crash was immediate and total rather than a wrong name on screen.

**Two is designed in, in four places, and all four are immediates.** The array is not a variable-length thing
that happens to have two entries:

| Where | Bytes | What it says |
|---|---|---|
| `0x40E059` | `6A 02` | `push 2` - the element count given to the array constructor at `0x57CD76`, with element size `0xC` and the pair `0x40D8E0` / `0x40D8F0` |
| `0x40E401` | `6A 02` | the same count given to the destructor at `0x57CE48` |
| `0x40E149` | `83 FE 50` | `cmp esi,0x50` - the consumer loop walks the device table at `0x5B5418` in steps of `0x28`, so `0x50` is exactly two devices |
| `0x40E1C1` | `83 FE 02` | a second loop over the same two |

**And two more that look like it and are not.** `cmp ebp,2` at `0x40E1C6` and `0x40E3C3`, `83 FD 02`, sit one
instruction after the loop bound above and read the same shape, which is exactly why they were listed here as
"the two bounds after it" and raised with the rest. `ebp` there is loaded from `[esp+0x20]`, which is **how many
keys the hint is about to list**, and the test chooses the joiner: two or more keys take `2_002b` (`%s, `) and
`2_002c` (`%s or `), one takes `2_002d` (`%s`). Raised to three, a hint with two keys stopped using "or". They
were reverted and the count stands at twelve sites, not fourteen.

The lesson is the second half of the one below, and sharper: **the bytes at all fourteen sites were verified
before anything was written, and two of them were still wrong.** Verifying that a site holds what the note says
it holds is not the same as verifying that the note was right about what the site *means*. A table in a document
is a claim, including a table in this one.

**The fix, as built.** Point the array at a buffer of ours and raise the counts. Nothing new is assembled - every
site is a displacement or an immediate, and each replacement fits the space it has:

- the four indexed accesses, `0x40E0C3`, `0x40E0CA`, `0x40E0D1` and `0x40E0F9`, are `base esp + index*4 +
  disp32`, seven bytes each; dropping the base gives `index*4 + disp32`, also seven bytes (`8B 2C B5`,
  `8B 0C B5`, `8D 34 B5`, `8B 0C 85` and the address)
- the constructor's `lea ecx,[esp+0x90]` and the destructor's `lea edx,[esp+0x8C]` are seven bytes; `lea
  reg,[disp32]` is six, so each takes one `nop`
- the loop at `0x40E122` takes `lea edi,[esp+0x88]`, and `0x40E17F` `lea edx,[esp+0x88]`, the same way
- the counts are one byte each (`02` to the number of devices) and `0x50` becomes `devices * 0x28`
- and the guard of the crash fix, `cmp eax,2` at `0x40E0BB + 2`, is raised to the same number, or the patch
  below would hand the pad a list the function above still refuses to fill

`HintListPatches` in `RiotPad.c` holds the twelve, each with the bytes it expects and the bytes it writes; every
site is checked before any is written, and `OpenHintsToThePad` runs straight after `MoveArray` succeeds, since
the two have to agree on how many devices there are.

**A correction, and the record of how it happened.** This section once carried a long passage arguing that
moving the list array would not be enough, because the engine-wide device table at `0x5B5418` holds two entries
and seven loops bound it there. The table part was read correctly from the retail executable and was useless:
**RiotFix already moves that table.** `RiotPad.c` relocates it into `MovedArray` with room for eight, rewriting
24 field references and 6 loop bounds, and the log says so on every run - "the device array moved from 0x5b5418
to ... with room for 3 devices: 30 references, none left over". Six of the seven loops were already ours.

The lesson is worth more than the finding: that analysis was done against the untouched exe, and what RiotFix
already patches was never checked. Read the source before reading the binary.

**What was actually left** was only this function's own arithmetic:

- the list array on the stack, the four indexed accesses at `0x40E0C3`, `0x40E0CA`, `0x40E0D1` and `0x40E0F9`,
  and the constructor's and destructor's `lea` at `0x40E05D` and `0x40E405`, each replaceable in its own length
- the counts those two calls pass, `6A 02` at `0x40E059` and `0x40E401`
- the two bounds this function keeps for itself, which `PihBounds` does not cover: `cmp esi,0x50` at `0x40E149`
  and `cmp esi,2` at `0x40E1C1`
- the two loop `lea`s at `0x40E122` and `0x40E17F`, and the guard at `0x40E0BB`

**The buffer is static, and that is now proven safe**, by the measurement in 7a: the expander does not recurse
and runs on one thread.

## 7a. How a hint decides between an icon and a word (measured)

Section 7 ends at "get the pad collected". This is what happens to it afterwards, and most of it was already in
the retail PC build waiting to be used.

**The expander is slot 12 of the input manager.** Its vtable is at `0x58CB38`, with the class id `0x3A83126F`
in front of it, and slot 12 holds `0x40DE80`. That is the whole of its surface: the address appears nowhere else
in the executable and nowhere in `Suffering.rfl`.

**Its second argument is a font.** The test at `0x40E258` reads

```
lea ecx,[edx+edx*2] / and ecx,0x7f      ; bucket = (code * 3) & 0x7F
mov ecx,[edi+ecx*4+0x24]                ; edi is the second argument
movzx edi,[ecx+4] / cmp edi,edx         ; the node's key is the code
```

and the font loader at `0x489277`-`0x489327` builds exactly that: it reads 14-byte glyph records through a stream
reader (`+0x00` next, `+0x04` code, `+0x06` and `+0x08` words, `+0x0A`..`+0x0D` bytes) and chains each into
`[font + bucket*4 + 0x24]` with the identical `(code * 3) & 0x7F`. So the branch means **does this font have a
glyph for this input's code**:

- it has (`0x40E29D`) - the code itself goes into the hint as a 16-bit character and the font draws the icon;
- it has not (`0x40E274`) - the row's 32-bit string id is resolved and the name is spelled.

When the resolved text comes back empty the expander writes the literal `<No Mapping>`, built character by
character at `0x40E304`-`0x40E354`. The list is joined with the strings `2_002b` (`%s, `), `2_002c` (`%s or `)
and `2_002d` (`%s`).

**The codes are Private Use Area, in blocks.** Keyboard: 238 rows at `0x58CD00`, codes `0xE000`-`0xE0ED`, the row
index being the DirectInput scancode. Mouse: 14 rows at `0x58D2F0`, `0xE0F0`-`0xE0FD`. The code is
`0xE000 + the device's input index`, with the device not part of it. RiotFix's `0xE000 + input` is therefore the
console's own scheme, not a collision to be fixed.

**The console's fonts carry the button glyphs; the PC's do not.** This was got wrong first, and the record of
how is worth as much as the finding.

The Xbox `Interface.fdu` holds two fonts of 91 glyphs whose texture pages include `5_014c`, the 64x64 button
sheet, and both carry the same seven glyphs on it, each with `left = -128`, the special advance that sets an icon
against the text:

| code | input | line (y, height) | x | width | cell |
|---|---|---|---|---|---|
| `0xE00E` | 14 `PadNorth` | 0, 22 | 0 | 21 | Y |
| `0xE010` | 16 `PadEast` | 0, 22 | 21 | 21 | B |
| `0xE00F` | 15 `PadWest` | 22, 22 | 0 | 21 | X |
| `0xE011` | 17 `PadSouth` | 22, 22 | 21 | 21 | A |
| `0xE016` | 22 `PadLeftShoulder` | 44, 21 | 0 | 21 | the dark circle (the Black button) |
| `0xE017` | 23 `PadRightShoulder` | 44, 21 | 21 | 21 | the white circle (the White button) |
| `0xE101` | - | 38, 15 | 44 | 15 | the white square |

The code, the line and the x are the file's; which icon sits in each cell is read off the atlas, whose columns are
at x 0, 21 and 44. The four face buttons land on the four codes RiotFix already gives them - the input order came
from the Xbox executable (`XboxInput.md`) and the glyphs were cut for that same order, and the two agree without
either having known about the other. `NameIds` already leaves those four at `0xFFFF`, "icons on the console, no
text here", which turns out to be right for the right reason.

**The PC's `Interface.fdu` is a different file**: Arial 22 on pages `5_0457` and `5_0458`, Bad Cargo 32 on
`5_0459`, 142 glyphs each (the extra fifty over the Xbox's 91 are accented letters), and **not one glyph in the
private-use range**. The game confirms it at run time - `[Debug] LogHintExpander` reports `resource 0x50002, 142
glyphs, 2 texture page(s)` and `resource 0x50003, 142 glyphs, 1 texture page`, with every button code answering
`no`. So the PC build kept the texture in the Interface package and dropped the glyphs that point at it.

SurrealEd reporting `5_014c` as used by nobody was therefore **correct for the PC data** and misleading only for
the Xbox data, where the font does reference it from inside the `.fdu` chunk, which its resource graph does not
walk.

The first reading of this said the opposite - that the PC fonts still carried the glyphs - because the `.fdu`
parsed at the time was the Xbox one, taken for the PC's. The numbers that would have caught it were there from
the start: 91 glyphs against the 142 the game reports, and texture ids in the `0x3dc` range against the PC's
`0x457`. Check which build a file came from before building on it.

**The `.fdu` file, read and rebuilt byte-identical.** An `SRSC` container: `u32` at offset 6 is the directory's
offset, and the directory is 14-byte entries `{u16 type = 0x0700, u16 id, u16, u32 offset, u32 size}`. Each chunk
opens with 22 bytes `{u32 size-4, u32 1, u16 0, u32 size-22, 8 zeros}` and then the font itself: line height, cap
height, one unknown, the texture count twice, the references (`index | package << 16`), the line count twice, the
lines (4 bytes: `u16 y`, `u8 height`, `u8`), then `u32 groupCount` and per group `{u16 tag, u16 count}` - tag 0
is every platform, and any other tag has to match the word at `[0x5C6E9C]` - and last the 10-byte glyph records
`{u16 char, u16 line, u16 x, i8 left, i8 right, u8 width, u8 texture}`. Chunks are aligned to 16 bytes, and a
16-byte record holding "WI" or "XB" sits in front of the directory. `left = -128` is the advance that sets an
icon against the text rather than beside it.

**Three black screens came from one byte of that header.** The rebuilder wrote `SRSC`, `01 01` and ten zeros,
and byte 10 of the original is `03`. The game loaded the file, found nothing it understood and drew nothing, with
no message anywhere. What found it was not reading the loader again: it was running the *original* file through
the rebuilder and comparing the output with the input, which took a minute and should have been the first thing
done. A builder for a format nobody documented has to prove it is faithful on a file whose correct output is
already known, before anything it writes is trusted. Both scripts now start from the original's first sixteen
bytes and the round trip is identical.

**This predicts a fault in the retail PC build, and the prediction held.** The font is asked before the name, and
it knows nothing about which device a code came from. A keyboard key whose scancode is `0x0E`, `0x0F`, `0x10`,
`0x11`, `0x16` or `0x17` - BackSpace, Tab, Q, W, U, I - therefore draws a controller icon in a hint instead of
its own name, and W is a default movement key. Tested with a font built by hand carrying the Xbox glyphs: the
hint that should read `Use W, A, S, D to move` drew the icon of `0xE011` where the W belonged. So the whole chain
is confirmed live - code to bucket to glyph to character - and the collision is confirmed with it. It is
harmless in the shipped data, where no font has those glyphs, and it has to be answered before stage 4 adds any.
The answer is not a new code: the drawn path is reached with the input's own code and nothing else, so what has
to change is **which codes carry glyphs**. The console's six are the ones that collide; a glyph set of our own in
the `0xE2xx` block, where no device has an input, collides with nothing.

**The names only exist for PS2.** The PC and Xbox `System (2)` string tables differ in exactly 25 entries, and
they are the controller's: `2_002e`-`2_0044` and `2_0047`-`2_004a`. Everything else of the Xbox file's 98 entries
is identical; the PC file's extra 161, `2_0064`-`2_0104`, are the keyboard and mouse names, which the Xbox build
had no use for.

| | PC (PS2 wording) | Xbox wording |
|---|---|---|
| `2_002e` / `2_002f` | START button / SELECT button | START / BACK |
| `2_0030` / `2_0033` | L1 button / R1 button | left trigger / right trigger |
| `2_0032` / `2_0035` | L3 button / R3 button | left thumb / right thumb |
| `2_0036` / `2_0037` | left / right analog stick | left / right thumbstick |
| `2_0038` | directional button | D-pad |
| `2_0039`-`2_0044` | analog stick and directional button, each way | thumbstick and D-pad, each way |
| `2_0047`-`2_004a` | analog stick up & down, left & right | thumbstick, the same (`2_0049` says "thumbstick stick") |

`2_0031` and `2_0034` keep the PS2 "L2 button" and "R2 button" in the Xbox file: the only two entries of the
controller's range it never rewrote, so the Xbox build did not use them. Those two are the ones `NameIds` gives
to the triggers, while the two the Xbox build rewrote to "left/right trigger" are the ones it gives to the
shoulders. That is not a mistake - with PS2 wording, L1 is a shoulder and L2 a trigger - but it does mean the
Xbox ids cannot simply be swapped in.

RiotFix supports pads from PlayStation to Switch, so the text has to come from the plugin whatever the game's
table says. The lever is `0x40E2DD`, a direct `E8` call to `0x4845C0`, the function that turns a string handle
into displayed text: `RedirectCall` reaches it with no assembly. Five sister sites at `0x40BDE3`-`0x40BF5E`, in
the input manager, are the controls screen, so the same redirect names the pad there too. Which input is being
named is known by taking back the pad device's slot 14, borrowed from the engine today - and that same slot
decides icon or word, because the code it hands out is what the font is asked about.

**The thread question is answered.** `[Debug] LogHintExpander` (0.6.28a) wraps slot 12 and counts. One session
through the opening of the game, with cutscenes and a level load: **50 calls, at most 1 inside at once, 1 thread,
deepest 1.** So the expander neither recurses nor runs on more than one thread, and a static buffer for the list
array is sound. The same answer clears the note that slot 14 would write to say which input is being named.

Two things came with it.

**It has one caller.** All 24 named calls came from `Suffering.rfl+0x6a599`, and nothing else ever called it.

**It is handed two different fonts.** The first ten calls got `font 1121497c` and the rest `font 11214738` - the
two fonts of `Interface.fdu`. Both carry the same seven glyphs, so which one a hint uses does not change whether
the icons appear.

**And a label of ours was wrong.** The first argument is not an action id: it is the hint's text. At `0x40DECB`
the expander pushes it to `wcslen` (`0x58B310`), doubles the answer, floors it at `0x200` and allocates an output
buffer of twice that, then tests `WORD PTR [ebp]` for the empty string. The log settled it before the reading
did - every value was a heap pointer, and an action id is a small number. The `0x200` is also the cap that the
screen-text instrument was chasing in 0.4.x.

## 7b. Naming the pad's buttons from the plugin (measured, closed in play)

The spelling path is five calls, all of them direct `E8`, so `RedirectCall` reaches every one of them and no
assembly is written:

```
0040e244  call [device_vtable + 0x38]   ; slot 14, thiscall, one argument: the input index
                                        ;   -> a 6-byte row: u16 code, u32 string id
0040e28a  call ...                      ; the id becomes a string handle
0040e2dd  call 0x4845C0                 ; thiscall(handle, &length, 1) -> found, and the length in characters
          ...                           ; the engine allocates length*2 bytes
0040e389  call 0x484500                 ; thiscall(handle, buffer, 1, length) -> the characters are copied in
0058b2bc  call ...                      ; appended to the hint
004e4a40  call ...                      ; the buffer is freed
```

**Two hooks are enough, and they need one note from a third.** `0x4845C0` is asked how long the name is and
`0x484500` is asked for the characters; answering both with our own text puts any word we like into a hint, with
the engine still doing the allocating, the joining and the freeing. What neither call knows is **whose** name it
is being asked for - it has only a string handle - so the input index has to be carried from slot 14, which is
the call that turns an index into a row. RiotFix takes that slot over for the pad device (it was borrowed from
the engine's generic `0x40E500` until now), writes down which input it was asked about, and the two hooks read
that note. Taking the slot is also what decides icon or word, because the code the slot hands out is the code
the font is asked about: `0xE000 + input` for a code with a glyph, and the `0xE200` block for one without.

**Both of those calls are `thiscall`, and that cost a build.** The first version made them `__stdcall`, because
neither body reads `ecx` anywhere - arguments on the stack, `ret 0xC` and `ret 0x10`, and nothing else. The game
died in the heap a few allocations after the first hint. `ecx` is not for them: both pass it on to `0x464000`,
whose first instruction is `mov edi,ecx` and whose second act is to take a lock at `[edi+0x1C]`. The call sites
set it to `0x5C9C98`, the string manager. A hook that does not pass it through leaves that lock on whatever was
in `ecx` - which was `esi + 4`, `esi` being the allocation size, so the lock landed on 16 for "Cross" and on 6
for an empty string, and those addresses were written to.

The reading that would have caught it: **a body that never reads `ecx` is not a body that does not receive
it.** A function reached only through a call site that sets `ecx` is `thiscall` whatever its own instructions
do with it; the test is who passes it on, not who reads it. Four `E8` sites were checked for the hook and the
one thing not checked was the calling convention of the two functions being replaced.

**What a hint says now**, on a DualSense, with the words coming from the plugin and the joiners from the game:

```
Use R1, Mouse1 or Num 0 to attack with the current weapon.
Use SELECT or G to look at maps.
Use Cross, Mouse4, Enter or Lft Alt to open lockers.
```

Three joiners in three hints, the comma and the "or" in the right places, which is also the test that the two
`cmp ebp,2` sites of section 7 belong where they were put back.

**The families.** `SDL_GetGamepadButtonLabel` on the south face button answers A, B or Cross, which is the whole
family test - one reading of one button. Four sets of words are carried in the plugin (generic, Xbox,
PlayStation, Nintendo), and `[Controller] sButtonNames` overrides the answer or turns the naming off. The game's
own table cannot serve: its 25 controller entries are PlayStation 2 wording in the PC file, and the Xbox file's
replacements are not swappable, since L1 and L2 are a shoulder and a trigger on the PS2 and the two builds give
those four ids to different buttons.

**Superseded by RiotButtons (0.6.28g test build): `InputIsDrawn` now asks the module that carries the icons. What follows was true until then.** `InputIsDrawn` was held at false behind
`FontHasButtonGlyphs 0`. With it true, an Xbox pad would read `<No Mapping>` on A, B, X and Y: the code gets a
glyph-bearing code, the retail font misses it, the row's string id is resolved instead - and the console drew
icons for those four, so it carried no text for them and `NameIds` holds `0xFFFF` there. The drawn path is kept
because it is proven; it waits for stage 4 to put real glyphs behind it, and that one constant turns it on.

## 8. Ties That Bind

The same, with its own numbers (array `0x6156E8`, speed action `0x400`, slots one further on).

### Measured in Ghidra (stage 0 of Ties That Bind)

- **The array:** `0x6156E8`, two entries of 0x28 bytes, ending at `0x615738`. Search Memory for `?? 56 61 00` and
  `?? 57 61 00` gave 28 + 8 hits; leaving out `0x6156D0` (another object), `0x615790` and `0x615794` (render states)
  there are 24 fields (17 at +0, 5 at +4, 1 at +8, 1 at +0xC) and 6 bounds (3 at +0, 2 at +4, 1 at +8): the split The
  Suffering has. The sites are in `RiotPad.c`.
- **The devices are static objects**, `0x63E410` (the keyboard) and `0x63E948` (the mouse), built by static
  initialisers (`0x5D9980` and `0x5D99E0`: the base-class constructor `FUN_00411220`, then the vtable, then `atexit`).
  That is why nothing calls the constructor `FUN_00411630`. The array's own device fields hold these addresses.
- **The vtables:** keyboard `0x5E72B0`, mouse `0x5E78A0`, 20 slots each. Slots 5, 6, 9, 10, 11, 12, 14, 17, 18, 19 hold the
  same function in both (14 is `0x40F8E0`, 18 `0x40F8D0`, 19 `0x4112F0`), the base class's. They differ at 0, 1, 2, 3, 4,
  7, 8, 13, 15 and 16. The keyboard's slot 13 is `0x411280`, a stub in the run of `0x411250`/`0x411260`/`0x411270`
  (not read yet beyond that; `RiotPad.c` checks that it is `ret 4` before using it).
- **Bindings:** the lookup `FUN_0040D8B0` walks the table at manager+0x28 and then the one at +0x2C, records of 6
  words (24 bytes), the same shape as The Suffering with a bigger record.
- **Rumble:** the mixer is the function holding `0x410B20`, probably slot 30 of the manager (`0x4108F0`); it calls the
  device's slot 18, then slot 19 with a 12-byte array by value, and its list of devices sits at manager+0x6C/+0x74,
  as in The Suffering. Read in Ghidra: the mixer is `0x4108F0`; the list check is `0x410B51-0x410B6A` (`cmp edi,[ecx]` over `[ebp+0x6C]`, length `[ebp+0x74]`), the slot 19 call is `0x410BAE` (`call [edx+0x4C]`), the floor is slot 18 (`[+0x48]`) of device 0, and the loop ends at `0x615738`. Same structure as The Suffering's, so the pad is listed the same way (0.6.31r).
- **Not known yet:** the manager's state machine for the devices (assumed the same as in The Suffering: only a device
  in state 2 is polled; stage 1 supports it, the engine read the pad 240 times in 2 s) and rumble.

### Measured for stage 2 (bindings of Ties That Bind)

- **The manager** is a static object at `0x63D848`, built by the static initialiser `0x5D9560`
  (`FUN_0040E7F0`, then `atexit(FUN_005DEC50)`). Its constructor zeroes +0x28 and +0x2C and does not allocate; its
  destructor (`FUN_0040E880`) frees +0x34 and +0x08 and leaves the tables alone. There is no access to
  `0x63D870` (+0x28) by fixed address: Search Memory found none.
- **Who writes +0x28** (Cheat Engine, "find what writes", one instruction in a whole session): `0x40D6B8 mov [ecx],eax`
  with `ECX = 0x63D870` and `EAX` the new table, inside `FUN_0040D6B0`, reached from `0x40D6A0` (`(this, table,
  flag)`, whose `JMP` at `0x40D6AB` is the only reference to it). It takes the table, stores the pointer and walks the
  records: for each whose `low` is `-1.0f` it asks the device (`array[device * 10]`, slot 9) for the value and stores it.
  It allocates and frees nothing. Reads of the slot: `0x40D8B0` (the lookup) and `0x40DDB7`. Which branch of `0x40D6A0` the
  decompiler shows for flag 0 is not settled (the write seen was in `FUN_0040D6B0`); it does not matter for the port.
- **Who builds the table** is the rfl: `FUN_6DE75290` writes records of five dwords `(action, device, code, -1.0f,
  1.0f)` into a stack buffer (the sixth is never written), ending with `(-1, -1, 0, -1.0f, 1.0f)`, from the default table,
  the player's remap configuration and a `switch` that gives 0x3F9, 0x3FA, 0x401 and 0x402 the mouse's axes 2, 3, 0 and 1 of
  device 1; then calls `FUN_6DE5FAC0`, which counts the records, allocates `(count + 1) * 0x18 + 4` bytes with the rfl's
  own `FUN_6DE7AAD0(0, size)`, copies five dwords per record, calls the manager's slot 0 with the copy and flag 0, and
  **frees the previous copy it kept itself** (`free(this+0x58)`), keeping the new one there.
- **So no allocator of the game is needed.** A table of ours in the manager's slot is never freed by anyone (the rfl
  frees only its own copy, which the manager does not point at once ours is installed). `Allocate = 0` in
  `RiotPad.c` means RiotFix's own `calloc`. A deduction from the code: the play test closes it, in particular opening
  and accepting the Controls screen after our table is in, which makes the rfl rebuild and `InstallRecords` redo ours.
- **Action ids** (the Keyboard controls screen against the default bindings in the log, key by key; "play" = also
  seen changing in a `iLogActions` test in play): MoveForward 0x3F7, MoveBack 0x3F8, StrafeLeft 0x3FE, StrafeRight 0x3FF
  (arrows and W S A D; play), RunWalk 0x400 (Left Shift; play), Crouch 0x3FB (C; play), RangeAttack 0x3EA (Q), NextThrown
  0x3F4 (X), Reload 0x3F5 (R), Use 0x3EC (E, Return, mouse button 4), ToggleFlashlight 0x3F6 (F), Insanity 0x3EE (V),
  Examine 0x3ED (Left Control), Map 0x41D (2), Documents 0x41E (1), Archives 0x41F (4), Next/Previous Screen 0x44B/0x44C
  (numpad 6/4), QuickSave 0x44D (F5), QuickLoad 0x44E (F9), Pickup Weapon 0x44F (Z), NextWeapon 0x3F3 (wheel, both
  directions), 0x420 Space and Enter in a menu (play), 0x421 Escape, 0x422 the left mouse button (play). Mouse buttons are
  device 1 code 5 + N (button 1 is 6, measured in play; button 4 is 9, matching Use; the wheel is 4 and 5).
  **Deduced:** Jump 0x3EB (mouse button 2 = code 7), SecondaryAttack 0x44A (button 3 = code 8; it sits in the shortcut
  block, so it is less sure). **Open:** Attack (0x3E9, 0x3F0 and 0x422 are all on code 6), the camera ids, and 0x3FC,
  0x3FD, 0x3F0 (no name seen).
- **The PS2 build's own five layouts for Ties That Bind** (read off its Controller Settings screens, five screenshots from
  PCSX2; this is the console's table, not the PC's). Shoulders are L1/L2 above and R1/R2 above; the d-pad is read
  top-to-bottom by label as up, left, down, right, which is a reading of where the lines end, not a measurement.
  Sticks: left Move and right Turn/Pitch, except Left Handed (swapped) and Single Stick (left Move/Turn).
  - *Double Stick (default)*: L1 Crouch, L2 Throw, R1 Jump, R2 Attack; Triangle Insanity Mode, Circle Secondary Attack,
    Cross Use, Square Cycle Weapon/Pickup; d-pad up First Person, left nothing, down Reload, right Cycle Thrown; R3
    Flashlight; L3 nothing.
  - *Double Stick + Roll*: the same, with L1 named Crouch/Roll.
  - *Cycle/Fire Proximity*: L1 Cycle Thrown, L2 Throw, R1 Cycle Weapon/Pickup, R2 Attack; Triangle Secondary Attack,
    Circle Crouch/Roll, Cross Jump, Square Use; d-pad up First Person, left nothing, down Reload, right Insanity Mode;
    R3 Flashlight.
  - *Left Handed*: sticks swapped; L1 Jump, L2 Attack, R1 Crouch, R2 Throw; Triangle First Person, Circle nothing, Cross
    Reload, Square Cycle Thrown; d-pad up Insanity Mode, left Secondary Attack, down Use, right Cycle Weapon/Pickup;
    L3 Flashlight; R3 nothing.
  - *Single Stick*: L1 Strafe Left, L2 Throw, R1 Strafe Right, R2 Attack; Triangle Secondary Attack, Circle Reload, Cross
    Use, Square Jump; d-pad up First Person, left Cycle Thrown, down Insanity Mode, right Cycle Weapon/Pickup; L3 Crouch;
    R3 Flashlight.
  All five put Map on Select and Pause on Start. 0.6.31b uses The Suffering's layout table, which is a different game's;
  these five replace it once the ids are proven in play.
- **The Xbox build's five layouts for Ties That Bind** (five xemu screenshots of its Controller Settings; the console's
  table, not the PC's). They are **not** the PS2 ones with other names: the shoulders are not used for the actions the
  PS2 puts there. Triggers are named Throw (left) and Attack (right); L3/R3 are the stick clicks; Black and White are
  the two small buttons (which is which is not stated by the screen). Where a label's line is blank the button is
  unbound. Map is Back and Pause is Start on all five; Invert Pitch Axis is a separate option.
  - *Double Stick (default)*: L-trigger Throw, R-trigger Attack; L3 Crouch, R3 Flashlight; Y Cycle Weapon/Pickup, X Use,
    B Secondary Attack, A Jump; upper small button Cycle Thrown, lower small button Insanity Mode; d-pad up First Person,
    down Reload, left and right nothing.
  - *Double Stick + Roll*: the same, with the upper small button named Crouch/Roll, L3 still Crouch, and d-pad left Cycle
    Thrown.
  - *Cycle/Fire Proximity*: L-trigger Throw, R-trigger Attack; L3 Reload, R3 Flashlight; Y Secondary Attack, X Crouch/Roll,
    B Use, A Jump; upper small button Cycle Thrown, lower small button Cycle Weapon/Pickup; d-pad up First Person, down
    Insanity Mode.
  - *Left Handed*: sticks swapped (left Turn/Pitch, right Move); L-trigger Attack, R-trigger Throw; L3 Flashlight, R3
    Crouch; Y First Person, X and B nothing, A Reload; upper small button Insanity Mode, lower small button Cycle Thrown;
    d-pad up Cycle Weapon, left Secondary Attack, down Jump, right Use.
  - *Single Stick*: L-trigger Strafe Left, R-trigger Strafe Right; left stick Move/Turn, L3 Crouch, right stick
    Turn/Pitch, R3 Flashlight; Y Jump, X Use, B Secondary Attack, A Attack; upper small button Throw, lower small button
    Insanity Mode; d-pad up First Person, left Cycle Weapon/Pickup, down Reload, right Cycle Thrown.
  The PC build's pad code is the Xbox's lineage, so these are the candidates for the TTB layouts (the PS2 ones above stay
  as a record). Not decided yet: which of the two small buttons is Black and which White, and the ids for First Person,
  Roll and Cycle Weapon vs Pickup, which the proven list does not have.
- **First crash of stage 2 (0.6.31b), and the same wall as section 7.** The expander at `0x40EAA0` (the TTB counterpart
  of The Suffering's `0x40DEA0`: a `strncmp` over the hint's markers, `FUN_0040D8B0` for the action's records, then for each
  record `lists[device]` at `esp + 0x7C + device * 12`, grown by `FUN_004E4210(count + 1, 4)`, and the record's code
  stored at `0x40EB15 mov [ecx+ebp*4],edx`) keeps one list per device in a stack array of **two**. The crash was the pad's
  record of 0x421 (device 2, code 0): `lists[2]` is past the array, so `ECX` read as 0 and the store went to
  `0x419367F0`. The guard is the `cmp eax,-1 / je` at `0x40EAD6`; it becomes `cmp eax,2 / jae` with the jump moved to
  the `add edi,0x18` at `0x40EB1C` (the original `je` lands after it, which for a refused record would test the same
  record again for ever). Other consumers of the table that index a per-device structure are not checked: the Controls
  screen and the second loop at `0x40EB40` (`cmp esi,0x50`, two devices; it only walks the real devices, which is right
  while the pad is not named in hints) are what the next test shows.
- **What 0.6.31c's play log showed about menus.** The keyboard's Up and Down in the main menu ask for 0x40E and 0x40F
  (0xC8 and 0xD0 are also bound to 0x40A and 0x40B, which were not asked there); Left and Right ask for 0x40C and 0x40D;
  Enter and Cross both change only 0x420, and only Enter selects; Escape asks for 0x41D (the map) as the pause menu opens,
  and 0x421 was asked once in another session. None of the second table's actions (0x000 to 0x040) was ever asked.
  **Reading, not measured:** the interface acts on the second table (+0x2C, static at 0x6151C0) through a call the action
  query hook does not see, so 0.6.31d puts a pad record beside every record of Enter, the numeric Enter and Escape there.
- **0.6.31d's play log, menus.** Cross selects in the main menu with the records added beside Enter's in the second
  table (`+0x2C`): the reading above is confirmed for selecting (a play test, not a measurement of how the call is made).
  Triangle did nothing, as built: it was bound to Insanity only. In a menu set (`03f0df0c`) Escape asks for 0x421 and Start
  changes it; in play (0.6.31c) Escape did not ask for 0x421.
- **Previous and Next Screen** (map, documents, archives): Numpad 4 (`0x4B`) asks for 0x44C and Numpad 6 (`0x4D`) for 0x44B,
  both in a screen set in mode 0 (0.6.31e log), matching the table. L1 and R1 are bound to them in 0.6.31f.
- **The camera in play** is the mouse's four inputs on 0x401, 0x402, 0x3F9 and 0x3FA (set mode 1; the rfl's switch binds
  device 1 codes 0, 1, 2 and 3 to them in that order), and the menu cursor is 0x423 to 0x426 (mode 0), the same four codes.
  From which codes read together I deduced that 0x401 and 0x402 were left and right and 0x3F9 and 0x3FA up and down; **the
  play test of 0.6.31d refuted it**: with `sTtbLook=0x3F9,0x3FA,0x401,0x402` (up, down, left, right) the pad's up and
  down turned the camera left and right and left and right looked up and down. So **0x3F9 and 0x3FA are the horizontal
  pair and 0x401 and 0x402 the vertical one**; the sign inside each pair is not known yet. The mouse gives values well above 1 (up to 5.9 in one frame), the pad at most 1.
- **Records are six dwords here and five in The Suffering**, so `RiotPad.c` walks a table by `RecordSize`; the
  terminator is copied whole from the game's table.

Each stage is a build you test; none of the later ones is written before the earlier one is proven in play.
