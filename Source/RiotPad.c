/*
 * RiotPad - the console's pad as a device of the engine's own kind ([Controller] NativeDevice, Docs/PadPort.md).
 *
 * The PC build dropped the pad class and kept everything around it. The engine still keeps an array of input
 * devices (The Suffering: 0x5B5418, two entries of 0x28 bytes, the keyboard then the mouse), still reaches each one
 * through the same 20-slot interface, still keeps a block of samples per device, still looks a binding record's
 * device number up in that array, and still calls the rumble slot on every device in it. So a pad does not need a
 * path of its own: it needs to be the third entry.
 *
 * What a device has to answer, measured from the keyboard and the mouse (slot, what the engine does with it, how
 * many bytes of arguments it pops):
 *
 *   0  destructor                      ret 4      8  where its values are                ret 0
 *   1  become ready, answer 2          ret 0      9  the press threshold of one input     ret 4
 *   2  how many inputs it has          ret 0     10,11,12  "yes" (the keyboard answers 1) ret 0
 *   3  how many may be bound           ret 0     13  unused by the keyboard               ret 4
 *   4  close                           ret 0     14  the row naming one input             ret 4
 *   5  is it open                      ret 0     15  where those rows are                 ret 0
 *   6  open it                         ret 0     16  unused                               ret 4
 *   7  poll (seconds, reset)           ret 8     17  1.0   18  the rumble floor, 0.05     ret 0
 *                                                19  rumble: the two motor levels         ret 0xc
 *
 * Values are plain: the keyboard writes 1.0 for a pressed key and 0.0 for a loose one, with no dead zone and no
 * scaling, because the binding record carries the range, the curve and the inversion. This pad writes the Xbox
 * build's own 27 values in its own order, with its radial dead zone and its trigger threshold, so the console's
 * layout tables can be used as they stand.
 *
 * Slots 13 and 14 are borrowed from the engine rather than written here: 13 because the keyboard and the mouse
 * disagree about how many arguments it takes (4 bytes against 12), so the keyboard's is the one proven safe for a
 * device that is not the mouse, and 14 because it is already generic - it asks this device's own slots 15 and 2 and
 * hands back the row for the input.
 *
 * The array has to move: it has room for two entries and the memory right after it holds other data. So RiotFix
 * puts a three-entry copy in its own memory and repoints the engine's 29 references to it. Every one of those is an
 * address inside an instruction - the operand of a mov or a cmp - which is why no assembly is written here. It all
 * happens at attach, before any game code runs, so the engine then fills in all three entries itself.
 *
 * This stage adds the device and nothing else: no binding record points at it, so the game cannot play differently.
 * [Debug] LogBindings shows the entry the engine built for it and the values it writes.
 *
 * Licence: MIT
 */
#include "RiotCore.h"
#include "RiotPad.h"
#include "RiotButtons.h"
#include "RiotSdl.h"
#include "RiotSystem.h"
#include "RiotInput.h"
#include <string.h>
#include <stdio.h>
#include <math.h>
#include <stdlib.h>

/* The pad's inputs, in the Xbox build's order (Docs/XboxInput.md section 2), so its layout tables fit as they are. */
enum {
    PadStart, PadBack, PadLeftUp, PadLeftDown, PadLeftLeft, PadLeftRight,
    PadRightUp, PadRightDown, PadRightLeft, PadRightRight,
    PadDpadUp, PadDpadDown, PadDpadLeft, PadDpadRight,
    PadNorth, PadWest, PadEast, PadSouth, PadLeftTrigger, PadRightTrigger,
    PadLeftStickButton, PadRightStickButton, PadLeftShoulder, PadRightShoulder,
    PadLeftStickAny, PadRightStickAny, PadDpadAny,
    /* Not a thing on the controller: how far short of running the move stick is asking to be, which is exactly
       what the engine's walk action wants. See the end of ReadPad. */
    PadWalkAmount,
    PadInputCount
};

/* SDL3's own numbering (buttons SOUTH 0 .. DPAD_RIGHT 14, axes LEFTX 0 .. RIGHT_TRIGGER 5). */
enum { SdlSouth, SdlEast, SdlWest, SdlNorth, SdlBack, SdlGuide, SdlStart,
       SdlLeftStick, SdlRightStick, SdlLeftShoulder, SdlRightShoulder,
       SdlDpadUp, SdlDpadDown, SdlDpadLeft, SdlDpadRight };
enum { SdlLeftX, SdlLeftY, SdlRightX, SdlRightY, SdlLeftTrigger, SdlRightTrigger };

/* Every reference the executable makes to the array. Two kinds, and telling them apart is what matters: a Field is
 * a place that names one field of the array (the operand becomes the new array plus that offset), while a Bound is
 * the address one loop stops at, which is its own starting field plus one entry for each device - so a Bound has to
 * grow by a whole entry when a device is added. Reading a bound as if it were a field is how the first attempt at
 * this hung the game: the loop at 0x40BC50, which gives every device its state, its input count and its buffers,
 * kept the old address as its stop and so ran for the keyboard alone, leaving the mouse without any of them. */
typedef struct { DWORD Site, Offset; } PadField;
typedef struct { DWORD Site, Start; } PadBound;

typedef struct {
    DWORD Array; int Entries; DWORD EntrySize;
    const PadField *Fields; const PadBound *Bounds;   /* both ended by a zero Site */
    DWORD BorrowedSlot13, BorrowedSlot14;
    DWORD RecordSize, TableSlot;   /* a binding record's size, and where the manager keeps the table it reads first */
    DWORD Allocate;                /* the game's own allocator, cdecl (flags, size); its memory is the game's to free.
                                      0 means RiotFix's own memory, which is right where nothing of the game ever frees
                                      the table (Ties That Bind: only the rfl frees, and only its own copy) */
} PadAddresses;

/* The Suffering. Each Site is the first byte of an operand inside an instruction. The list is the whole of what a
 * sweep of the executable's code finds: every four bytes that read as an address inside the array, each one checked
 * against the instruction it belongs to. RiotFix sweeps again after patching and backs the whole thing out if it
 * finds even one left, so a reference missed here cannot reach the game. */
static const PadField PihFields[] = {
    { 0x40C082, 0x00 }, { 0x40C1FC, 0x00 }, { 0x40C203, 0x00 }, { 0x40C236, 0x00 }, { 0x40C2BA, 0x00 },
    { 0x40C49D, 0x00 }, { 0x40C5BE, 0x00 }, { 0x40C634, 0x00 }, { 0x40C664, 0x00 }, { 0x40C69E, 0x00 },
    { 0x40C6A5, 0x00 }, { 0x40CCE7, 0x00 }, { 0x40D40A, 0x00 }, { 0x40E132, 0x00 }, { 0x40E237, 0x00 },
    { 0x40FA22, 0x00 }, { 0x40FA45, 0x00 },
    { 0x40BFB5, 0x04 }, { 0x40C60A, 0x04 }, { 0x40C62A, 0x04 }, { 0x40C65A, 0x04 }, { 0x40C9D7, 0x04 },
    { 0x40BC5F, 0x08 }, { 0x40D400, 0x0C }, { 0, 0 },
};
static const PadBound PihBounds[] = {
    { 0x40C09D, 0x00 }, { 0x40C2E1, 0x00 }, { 0x40FAD2, 0x00 },      /* loops that walk the entries themselves */
    { 0x40BFF6, 0x04 }, { 0x40CBC2, 0x04 },                          /* loops that walk the state field */
    { 0x40BD20, 0x08 },                                              /* the one that gives each device its buffers */
    { 0, 0 },
};

/* Ties That Bind: array 0x6156E8, two entries of 0x28 bytes, ending at 0x615738. Both lists are what Search Memory for
 * "?? 56 61 00" and "?? 57 61 00" finds in the executable, read value by value: 24 fields (17 at +0, 5 at +4, 1 at +8,
 * 1 at +0xC - the same split as The Suffering) and 6 bounds (3, 2 and 1). The hits that are not ours (0x6156D0, another
 * object; 0x615790 and 0x615794, render states) were left out. RiotFix checks every site before writing and sweeps the
 * code again afterwards, as in The Suffering. */
static const PadField TtbFields[] = {
    { 0x40D562, 0x00 }, { 0x40D6DC, 0x00 }, { 0x40D6E3, 0x00 }, { 0x40D716, 0x00 }, { 0x40D79A, 0x00 },
    { 0x40D97D, 0x00 }, { 0x40DA9E, 0x00 }, { 0x40DB14, 0x00 }, { 0x40DB44, 0x00 }, { 0x40DB7E, 0x00 },
    { 0x40DB85, 0x00 }, { 0x40DF57, 0x00 }, { 0x40E39A, 0x00 }, { 0x40EB42, 0x00 }, { 0x40EC3D, 0x00 },
    { 0x410B22, 0x00 }, { 0x410B45, 0x00 },
    { 0x40D495, 0x04 }, { 0x40DAEA, 0x04 }, { 0x40DB0A, 0x04 }, { 0x40DB3A, 0x04 }, { 0x40DC31, 0x04 },
    { 0x40D13F, 0x08 }, { 0x40E390, 0x0C }, { 0, 0 },
};
static const PadBound TtbBounds[] = {
    { 0x40D57D, 0x00 }, { 0x40D7C1, 0x00 }, { 0x410BBF, 0x00 },
    { 0x40D4D6, 0x04 }, { 0x40DE58, 0x04 },
    { 0x40D200, 0x08 },
    { 0, 0 },
};

/* The device classes of Ties That Bind (vtables read in Ghidra): the keyboard at 0x5E72B0 and the mouse at 0x5E78A0.
 * Slots 5, 6, 9, 10, 11, 12, 14, 17, 18 and 19 hold the same function in both, so they are the base class's: 14 is
 * 0x40F8E0. Slot 13 is where they differ, as in The Suffering, and the keyboard's is 0x411280, which has to be the
 * do-nothing "ret 4" (checked against the bytes before it is used, in RiotPadApply).
 * The allocator is not needed here (Allocate 0): the rfl builds the table on its stack, copies it to the heap with its
 * own allocator and hands it to the manager (slot 0, 0x40D6A0), then frees ITS copy of the previous table; the manager
 * frees neither table (its destructor, 0x40E880, frees +0x34 and +0x08 only). A table of ours in the manager's slot is
 * therefore never freed by the game. The rumble list is the same as The Suffering's (+0x6C, length at +0x74). */
static const PadAddresses Addresses[GameCount] = {
    [GamePIH] = { 0x5B5418, 2, 0x28, PihFields, PihBounds, 0x40FCC0, 0x40E500, 0x14, 0x28, 0x4E4910 },
    [GameTTB] = { 0x6156E8, 2, 0x28, TtbFields, TtbBounds, 0x411280, 0x40F8E0, 0x18, 0x28, 0 },
};
static const PadAddresses *A;

typedef struct { const void **Vtable; } PadDevice;

static PadDevice Pad;
static const void *PadVtable[20];
static float PadValues[PadInputCount];
static unsigned short PadNames[PadInputCount][3];   /* rows of (0xE000 + input, string id, extra), as the keyboard's */
#define SpelledCodeBase 0xE200          /* a block of input codes no font draws: see the naming section */
static int NameButtons = 1;            /* [Controller] ButtonNames=off leaves the naming to the engine */
static unsigned short *ThisCall SlotNameRow(void *Self, int Input);   /* the naming section, below */
static char MovedArray[0x28 * 8];                   /* the array's new home, room to spare */
static float SdlNow[PadInputCount];   /* the pad as RiotFix reads it every frame, for the watch below */
static int SwapSticks, InvertMoveX, InvertMoveY, InvertLookX, InvertLookY;
static float PadDeadZone = 6000.0f / 32767.0f;
static int PadOn, Watching, Bindings = 1, BindGroups = 31, AnalogWalk = 1;

/* What the Xbox build multiplies a motor level by before it hands it to XInput (the float at its 0x2A7F80), instead
 * of the 65535 a full motor would be. See SlotRumble. */
#define XboxRumbleCeiling 45874.5f

/* ======================================================================== The values
 *
 * The Xbox's own shaping: each axis over 32767, an axis inside the dead zone zeroed, then the stick's length taken
 * and, past the dead zone, what is left of it stretched back over the whole range. Each stick then goes in as its
 * four halves, which is how the console's records read it. */
static void StickHalves(int AxisX, int AxisY, float *Out) {
    float X = (float)RiotSdlAxis(AxisX) / 32767.0f, Y = (float)RiotSdlAxis(AxisY) / 32767.0f;
    if (X > -PadDeadZone && X < PadDeadZone) X = 0.0f;
    if (Y > -PadDeadZone && Y < PadDeadZone) Y = 0.0f;
    float Length = __builtin_sqrtf(X * X + Y * Y);
    if (Length <= PadDeadZone || PadDeadZone >= 1.0f) { Out[0] = Out[1] = Out[2] = Out[3] = 0.0f; return; }
    const float Scale = (Length - PadDeadZone) / (1.0f - PadDeadZone) / Length;
    X *= Scale; Y *= Scale;
    if (X > 1.0f) X = 1.0f;
    if (X < -1.0f) X = -1.0f;
    if (Y > 1.0f) Y = 1.0f;
    if (Y < -1.0f) Y = -1.0f;
    Out[0] = Y < 0.0f ? -Y : 0.0f;    /* up */
    Out[1] = Y > 0.0f ?  Y : 0.0f;    /* down */
    Out[2] = X < 0.0f ? -X : 0.0f;    /* left */
    Out[3] = X > 0.0f ?  X : 0.0f;    /* right */
}

static float Largest(const float *From, int Count) {
    float Best = 0.0f;
    for (int Index = 0; Index < Count; Index++) if (From[Index] > Best) Best = From[Index];
    return Best;
}

static void ReadPad(float *Values) {
    static const unsigned char Buttons[][2] = {
        { PadStart, SdlStart }, { PadBack, SdlBack },
        { PadDpadUp, SdlDpadUp }, { PadDpadDown, SdlDpadDown },
        { PadDpadLeft, SdlDpadLeft }, { PadDpadRight, SdlDpadRight },
        { PadNorth, SdlNorth }, { PadWest, SdlWest }, { PadEast, SdlEast }, { PadSouth, SdlSouth },
        { PadLeftStickButton, SdlLeftStick }, { PadRightStickButton, SdlRightStick },
        { PadLeftShoulder, SdlLeftShoulder }, { PadRightShoulder, SdlRightShoulder },
    };
    if (!RiotSdlHasPad()) { memset(Values, 0, sizeof PadValues); return; }
    for (size_t Index = 0; Index < sizeof Buttons / sizeof *Buttons; Index++)
        Values[Buttons[Index][0]] = RiotSdlButton(Buttons[Index][1]) ? 1.0f : 0.0f;
    StickHalves(SdlLeftX, SdlLeftY, &Values[PadLeftUp]);
    StickHalves(SdlRightX, SdlRightY, &Values[PadRightUp]);
    Values[PadLeftTrigger] = (float)RiotSdlAxis(SdlLeftTrigger) / 32767.0f;
    Values[PadRightTrigger] = (float)RiotSdlAxis(SdlRightTrigger) / 32767.0f;
    Values[PadLeftStickAny] = Largest(&Values[PadLeftUp], 4);
    Values[PadRightStickAny] = Largest(&Values[PadRightUp], 4);
    Values[PadDpadAny] = Largest(&Values[PadDpadUp], 4);
    /* Walking by pushing the stick part way, which is how the console does it and what the keyboard does with
     * its walk key. The engine already has the machinery: the player's speed is 1 minus the value of the walk
     * action (Suffering.rfl+0x10045E13, 'fsubr 1.0'), and if that action is bound to nothing it falls back to a
     * default. So the pad hands it 1 minus how far the move stick is pushed, and the subtraction gives the push
     * back as the speed: all the way is 1 and runs, half way is 0.5 and walks.
     *
     * At rest it must report 0, not 1. The engine takes the largest value among an action's records, so a resting
     * stick reporting 1 would hold the speed at zero for the keyboard as well, and walking on foot would stop
     * working the moment a pad was plugged in. Zero at rest leaves the keyboard's own walk key deciding. */
    const float *const Move = SwapSticks ? &Values[PadRightUp] : &Values[PadLeftUp];
    const float Across = Move[2] + Move[3], Along = Move[0] + Move[1];   /* only one of each pair is ever set */
    float Push = sqrtf(Across * Across + Along * Along);
    if (Push > 1.0f) Push = 1.0f;
    Values[PadWalkAmount] = Push > 0.0f ? 1.0f - Push : 0.0f;
}

/* ======================================================================== The layouts
 *
 * A layout is a list of (action, input) pairs, which is what the console's own layout tables are: the five of them
 * in the Xbox executable have exactly this shape, with the actions renumbered (Docs/XboxInput.md section 6). The
 * names of the actions below are the PC build's own ids, read out of the bindings in force in play.
 *
 * An action appears more than once on purpose. Cross is Jump in play and Accept in a menu; the d-pad moves between
 * menu items, cycles the weapons and opens the inventory. The engine asks about whichever action its own state
 * calls for, so the same button does the right thing in each place, exactly as it does on the console. */
/* A row's Role says whether it is one of the stick directions that [Controller] SwapSticks and the inversions act
 * on: the menu rows use the left stick too, and a player who inverts the look does not mean to invert a menu. */
enum { RolePlain, RoleMove, RoleLook, RoleMenuExtra };
typedef struct { DWORD Action; unsigned char Input, Role; } PadBinding;

/* The layouts, as the two consoles lay them out. A layout is nine gameplay buttons and the way the sticks move the
 * player; everything else - the menus, the d-pad, the inventory - is the same in all of them, so it is written once
 * in CommonRows below and added to each.
 *
 * The five PS2 ones come from the game's own Controller Settings screens, and the five Xbox ones from the tables in
 * the Xbox executable (Docs/XboxInput.md section 3). They are not the same: the PS2 puts Use on cross and Attack on
 * R1, the Xbox puts Jump on A and Attack on the right trigger, so a layout of one console played on the other feels
 * like several buttons at once are wrong. The PS2 ones come first, and Double Stick is the default, because that is
 * the console The Suffering was played on. */
enum { NoInput = 0xFF };

typedef struct {
    const char *Name;
    unsigned char Attack, Jump, Throw, Reload, Use, Health, FirstPerson, Insanity, Flashlight;
    unsigned char StrafeLeft, StrafeRight;   /* set only where the triggers strafe and the left stick turns */
} PadLayout;

#define T PadLeftTrigger
#define U PadRightTrigger
static const PadLayout Layouts[] = {
    /* name                     attack  jump  throw reload  use  health  1st   insanity  flash   strafe l/r */
    { "doublestick",            PadRightShoulder, U, PadLeftShoulder, T, PadSouth, PadEast, PadWest, PadNorth,
      NoInput, NoInput, NoInput },
    { "doublestickflashlight",  PadRightShoulder, U, PadLeftShoulder, T, PadSouth, PadEast, PadWest, PadNorth,
      PadRightStickButton, NoInput, NoInput },
    { "throwjumpswap",          PadRightShoulder, PadLeftShoulder, U, PadWest, PadSouth, PadEast, T, PadNorth,
      NoInput, NoInput, NoInput },
    { "jumpontop",              PadRightShoulder, PadSouth, PadLeftShoulder, PadEast, PadWest, T, U, PadNorth,
      NoInput, NoInput, NoInput },
    { "singlestick",            PadWest, PadSouth, PadEast, PadRightStickButton, PadNorth, PadLeftStickButton,
      PadLeftShoulder, PadRightShoulder, NoInput, T, U },
    /* The Xbox build's own five, with its Black and White buttons on the shoulders of a modern pad. */
    { "xboxdoublestick",        U, PadSouth, T, PadEast, PadWest, PadLeftShoulder, PadRightShoulder, PadNorth,
      NoInput, NoInput, NoInput },
    { "xboxdoublestickflashlight", U, PadSouth, T, PadEast, PadWest, PadLeftShoulder, PadRightShoulder, PadNorth,
      PadRightStickButton, NoInput, NoInput },
    { "xboxthrowjumpswap",      U, T, PadWest, PadEast, PadSouth, PadLeftShoulder, PadRightShoulder, PadNorth,
      NoInput, NoInput, NoInput },
    { "xboxjumpontop",          U, PadRightShoulder, T, PadLeftShoulder, PadSouth, PadEast, PadWest, PadNorth,
      NoInput, NoInput, NoInput },
    { "xboxsinglestick",        PadWest, PadSouth, PadEast, PadRightStickButton, PadNorth, PadLeftStickButton,
      PadRightShoulder, PadLeftShoulder, NoInput, T, U },
};
#undef T
#undef U

/* The rows every layout has: the menus, the d-pad and the inventory. */
static const PadBinding CommonRows[] = {
    { 0x3EA, PadStart, RolePlain },           /* pause */
    { 0x3FF, PadBack, RolePlain },            /* map */
    { 0x402, PadSouth, RolePlain },           /* a menu's accept: the keyboard reaches it with Space and Enter */
    { 0x403, PadNorth, RolePlain },           /* a menu's cancel: the keyboard reaches it with Escape */
    /* Going into a menu item is an action of its own, which the keyboard reaches with Enter and the console with
     * its accept button and Start (both of them, in the Xbox table). Without it the pad could move through a menu
     * and not open anything.
     * These four are the ones 0.3.8 added, and they are the only difference between the last build that played a
     * whole level and the ones that crash in the engine's screen walk (the test switch MenuExtras that told the two
     * causes apart was taken out in 0.6.52c: the rows are always installed). */
    { 0x3FC, PadSouth, RoleMenuExtra }, { 0x3FC, PadStart, RoleMenuExtra },
    /* The right stick scrolls a long list, where the mouse would use its wheel. */
    { 0x3F2, PadRightUp, RoleMenuExtra }, { 0x3F3, PadRightDown, RoleMenuExtra },
    /* The map screen's list of maps: the d-pad steps it. 0x3F0 and 0x3F1 are what the list's handler (Suffering.rfl
     * 0x240A0, the +0x14 method of a child of the top screen) answers to: 0x3F0 moves the index down by one when it
     * is above 0, 0x3F1 up by one when it is below the last. That this is the map list, and that 0x3F0 is "previous",
     * is a deduction from that code, not tried in play. */
    { 0x3F0, PadDpadUp, RoleMenuExtra }, { 0x3F1, PadDpadDown, RoleMenuExtra },
    { 0x3EC, PadDpadUp, RolePlain }, { 0x3ED, PadDpadDown, RolePlain },       /* moving between menu items */
    { 0x3EE, PadDpadLeft, RolePlain }, { 0x3EF, PadDpadRight, RolePlain },
    { 0x3EC, PadLeftUp, RolePlain }, { 0x3ED, PadLeftDown, RolePlain },       /* the left stick moves there too */
    { 0x3EE, PadLeftLeft, RolePlain }, { 0x3EF, PadLeftRight, RolePlain },
    { 0x43F, PadDpadLeft, RolePlain }, { 0x440, PadDpadRight, RolePlain },    /* the weapon in hand */
    { 0x441, PadDpadUp, RolePlain }, { 0x442, PadDpadDown, RolePlain },       /* the thrown weapon */
    { 0x42E, PadDpadAny, RolePlain },         /* the inventory */
    /* Moving inside the weapon screen: the keyboard's arrows ask for 0x420 (Up), 0x421 (Down), 0x422 (Left) and 0x423
     * (Right), measured with [Debug] LogActions in 0.6.52g (counted by the screen function at Suffering.rfl 0x5AB82 to
     * 0x5AC04, one question each, one count per press). The pad had no row for them, so only the d-pad's 0x43F to 0x442
     * (the weapon and the thrown weapon cycling) reached the game, and the vertical move never did. */
    { 0x420, PadDpadUp, RolePlain }, { 0x421, PadDpadDown, RolePlain },
    { 0x422, PadDpadLeft, RolePlain }, { 0x423, PadDpadRight, RolePlain },
    { 0, 0, 0 },
};

static PadBinding BuiltRows[64];
static const PadBinding *PadRows = BuiltRows;
static const PadLayout *PadMap = &Layouts[0];

/* Reads a list of action ids ("0x3F6,0x3F7,...") from [Controller] Key into Ids. Returns how many were read; an
 * empty value gives 0. A value that does not hold exactly Count ids is refused (0) and logged. */
static int ReadIdList(const char *Key, const char *Default, DWORD *Ids, int Count) {
    char Text[96];
    IniText("Controller", Key, Default, Text, sizeof Text);
    int Read = 0;
    for (const char *At = Text; *At && Read < Count;) {
        char *Stop;
        const long Id = strtol(At, &Stop, 0);
        if (Stop == At) break;
        Ids[Read++] = (DWORD)Id;
        At = *Stop == ',' ? Stop + 1 : Stop;
    }
    if (Read && Read != Count) { Log("Controller: %s needs %d ids, so it is left unbound", Key, Count); return 0; }
    return Read;
}

/* [Controller] BindGroups, a bisecting switch: bit 0 walking, bit 1 the camera, bit 2 the action buttons, bit 3
 * everything the layouts share - the menu, the pause, the map, the d-pad. 15 is all of them, which is what the
 * port installs normally. It exists because a crash was traced as far as "something that is bound", and the way
 * to the rest is to leave out one group at a time rather than to reason about which row looks suspect. */
static void BuildRows(void) {
    const PadLayout *L = PadMap;
    int Out = 0;
    const int Walk = (BindGroups & 1) != 0, Camera = (BindGroups & 2) != 0;
    const int Fight = (BindGroups & 4) != 0, Shared = (BindGroups & 8) != 0;
    const int Sideways = (BindGroups & 16) != 0;   /* strafing and turning, split off from walking */
    const struct { DWORD Action; unsigned char Input; } Buttons[] = {
        { 0x428, L->Attack }, { 0x42A, L->Jump }, { 0x429, L->Throw }, { 0x425, L->Reload }, { 0x42B, L->Use },
        { 0x430, L->Health }, { 0x42C, L->FirstPerson }, { 0x42D, L->Insanity }, { 0x426, L->Flashlight },
    };
    /* Walking and turning. With the triggers on the strafe, the left stick turns instead, which is what the single
     * stick layouts are. */
    const int Turning = L->StrafeLeft != NoInput;
    if (Walk) {
    /* Walking by how far the stick is pushed. The engine's speed is 1 minus this action's value, and it only
       asks when the action is bound at all, so this row is what turns the whole thing on. */
    if (AnalogWalk) BuiltRows[Out++] = (PadBinding){ 0x411, PadWalkAmount, RolePlain };
    BuiltRows[Out++] = (PadBinding){ 0x409, PadLeftUp, RoleMove };
    BuiltRows[Out++] = (PadBinding){ 0x40A, PadLeftDown, RoleMove };
    if (!Sideways) { /* nothing sideways */ }
    else if (Turning) {
        BuiltRows[Out++] = (PadBinding){ 0x40B, PadLeftLeft, RoleMove };
        BuiltRows[Out++] = (PadBinding){ 0x40C, PadLeftRight, RoleMove };
        BuiltRows[Out++] = (PadBinding){ 0x40F, L->StrafeLeft, RolePlain };
        BuiltRows[Out++] = (PadBinding){ 0x410, L->StrafeRight, RolePlain };
    } else {
        BuiltRows[Out++] = (PadBinding){ 0x40F, PadLeftLeft, RoleMove };
        BuiltRows[Out++] = (PadBinding){ 0x410, PadLeftRight, RoleMove };
    }
    }
    if (Camera) {
    BuiltRows[Out++] = (PadBinding){ 0x41C, PadRightUp, RoleLook };
    BuiltRows[Out++] = (PadBinding){ 0x41D, PadRightDown, RoleLook };
    BuiltRows[Out++] = (PadBinding){ 0x40B, PadRightLeft, RoleLook };
    BuiltRows[Out++] = (PadBinding){ 0x40C, PadRightRight, RoleLook };
    }
    if (Fight) for (size_t Index = 0; Index < sizeof Buttons / sizeof *Buttons; Index++)
        if (Buttons[Index].Input != NoInput)
            BuiltRows[Out++] = (PadBinding){ Buttons[Index].Action, Buttons[Index].Input, RolePlain };
    if (Shared) for (const PadBinding *Row = CommonRows; Row->Action; Row++) {
        BuiltRows[Out++] = *Row;
    }
    /* The position of the view on the map screen. Its update (Suffering.rfl 0x26800) reads two pairs of analog actions
     * besides the zoom, 0x3F6/0x3F7 and 0x3F8/0x3F9 (mode 1, the same set as the zoom), and moves the picture by
     * them. That they are the four directions, and which pair is vertical, is a deduction; [Controller] MapPan (up,
     * down, left, right; empty = off) corrects the order without a new build. */
    if (Shared) {
        DWORD PanIds[4];
        if (ReadIdList("MapPan", "0x3F6,0x3F7,0x3F8,0x3F9", PanIds, 4) == 4) {
            BuiltRows[Out++] = (PadBinding){ PanIds[0], PadLeftUp, RolePlain };
            BuiltRows[Out++] = (PadBinding){ PanIds[1], PadLeftDown, RolePlain };
            BuiltRows[Out++] = (PadBinding){ PanIds[2], PadLeftLeft, RolePlain };
            BuiltRows[Out++] = (PadBinding){ PanIds[3], PadLeftRight, RolePlain };
        }
    }
    BuiltRows[Out].Action = 0;
}

/* ======================================================================== Ties That Bind's rows
 *
 * The ids are this game's own, read off its Keyboard controls screen and the default bindings the engine lists
 * (Docs/PadPort.md section 8), not the ones of The Suffering. What each row rests on:
 *   proven by an in-game LogActions test: 0x3F7 forward, 0x3F8 back, 0x3FE strafe left, 0x3FF strafe right (W S A D),
 *       0x400 RunWalk, 0x3FB crouch (C), 0x420 Space and Enter in a menu, 0x422 the left mouse button;
 *   matched by key against the controls screen, not tested in play: Use 0x3EC, Reload 0x3F5, Flashlight 0x3F6,
 *       Insanity 0x3EE, RangeAttack 0x3EA, NextThrown 0x3F4, NextWeapon 0x3F3, Map 0x41D, and the arrow-key menu ids
 *       0x40A to 0x40D;
 *   deduced: Jump 0x3EB (mouse button 2, with the mouse buttons numbered 5 + N, which two measured points support),
 *       0x421 as the pause and back action (it follows Escape), Attack 0x3E9 (three actions are bound to the left
 *       mouse button and 0x3E9 is the first of the ids; [Controller] TtbAttack changes it, 0 leaves it unbound);
 *   the camera: the rfl binds the mouse's four axes to 0x3F9, 0x3FA, 0x401 and 0x402 and the engine lists 0x423 to
 *       0x426 for them too. [Controller] TtbLook takes four ids (up, down, left, right); the default, proven in play
 *       (0.6.31q, the order 0x3F9,0x3FA,0x401,0x402 was refuted in 0.6.31d), is 0x401,0x402,0x3F9,0x3FA. An empty
 *       value leaves the camera alone. */
static int TtbAttack = 0x3E9, TtbLookCount;
static DWORD TtbLook[4];

static int IniNumber(const char *Key, int Default) {
    char Text[32];
    return IniFind("Controller", 'i', Key, Text, sizeof Text) ? (int)strtol(Text, NULL, 0) : Default;   /* whole numbers, decimal or 0x hexadecimal */
}

/* Ties That Bind's own layouts: the five of each console, read off the Controller Settings screens (Docs/PadPort.md
 * section 8). They are not The Suffering's: there are actions that game does not have (Secondary Attack, Cycle Thrown,
 * Crouch as a button of its own) and the buttons that hold them differ. On the Xbox the two small buttons (Black and
 * White) are put on the shoulders of a modern pad, the upper one on the right shoulder; the screens do not say which
 * is which, so that is a deduction. */
typedef struct {
    const char *Name;
    unsigned char Attack, Throw, Jump, Crouch, Use, Secondary, CycleWeapon, CycleThrown, Insanity, Reload, FirstPerson,
                  Flashlight, StrafeLeft, StrafeRight;
    unsigned char SticksSwapped;   /* Left Handed: the left stick turns and the right one moves */
} TtbLayout;

#define LT PadLeftTrigger
#define RT PadRightTrigger
#define LB PadLeftShoulder
#define RB PadRightShoulder
#define L3 PadLeftStickButton
#define R3 PadRightStickButton
#define NO NoInput
static const TtbLayout TtbLayouts[] = {
    /* name              attack throw jump  crouch use       second.   weapon    thrown     insanity  reload       1st        flash strafe  swapped */
    { "ps2doublestick",  RT, LT, RB, LB, PadSouth, PadEast, PadWest, PadDpadRight, PadNorth, PadDpadDown, PadDpadUp, R3, NO, NO, 0 },
    { "ps2roll",         RT, LT, RB, LB, PadSouth, PadEast, PadWest, PadDpadRight, PadNorth, PadDpadDown, PadDpadUp, R3, NO, NO, 0 },
    { "ps2proximity",    RT, LT, PadSouth, PadEast, PadWest, PadNorth, RB, LB, PadDpadRight, PadDpadDown, PadDpadUp, R3, NO, NO, 0 },
    { "ps2lefthanded",   LT, RT, LB, RB, PadDpadDown, PadDpadLeft, PadDpadRight, PadWest, PadDpadUp, PadSouth, PadNorth, L3, NO, NO, 1 },
    { "ps2singlestick",  RT, LT, PadWest, L3, PadSouth, PadNorth, PadDpadRight, PadDpadLeft, PadDpadDown, PadEast, PadDpadUp, R3, LB, RB, 0 },
    { "xboxdoublestick", RT, LT, PadSouth, L3, PadWest, PadEast, PadNorth, RB, LB, PadDpadDown, PadDpadUp, R3, NO, NO, 0 },
    { "xboxroll",        RT, LT, PadSouth, L3, PadWest, PadEast, PadNorth, PadDpadLeft, LB, PadDpadDown, PadDpadUp, R3, NO, NO, 0 },
    { "xboxproximity",   RT, LT, PadSouth, PadWest, PadEast, PadNorth, LB, RB, PadDpadDown, L3, PadDpadUp, R3, NO, NO, 0 },
    { "xboxlefthanded",  LT, RT, PadDpadDown, R3, PadDpadRight, PadDpadLeft, PadDpadUp, LB, RB, PadSouth, PadNorth, L3, NO, NO, 1 },
    { "xboxsinglestick", PadSouth, RB, PadNorth, L3, PadWest, PadEast, PadDpadLeft, PadDpadRight, LB, PadDpadDown, PadDpadUp, R3, LT, RT, 0 },
};
#undef LT
#undef RT
#undef LB
#undef RB
#undef L3
#undef R3
#undef NO
static const TtbLayout *TtbMap = &TtbLayouts[0];

static void BuildRowsTtb(void) {
    const TtbLayout *L = TtbMap;
    int Out = 0;
    const int Walk = (BindGroups & 1) != 0, Camera = (BindGroups & 2) != 0;
    const int Fight = (BindGroups & 4) != 0, Shared = (BindGroups & 8) != 0;
    const int Sideways = (BindGroups & 16) != 0;
    TtbAttack = IniNumber("TtbAttack", 0x3E9);
    char Look[96];
    IniText("Controller", "TtbLook", "0x401,0x402,0x3F9,0x3FA", Look, sizeof Look);
    TtbLookCount = 0;
    for (const char *At = Look; *At && TtbLookCount < 4;) {
        char *End;
        const long Id = strtol(At, &End, 0);
        if (End == At) break;
        TtbLook[TtbLookCount++] = (DWORD)Id;
        At = *End == ',' ? End + 1 : End;
    }
    if (TtbLookCount && TtbLookCount != 4) { Log("Controller: TtbLook needs four ids (up, down, left, right), so the camera is left alone"); TtbLookCount = 0; }

    if (Walk) {
        BuiltRows[Out++] = (PadBinding){ 0x3F7, PadLeftUp, RoleMove };
        BuiltRows[Out++] = (PadBinding){ 0x3F8, PadLeftDown, RoleMove };
        /* Walking by how far the stick is pushed, as in The Suffering (see ReadPad: the engine's speed is 1 minus the
           walk action's value). The walk action is RunWalk, 0x400, which the key table binds to Left Shift (Docs/
           PadPort.md section 8) and which the engine asks in play (0.6.31o log: 0x400, mode 1). That the TTB's speed
           code subtracts it from 1.0 as the PIH's does is a deduction, not tried in play. [Controller] TtbWalk names
           another id; 0 leaves the stick always running. */
        const DWORD WalkAction = (DWORD)IniNumber("TtbWalk", 0x400);
        if (AnalogWalk && WalkAction) BuiltRows[Out++] = (PadBinding){ WalkAction, PadWalkAmount, RolePlain };
    }
    if (Sideways) {
        if (L->StrafeLeft != NoInput) {   /* the layouts where the left stick turns have their triggers strafe */
            BuiltRows[Out++] = (PadBinding){ 0x3FE, L->StrafeLeft, RolePlain };
            BuiltRows[Out++] = (PadBinding){ 0x3FF, L->StrafeRight, RolePlain };
        } else {
            BuiltRows[Out++] = (PadBinding){ 0x3FE, PadLeftLeft, RoleMove };
            BuiltRows[Out++] = (PadBinding){ 0x3FF, PadLeftRight, RoleMove };
        }
    }
    if (Camera && TtbLookCount) {
        BuiltRows[Out++] = (PadBinding){ TtbLook[0], PadRightUp, RoleLook };
        BuiltRows[Out++] = (PadBinding){ TtbLook[1], PadRightDown, RoleLook };
        BuiltRows[Out++] = (PadBinding){ TtbLook[2], PadRightLeft, RoleLook };
        BuiltRows[Out++] = (PadBinding){ TtbLook[3], PadRightRight, RoleLook };
        /* Single Stick: the left stick turns as well as walks. */
        if (Sideways && L->StrafeLeft != NoInput) {
            BuiltRows[Out++] = (PadBinding){ TtbLook[2], PadLeftLeft, RoleMove };
            BuiltRows[Out++] = (PadBinding){ TtbLook[3], PadLeftRight, RoleMove };
        }
    }
    if (Fight) {
        /* Secondary Attack 0x44A is the less sure of the ids (Docs/PadPort.md section 8). First Person is 0x3ED: the
           binding table has the left Control key (code 0x1D) on it and in play that key switches the view
           (0.6.31g log); [Controller] TtbFirstPerson changes it, 0 leaves it unbound. Pickup Weapon 0x44F, which the
           console puts on the Cycle Weapon button as well (the game's own layout screens call it "Cycle Weapon/Pickup"),
           is 0x44F, the key table's Z, which the engine asks in play (0.6.31o log, mode 0); [Controller] TtbPickup
           changes it, 0 leaves it unbound. */
        const struct { DWORD Action; unsigned char Input; } Buttons[] = {
            { (DWORD)TtbAttack, L->Attack }, { 0x3EB, L->Jump }, { 0x3EA, L->Throw }, { 0x3F5, L->Reload },
            { 0x3EC, L->Use }, { 0x3EE, L->Insanity }, { 0x3F6, L->Flashlight }, { 0x3FB, L->Crouch },
            { 0x44A, L->Secondary }, { 0x3F3, L->CycleWeapon }, { 0x3F4, L->CycleThrown },
            { (DWORD)IniNumber("TtbPickup", 0x44F), L->CycleWeapon }, { (DWORD)IniNumber("TtbFirstPerson", 0x3ED), L->FirstPerson },
        };
        for (size_t Index = 0; Index < sizeof Buttons / sizeof *Buttons; Index++)
            if (Buttons[Index].Action && Buttons[Index].Input != NoInput)
                BuiltRows[Out++] = (PadBinding){ Buttons[Index].Action, Buttons[Index].Input, RolePlain };
    }
    if (Shared) {
        static const PadBinding Common[] = {
            { 0x420, PadSouth, RolePlain },       /* a menu's accept: Space and Enter */
            { 0x421, PadStart, RolePlain },       /* pause and back: Escape */
            /* The menu's cancel. In a menu set the keyboard's Escape asks for 0x421 (0.6.31d log, line 389), and in play
               Escape did not ask for it, so the console's cancel button can be bound to it; Triangle is Insanity in
               play, which is a different action, and the play test says whether it also pauses. */
            { 0x421, PadNorth, RolePlain },
            { 0x41D, PadBack, RolePlain },        /* the map */
            /* The archive's screens: the keyboard's Numpad 4 asks for 0x44C and Numpad 6 for 0x44B (0.6.31e log, in a
               screen set, mode 0), which is "Previous Screen" and "Next Screen" on the controls page. Neither was asked
               in play, where the shoulders are other actions. */
            { 0x44C, PadLeftShoulder, RolePlain }, { 0x44B, PadRightShoulder, RolePlain },
            { 0x40A, PadDpadUp, RolePlain }, { 0x40B, PadDpadDown, RolePlain },     /* the arrow keys in a menu */
            { 0x40C, PadDpadLeft, RolePlain }, { 0x40D, PadDpadRight, RolePlain },
            { 0x40A, PadLeftUp, RolePlain }, { 0x40B, PadLeftDown, RolePlain },     /* the left stick moves there too */
            { 0x40C, PadLeftLeft, RolePlain }, { 0x40D, PadLeftRight, RolePlain },
            /* The main menu's list moves with 0x40E and 0x40F: in a LogActions session the keyboard's Up and Down asked
               for exactly those two, not for 0x40A and 0x40B, which the same two keys are bound to as well. */
            { 0x40E, PadDpadUp, RolePlain }, { 0x40F, PadDpadDown, RolePlain },
            { 0x40E, PadLeftUp, RolePlain }, { 0x40F, PadLeftDown, RolePlain },
            { 0x41A, PadSouth, RolePlain },       /* Enter's other action */
            { 0x408, PadStart, RolePlain },       /* Escape's other action */
            { 0, 0, 0 },
        };
        for (const PadBinding *Row = Common; Row->Action; Row++) BuiltRows[Out++] = *Row;
        /* The zoom of the archive and document screens is the mouse wheel: device 1 codes 4 and 5, which the table
           has on 0x410 and 0x411 (the 0.6.31g log: wheel readings of 4.7 and 8.8 arrive on those two, in a screen
           set). The right stick up and down take their place. Which of the two ids is the wheel's "up" is not
           measured: code 4 first is a deduction, so [Controller] TtbZoom (up, down; empty = off) can swap them. */
        /* The map's position on the archive screen. The screen asks for four more analog actions beside the zoom, 0x414
           to 0x417 (0.6.31h log, same set, same moment, mode 1), and the keyboard's table has no record for any of
           them: the console's stick moved the map, and the PC left it unbound. That they are the map's four directions
           is a deduction, and so is their order; [Controller] TtbPan (up, down, left, right; empty = off) corrects
           either one without a new build. */
        {
            char Pan[64];
            IniText("Controller", "TtbPan", "0x414,0x415,0x416,0x417", Pan, sizeof Pan);
            DWORD PanIds[4];
            int PanCount = 0;
            for (const char *At = Pan; *At && PanCount < 4;) {
                char *Stop;
                const long Id = strtol(At, &Stop, 0);
                if (Stop == At) break;
                PanIds[PanCount++] = (DWORD)Id;
                At = *Stop == ',' ? Stop + 1 : Stop;
            }
            if (PanCount == 4) {
                BuiltRows[Out++] = (PadBinding){ PanIds[0], PadLeftUp, RolePlain };
                BuiltRows[Out++] = (PadBinding){ PanIds[1], PadLeftDown, RolePlain };
                BuiltRows[Out++] = (PadBinding){ PanIds[2], PadLeftLeft, RolePlain };
                BuiltRows[Out++] = (PadBinding){ PanIds[3], PadLeftRight, RolePlain };
            }
        }
        char Zoom[48];
        IniText("Controller", "TtbZoom", "0x410,0x411", Zoom, sizeof Zoom);
        char *End;
        const long ZoomUp = strtol(Zoom, &End, 0);
        if (End != Zoom && *End == ',') {
            const long ZoomDown = strtol(End + 1, NULL, 0);
            BuiltRows[Out++] = (PadBinding){ (DWORD)ZoomUp, PadRightUp, RolePlain };
            BuiltRows[Out++] = (PadBinding){ (DWORD)ZoomDown, PadRightDown, RolePlain };
        }
    }
    BuiltRows[Out].Action = 0;
    Log("Controller: Ties That Bind layout \"%s\", rows: %d, attack is %#x, camera %s", L->Name, Out, TtbAttack,
        TtbLookCount ? "bound ([Controller] TtbLook)" : "left alone (TtbLook is empty)");
}

/* ======================================================================== The 20 slots */
static void *ThisCall SlotDestroy(void *Self, int Flags) { (void)Flags; return Self; }
/* The engine keeps a state per device and only polls a device whose state is 2. The state is whatever slots 1 and 6
 * return, so both have to answer 2, not merely "yes":
 *
 *   state 0: it calls slot 5 (is it open); anything but zero moves the device to state 1
 *   state 1: it calls slot 6 (open it) and makes the ANSWER the new state, so an answer of 1 leaves it at state 1
 *            and it is asked again the next frame, for ever
 *   state 2: it polls the device (slot 7) twice a frame
 *
 * The first build of this answered 1 from slot 6. The pad started at state 2, because slot 1 answers 2, and worked
 * in the menus; then loading a level put the devices back to state 0, the pad climbed to state 1 and stayed there,
 * and from that moment the engine never read it again - the pad was dead in play and nowhere else. */
static int ThisCall SlotStart(void *Self) { (void)Self; return 2; }   /* 2 = ready, the answer the keyboard gives */
static int ThisCall SlotInputs(void *Self) { (void)Self; return PadInputCount; }
static int ThisCall SlotBindable(void *Self) { (void)Self; return PadInputCount; }
static void ThisCall SlotClose(void *Self) { (void)Self; }
static int ThisCall SlotIsOpen(void *Self) { (void)Self; return 1; }
static int ThisCall SlotOpen(void *Self) { (void)Self; return 2; }   /* 2 = ready, and nothing less will do */
static volatile DWORD PollCount;   /* how often the engine asks the pad for its values */
static int ThisCall SlotPoll(void *Self, float Seconds, int Reset) {
    (void)Self; (void)Seconds; (void)Reset;
    PollCount++;
    ReadPad(PadValues);
    return 2;
}
static float *ThisCall SlotValues(void *Self) { (void)Self; return PadValues; }
static int ThisCall SlotYes(void *Self) { (void)Self; return 1; }
static const void *ThisCall SlotNameRows(void *Self) { (void)Self; return PadNames; }
static void ThisCall SlotNothing(void *Self, int Argument) { (void)Self; (void)Argument; }
static float ThisCall SlotOne(void *Self) { (void)Self; return 1.0f; }
static float ThisCall SlotRumbleFloor(void *Self) { (void)Self; return 0.05f; }
/* Rumble. The engine's mixer (0x40F7D0) works out the two motor levels for the frame, zeroes either one that falls
 * below the floor slot 18 gives out, copies them into an array of its own and hands that array to this slot on every
 * device in the array (0x40FAC1). What arrives is one of the engine's growable arrays, passed whole on the stack:
 * {the floats, how many fit, how many there are} - which is why the slot clears 12 bytes on return. The three
 * parameters below are those three words; taking them one by one keeps the layout in plain sight and off the
 * compiler's judgement about passing a struct by value.
 *
 * The two levels are the Xbox's own, in its own order: measured in that build's rumble slot (0x1B0F00), level 0 goes
 * to XINPUT_FEEDBACK's left motor and level 1 to its right, which are SDL's low and high frequency ones. That build
 * also scales both by 45874.5 rather than by 65535, holding its motors to seven tenths of what they can do; this is
 * the console's own ceiling, so RiotFix keeps it. */
static volatile DWORD RumbleCount;         /* how often the mixer reaches us, and the loudest it has asked for */
static volatile float RumbleLow, RumbleHigh;
static void ThisCall SlotRumble(void *Self, const float *Levels, int Capacity, int Count) {
    (void)Self; (void)Capacity;
    if (!Levels || Count < 2) return;
    RumbleCount++;
    float Low = Levels[0], High = Levels[1];
    if (Low > RumbleLow) RumbleLow = Low;
    if (High > RumbleHigh) RumbleHigh = High;
    if (!(Low > 0.0f)) Low = 0.0f;                     /* also catches a NaN, which would cast to anything */
    if (!(High > 0.0f)) High = 0.0f;
    if (Low > 1.0f) Low = 1.0f;
    if (High > 1.0f) High = 1.0f;
    RiotSdlRumble((unsigned)(Low * XboxRumbleCeiling), (unsigned)(High * XboxRumbleCeiling));
}

/* The Xbox's thresholds: a button counts as pressed past a fifth, a trigger past 0.55, a stick half at any value. */
static float ThisCall SlotThreshold(void *Self, int Input) {
    (void)Self;
    if (Input == PadLeftTrigger || Input == PadRightTrigger) return 0.55f;
    if (Input >= PadLeftUp && Input <= PadRightRight) return 0.0f;
    if (Input >= PadLeftStickAny) return 0.0f;
    return 0.2f;
}

static void BuildVtable(void) {
    PadVtable[0] = (const void *)SlotDestroy;      PadVtable[10] = (const void *)SlotYes;
    PadVtable[1] = (const void *)SlotStart;        PadVtable[11] = (const void *)SlotYes;
    PadVtable[2] = (const void *)SlotInputs;       PadVtable[12] = (const void *)SlotYes;
    PadVtable[3] = (const void *)SlotBindable;     PadVtable[13] = (const void *)(size_t)A->BorrowedSlot13;
    PadVtable[4] = (const void *)SlotClose;        PadVtable[14] = NameButtons ? (const void *)SlotNameRow : (const void *)(size_t)A->BorrowedSlot14;
    PadVtable[5] = (const void *)SlotIsOpen;       PadVtable[15] = (const void *)SlotNameRows;
    PadVtable[6] = (const void *)SlotOpen;         PadVtable[16] = (const void *)SlotNothing;
    PadVtable[7] = (const void *)SlotPoll;         PadVtable[17] = (const void *)SlotOne;
    PadVtable[8] = (const void *)SlotValues;       PadVtable[18] = (const void *)SlotRumbleFloor;
    PadVtable[9] = (const void *)SlotThreshold;    PadVtable[19] = (const void *)SlotRumble;
    /* A name row is the code in the first word and then a 32-bit string id, not two words: the reader at 0x40C690
     * takes a dword from the row's second byte (`mov eax, [eax+2]`) and treats -1 as "this input has no name",
     * which is why the keyboard's own nameless row 0 carries 0xFFFF in both of its last words. Writing 0xFFFF in
     * the first of them alone leaves the id 0x0000FFFF - a number the game accepts, looks up in a string table
     * that has no such entry, and then calls a method on what it finds, which is how a pad-bound menu action
     * crashed the screen drawing. Both words, or neither. */
    /* Our inputs have no names, and the game's two devices name every one of theirs. That difference is not idle:
     * with -1 the reader above hands its caller a null string instead of a string, and only a screen that shows
     * the name of a bound input ever asks - which is why a crash can wait in one room and not another. Until the
     * console's own names are read out (stage 6 of Docs/PadPort.md), the ids below are real strings.
     *
     * The game resolves these names
     * correctly for its own devices - a hint reads "Use Mouse4, Enter or E to open lockers" - and the numbers
     * below are the ones it uses, measured in the running game rather than deduced from a file.
     *
     * How a name is found, all of it confirmed in memory: the row's 32-bit field is an index into an array the
     * string manager keeps at [manager + 8], reached as [[[0x5B5110]+0xA0]]; the lookup is that array's element,
     * nothing more (0x45E27F is "return base + Id*4"). The element is not the text - it is the string's own
     * composite id, (table << 16) | entry, which is exactly the number SurrealEd shows: the keyboard's row for
     * the left arrow holds 0xE2, the array's entry 0xE2 holds 0x000200A8, and 2_00a8 in the editor is
     * "Lft Arrow". Two days of trying to match the editor's numbering against the row's failed because they are
     * two different numbers with a table in between.
     *
     * The array already carries the controller's names, twice over - the console had two pads - and the block
     * below is the first copy. Four indices in the middle of it, 0x13 to 0x16, are empty, and they fall exactly
     * where the four face buttons belong: on the console those are drawn as icons rather than spelled, so there
     * is no text for them. They are left nameless here, as is the walk input, which is not a control at all. */
    static const unsigned short NameIds[PadInputCount] = {
        0x05,   /* Start                 "START button"              */
        0x06,   /* Back                  "SELECT button"             */
        0x07, 0x08, 0x09, 0x0A,   /* left stick   up, down, left, right   */
        0x0B, 0x0C, 0x0D, 0x0E,   /* right stick  up, down, left, right   */
        0x0F, 0x10, 0x11, 0x12,   /* d-pad        up, down, left, right   */
        0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF,   /* the four face buttons: icons on the console, no text here */
        0x18,   /* left trigger          "L2 button"                 */
        0x1B,   /* right trigger         "R2 button"                 */
        0x19,   /* left stick button     "L3 button"                 */
        0x1C,   /* right stick button    "R3 button"                 */
        0x17,   /* left shoulder         "L1 button"                 */
        0x1A,   /* right shoulder        "R1 button"                 */
        0x1D,   /* left stick, any way   "left analog stick"         */
        0x20,   /* right stick, any way  "right analog stick"        */
        0x23,   /* d-pad, any way        "directional button"        */
        0xFFFF  /* the walk amount is not a control and is never named */
    };
    for (int Input = 0; Input < PadInputCount; Input++) {
        unsigned Id = NameIds[Input];
        if (Id == 0xFFFF) Id = 0xFFFFFFFFu;
        PadNames[Input][0] = (unsigned short)((NameButtons ? SpelledCodeBase : 0xE000) + Input);
        PadNames[Input][1] = (unsigned short)(Id & 0xFFFF);
        PadNames[Input][2] = (unsigned short)(Id >> 16);
    }
    Pad.Vtable = PadVtable;
}

/* ======================================================================== Moving the array
 *
 * Nothing here is written unless every site holds what it is expected to hold, and nothing is left written unless
 * the executable's code is afterwards free of any address inside the old array. A reference left behind would mean
 * one loop still reading the old two entries while the rest read the new three, which is the kind of fault that
 * shows up as a hang rather than as a message, so it is checked rather than trusted. */
static DWORD Expected(DWORD Offset) { return A->Array + Offset; }
static DWORD ExpectedBound(DWORD Start) { return A->Array + Start + A->EntrySize * (DWORD)A->Entries; }

/* Any four bytes in the game's own code that still read as an address inside the old array. */
static int LeftoverReferences(DWORD *Where, int Room) {
    const char *Module = (const char *)GetModuleHandleA(NULL);
    const IMAGE_DOS_HEADER *Dos = (const IMAGE_DOS_HEADER *)Module;
    const IMAGE_NT_HEADERS *Headers = (const IMAGE_NT_HEADERS *)(Module + Dos->e_lfanew);
    const IMAGE_SECTION_HEADER *Section = IMAGE_FIRST_SECTION(Headers);
    const DWORD Low = A->Array, High = A->Array + A->EntrySize * (DWORD)(A->Entries + 1);
    int Found = 0;
    for (int Index = 0; Index < Headers->FileHeader.NumberOfSections; Index++, Section++) {
        if (!(Section->Characteristics & IMAGE_SCN_CNT_CODE)) continue;
        const unsigned char *At = (const unsigned char *)(Module + Section->VirtualAddress);
        for (DWORD Offset = 0; Offset + 4 <= Section->Misc.VirtualSize; Offset++) {
            DWORD Value;
            memcpy(&Value, At + Offset, sizeof Value);
            if (Value < Low || Value >= High) continue;
            if (Found < Room) Where[Found] = (DWORD)(size_t)(At + Offset);
            Found++;
        }
    }
    return Found;
}

static int MoveArray(void) {
    const size_t Size = (size_t)A->EntrySize * A->Entries;
    memcpy(MovedArray, (const void *)(size_t)A->Array, Size);
    memset(MovedArray + Size, 0, A->EntrySize);
    *(void **)(MovedArray + Size) = &Pad;
    const DWORD New = (DWORD)(size_t)MovedArray;

    /* Every site has to hold the address it is expected to hold before anything is written. */
    for (const PadField *Field = A->Fields; Field->Site; Field++)
        if (*(const DWORD *)(size_t)Field->Site != Expected(Field->Offset)) {
            Log("Controller: %#lx holds %#lx, not the expected %#lx, so the device array is left alone",
                Field->Site, *(const DWORD *)(size_t)Field->Site, Expected(Field->Offset));
            return 0;
        }
    for (const PadBound *Bound = A->Bounds; Bound->Site; Bound++)
        if (*(const DWORD *)(size_t)Bound->Site != ExpectedBound(Bound->Start)) {
            Log("Controller: %#lx holds %#lx, not the expected end %#lx, so the device array is left alone",
                Bound->Site, *(const DWORD *)(size_t)Bound->Site, ExpectedBound(Bound->Start));
            return 0;
        }

    int Written = 0;
    for (const PadField *Field = A->Fields; Field->Site; Field++) {
        const DWORD Value = New + Field->Offset;
        if (WriteCode(Field->Site, &Value, sizeof Value)) Written++;
    }
    for (const PadBound *Bound = A->Bounds; Bound->Site; Bound++) {
        const DWORD Value = New + Bound->Start + A->EntrySize * (DWORD)(A->Entries + 1);
        if (WriteCode(Bound->Site, &Value, sizeof Value)) Written++;
    }

    DWORD Left[8];
    const int Leftovers = LeftoverReferences(Left, 8);
    if (Leftovers) {
        for (int Index = 0; Index < Leftovers && Index < 8; Index++)
            Log("Controller: %#lx still points into the old device array", Left[Index]);
        for (const PadField *Field = A->Fields; Field->Site; Field++) {
            const DWORD Value = Expected(Field->Offset); WriteCode(Field->Site, &Value, sizeof Value);
        }
        for (const PadBound *Bound = A->Bounds; Bound->Site; Bound++) {
            const DWORD Value = ExpectedBound(Bound->Start); WriteCode(Bound->Site, &Value, sizeof Value);
        }
        Log("Controller: %d reference(s) to the old device array were left over, so it was put back as it was",
            Leftovers);
        return 0;
    }
    Log("Controller: the device array moved from %#lx to %p with room for %d devices: %d references, none left over",
        A->Array, (void *)MovedArray, A->Entries + 1, Written);
    return 1;
}

/* ======================================================================== Putting the pad in the bindings
 *
 * The manager reads two tables, the one at +0x28 first. Both are in use, so the pad's rows go into a copy of the
 * first with its own rows added, and the copy is installed in its place. Where a row goes matters: the engine finds
 * the first row of an action and then walks forward only while the rows keep that action, so a row added at the end
 * of the table would never be reached. Each pad row therefore goes right after the game's last row for the same
 * action, and an action the game binds to nothing at all gets a group of its own at the end.
 *
 * The table belongs to the game, which builds a new one whenever the bindings are loaded or changed, so this is
 * checked every frame: when the manager is reading a table that is not ours, ours is built again from it. That way
 * a player who edits the controls in the game's own menu keeps both their keys and the pad. */
/* The first five dwords of a record, which are the same in both games: Ties That Bind's records are six dwords, the
 * sixth (never written by the rfl, never copied by it) is left zero, so a table is walked by RecordSize and never by
 * the size of this struct. */
typedef struct { DWORD Action, Device, Code; float Low, High; } ControlRecord;
static ControlRecord *RecordAt(const void *Table, int Index) {
    return (ControlRecord *)((char *)Table + (size_t)Index * A->RecordSize);
}
static void *OwnAllocate(int Flags, size_t Size) { (void)Flags; return calloc(1, Size); }

typedef void *(__cdecl *AllocateType)(int, size_t);

/* The table is built in the game's own memory rather than in RiotFix's, because the game may well free the table it
 * finds at +0x28 when it builds a new one, and memory from the game's allocator is memory it may free. */
static ControlRecord *OurRecords;
static int OurRecordCount, FirstPadRow = -1;

/* The player's own [Controller] choices, applied where they belong: to the stick a role reads from, and to the pair
 * of halves within it. Everything else about a row is left alone. */

static unsigned char InputFor(const PadBinding *Row) {
    if (Row->Role == RolePlain) return Row->Input;
    int Half = Row->Input - (Row->Role == RoleMove ? PadLeftUp : PadRightUp);   /* 0 up, 1 down, 2 left, 3 right */
    const int InvertY = Row->Role == RoleMove ? InvertMoveY : InvertLookY;
    const int InvertX = Row->Role == RoleMove ? InvertMoveX : InvertLookX;
    if (Half < 2) { if (InvertY) Half ^= 1; } else if (InvertX) Half ^= 1;
    int Stick = Row->Role == RoleMove ? PadLeftUp : PadRightUp;
    if (SwapSticks) Stick = Stick == PadLeftUp ? PadRightUp : PadLeftUp;
    return (unsigned char)(Stick + Half);
}

static int RowsOfAction(DWORD Action, ControlRecord *Out, int Room) {
    int Added = 0;
    for (const PadBinding *Row = PadRows; Row->Action; Row++) {
        if (Row->Action != Action || Added >= Room) continue;
        ControlRecord *Record = RecordAt(Out, Added);
        Record->Action = Action;
        Record->Device = (DWORD)A->Entries;   /* the pad is the entry after the game's own devices */
        Record->Code = InputFor(Row);
        Record->Low = 0.0f;
        Record->High = 1.0f;
        Added++;
    }
    return Added;
}

static int TableHolds(const ControlRecord *Table, int Count, DWORD Action) {
    for (int Index = 0; Index < Count; Index++) if (RecordAt(Table, Index)->Action == Action) return 1;
    return 0;
}

/* Whether the table the manager is reading is the one we built. The address alone would not say so: if the game
 * freed ours and its allocator handed the same block back for a table of its own, the address would match while the
 * contents would not. So the pad row we know the position of is checked as well. */
static int TableIsOurs(const ControlRecord *Table) {
    return Table && Table == OurRecords && FirstPadRow >= 0 && FirstPadRow < OurRecordCount &&
           RecordAt(Table, FirstPadRow)->Device == (DWORD)A->Entries &&
           RecordAt(Table, OurRecordCount)->Action == 0xFFFFFFFF;
}

static void InstallRecords(void) {
    void *Manager = RiotInputManager();
    if (!Manager) return;
    const ControlRecord **Slot = (const ControlRecord **)((char *)Manager + A->TableSlot);
    const ControlRecord *Live = *Slot;
    if (!Live || TableIsOurs(Live)) return;   /* nothing to do while the manager is reading ours */

    int Count = 0;
    while (Count < 400 && RecordAt(Live, Count)->Action != 0xFFFFFFFF) Count++;
    int Ours = 0;
    for (const PadBinding *Row = PadRows; Row->Action; Row++) Ours++;
    const int Room = Count + Ours;
    const AllocateType Allocate = A->Allocate ? (AllocateType)(size_t)A->Allocate : OwnAllocate;
    ControlRecord *Built = (ControlRecord *)Allocate(0, (size_t)(Room + 1) * A->RecordSize);
    if (!Built) { Log("Controller: no memory for the bindings table, so the pad is bound to nothing"); return; }
    OurRecords = Built;
    FirstPadRow = -1;
    int Out = 0, GroupStart = 0;
    for (int Index = 0; Index < Count && Out < Room; Index++) {
        /* The rows of an action come in groups, and the engine reads the first group only. So the test is whether
         * this group is the action's first - which means looking at what comes before the group, not before the row:
         * the rows of this same group are of this same action, and counting them as an earlier mention is what left
         * every action with more than one key - move, attack, use, accept - without the pad. */
        if (Index == 0 || RecordAt(Live, Index)->Action != RecordAt(Live, Index - 1)->Action) GroupStart = Index;
        memcpy(RecordAt(Built, Out++), RecordAt(Live, Index), A->RecordSize);
        const int LastOfGroup = Index + 1 == Count || RecordAt(Live, Index + 1)->Action != RecordAt(Live, Index)->Action;
        if (LastOfGroup && !TableHolds(Live, GroupStart, RecordAt(Live, Index)->Action)) {
            const int Added = RowsOfAction(RecordAt(Live, Index)->Action, RecordAt(Built, Out), Room - Out);
            if (Added && FirstPadRow < 0) FirstPadRow = Out;
            Out += Added;
        }
    }
    for (const PadBinding *Row = PadRows; Row->Action && Out < Room; Row++)
        if (!TableHolds(Live, Count, Row->Action) && !TableHolds(Built, Out, Row->Action)) {
            const int Added = RowsOfAction(Row->Action, RecordAt(Built, Out), Room - Out);
            if (Added && FirstPadRow < 0) FirstPadRow = Out;
            Out += Added;
        }
    /* The game's own terminator is copied whole where its records are wider than ours: Ties That Bind ends its table
       with (-1, -1, 0, -1.0, 1.0), and the PIH path keeps writing the action alone, as it always did. */
    if (A->RecordSize != sizeof(ControlRecord)) memcpy(RecordAt(Built, Out), RecordAt(Live, Count), A->RecordSize);
    RecordAt(Built, Out)->Action = 0xFFFFFFFF;
    OurRecordCount = Out;
    *Slot = Built;

    /* Every row of the layout has to be in the table, and in the action's first group. A row that is not there is a
     * button that does nothing, which is quiet enough to be missed in play, so it is counted here instead. */
    static int Missing = 0;   /* kept across calls: this runs every frame, and 8 lines in all is the point */
    for (const PadBinding *Row = PadRows; Row->Action; Row++) {
        int Present = 0;
        for (int Index = 0; Index < Out; Index++)
            if (RecordAt(Built, Index)->Action == Row->Action && RecordAt(Built, Index)->Device == (DWORD)A->Entries &&
                RecordAt(Built, Index)->Code == InputFor(Row)) { Present = 1; break; }
        if (!Present && Missing++ < 8) Log("Controller: action %#lx did not get its row, so that button does nothing",
                                           Row->Action);
    }

    static int Told;
    if (!Told) {
        Told = 1;
        Log("Controller: the pad is bound with %d records beside the game's %d%s", Out - Count, Count,
            Missing ? ", but some rows did not get in (see above)" : ", all of the layout's rows in place");
    }
}

/* ================================================================ Ties That Bind's second table
 *
 * The manager reads two tables of records: +0x28, which the rfl rebuilds from the player's controls, and +0x2C, a
 * fixed one in the executable's data (0x6151C0, 53 records, actions 0x000 to 0x040) that holds the interface's own
 * actions - Enter is bound there to 0x019, 0x034 and 0x03F, Escape to 0x036 and 0x040. Measured in play (0.6.31c): the
 * keyboard's Enter selects in the main menu and the log shows only 0x420 changing, and the pad's Cross changes 0x420
 * in the same way and selects nothing; none of the 0x000 to 0x040 actions is ever asked about by the query LogActions
 * watches. The reading is that the menu reacts to those actions through another call, so the pad needs records
 * there too. It is a reading, not a measurement: the play test of this build is what settles it.
 *
 * What is added is a mirror of two keys and nothing else, so no action's meaning has to be known: every record of
 * Enter gets one for the pad's accept button after it, and every record of Escape one for Start, which is the pad's
 * pause and back. Triangle cannot be the console's cancel here, because Escape is the pause in play as well and
 * Triangle is Insanity there. The table is static, so nobody rebuilds it and one installation lasts. */
static const struct { DWORD Key; unsigned char Pad; } SecondMirror[] = {
    { 0x1C, PadSouth }, { 0x9C, PadSouth },   /* Enter and the numeric pad's Enter */
    { 0x01, PadStart },                       /* Escape */
};
static int TtbSecondTable = 1;   /* [Controller] TtbSecondTable */
static void *OurSecond;

static int MirroredPad(const ControlRecord *Record) {
    if (Record->Device != 0) return -1;
    for (size_t Index = 0; Index < sizeof SecondMirror / sizeof *SecondMirror; Index++)
        if (Record->Code == SecondMirror[Index].Key) return SecondMirror[Index].Pad;
    return -1;
}

static void InstallSecondTable(void) {
    void *Manager = RiotInputManager();
    if (!Manager) return;
    const void **Slot = (const void **)((char *)Manager + 0x2C);
    const void *Live = *Slot;
    static const void *Seen;
    if (!Live || Live == OurSecond || Live == Seen) return;
    Seen = Live;
    int Count = 0, Extra = 0;
    while (Count < 400 && RecordAt(Live, Count)->Action != 0xFFFFFFFF) {
        if (MirroredPad(RecordAt(Live, Count)) >= 0) Extra++;
        Count++;
    }
    if (!Extra) { Log("Controller: the second table (%d records) holds no record of the keys that are mirrored, so it is left alone", Count); return; }
    ControlRecord *Built = (ControlRecord *)OwnAllocate(0, (size_t)(Count + Extra + 1) * A->RecordSize);
    if (!Built) return;
    int Out = 0;
    for (int Index = 0; Index < Count; Index++) {
        memcpy(RecordAt(Built, Out++), RecordAt(Live, Index), A->RecordSize);
        const int Pad = MirroredPad(RecordAt(Live, Index));
        if (Pad < 0) continue;
        ControlRecord *Record = RecordAt(Built, Out++);
        Record->Action = RecordAt(Live, Index)->Action;
        Record->Device = (DWORD)A->Entries;
        Record->Code = (DWORD)Pad;
        Record->Low = 0.0f;
        Record->High = 1.0f;
    }
    memcpy(RecordAt(Built, Out), RecordAt(Live, Count), A->RecordSize);
    OurSecond = Built;
    *Slot = Built;
    Log("Controller: the second table (%d records) has %d record(s) of the pad beside the keyboard's (%s)", Count, Extra,
        CurrentGame == GamePIH ? "the arrows" : "Enter and Escape");
}

static void ReportWatch(void);

/* ================================================================ Letting the pad shake
 * The engine mixes rumble every frame in the input manager's slot 29 (SUFFERING.EXE+0x40F7D0), and for every
 * device in the array it asks whether that device is in a short list the manager keeps inline:
 *
 *     0040FA51  mov  edx, [ebx+0x74]   ; how long the list is
 *     0040FA5A  lea  ecx, [ebx+0x6c]   ; the list itself, two slots
 *     0040FA60  cmp  edi, [ecx]        ; is this device in it?
 *
 * The list holds device indices, is two slots long, and the manager's constructor (0x40DB60) sets both of them
 * to -1. Nothing in the PC build ever puts anything there - the one write to the length is that constructor -
 * which is why the PC version of the game has no rumble at all: the mixer runs, finds no device listed, and
 * never reaches a rumble slot. Measured, not assumed: with the pad in play the engine read it 240 times in two
 * seconds and asked for rumble not once.
 *
 * So the pad puts itself in the list. The engine clears the list back to -1 (0x40C140) when it resets, so this
 * is checked every frame rather than once, in the same place the records are. Nothing else is disturbed: the
 * slots were empty, and the mixer skips a slot of -1 on its own. */
static int RumbleWanted = 1, RumbleListed, RumbleSaid;

/* What a name row carries, read out of the executable's own tables.
 *
 * Four attempts at this were wrong before the useful part was separated out, and the failures are worth keeping
 * because each was a different trap. Asking the string manager at the main menu answered "????" for every id,
 * which is the game's not-found text: the tables are not loaded that early. Hooking the input manager's vtable
 * slot 14 caught nothing, because the hint expander asks the DEVICE's slot 14 (0x40E244 calls it on the device
 * at 0x5B5418 + index*0x28) - one slot number, two classes. Reading the answer as eight-bit text reported every
 * real string as one character, because the game's screen text is sixteen bit (the expander advances its output
 * two bytes a character at 0x40E2B2). And the object reached through [[[0x5B5110]+0xA0]] is not the string
 * manager: hooking its slot 2 returned pieces of Windows DLL names, so that chain belongs to something else.
 *
 * What is settled: the row is {a code, then a 32-bit id}, six bytes, and the device's slot 14 returns
 * "table + input*6" bounded by the input count (0x40E500). The id is not the number the editor shows for the
 * same text, and the step between them is still unknown - so this logs the ids as they are and leaves the
 * resolving to the game. */
static void KeepPadInRumbleList(void) {
    if (!RumbleWanted || !PadOn) return;
    unsigned char *const Manager = (unsigned char *)RiotInputManager();
    if (!Manager) return;
    int *const Slots = (int *)(Manager + 0x6C);
    int *const Length = (int *)(Manager + 0x74);
    if (!RumbleSaid) {
        RumbleSaid = 1;
        Log("Controller: the engine's rumble list holds %d slot(s), and they are %d and %d", *Length,
            Slots[0], Slots[1]);
    }
    if (*Length < 1 || *Length > 2) *Length = 1;      /* the class has room for two and no more */
    if (Slots[0] == (int)A->Entries) return;          /* already ours */
    if (Slots[0] == -1 || Slots[0] == (int)A->Entries) {
        Slots[0] = (int)A->Entries;
        if (!RumbleListed++) Log("Controller: the pad is listed with the engine's rumble mixer, which lists "
                                 "nothing of its own on the PC: ok");
    }
}

/* ================================================================ Naming the pad's buttons ([Controller] ButtonNames)
 *
 * The engine names an input from the game's own string table, and that table only ever held PlayStation 2
 * words - "L1 button", "directional button". RiotFix drives pads of every family, so the words have to come
 * from here. The path, read in the executable:
 *
 *   0x40E244  call [device + 0x38]                        slot 14, thiscall with the input's index: its row
 *   0x40E28A  call [manager + 0x8]                        the row's id becomes a string handle
 *   0x40E2DD  call 0x4845C0(handle, &length, 1)           how long that string is
 *   0x40E369  the engine allocates length * 2 bytes
 *   0x40E389  call 0x484500(handle, buffer, 1, length)    the string is copied into it
 *   0x40E399  the buffer is appended to the hint, then freed
 *
 * The last two are direct calls, so RedirectCall reaches them with no assembly, and the buffer is exactly as
 * long as the length we answered. Which input is being named comes from slot 14, which is ours now: it writes
 * the index down on its way out, a few dozen instructions before the string is asked for, and nothing runs in
 * between - the expander was measured single-threaded and never recursing.
 *
 * The row also carries the input's code, and the code is what the font is asked about before any name. So the
 * same table decides icon or word. An input whose code the console's own glyphs cover keeps 0xE000 + input and
 * is drawn; every other input, and every family we have no glyphs for, gets 0xE200 + input, which no font
 * holds, so it is spelled from the table below. A DualSense is no longer told to press a green A.
 *
 * An input that will be drawn leaves no note, so a keyboard key named later in the same hint cannot pick up a
 * stale one. */
typedef enum { FamilyGeneric, FamilyXbox, FamilyPlayStation, FamilyNintendo, FamilyCount } PadFamilyKind;
static const char *const FamilyWord[FamilyCount] = { "generic", "xbox", "playstation", "nintendo" };
static int ButtonFamily = FamilyGeneric, ButtonFamilyAsked = -1, ButtonFamilySettled;
static volatile LONG NamedInput = -1;
static unsigned char PadSpelled[PadInputCount];

/* In the order of the input enum. A null is an input that is never named. */
static const wchar_t *const ButtonNames[FamilyCount][PadInputCount] = {
    [FamilyGeneric] = {
        L"START", L"SELECT",
        L"left stick up", L"left stick down", L"left stick left", L"left stick right",
        L"right stick up", L"right stick down", L"right stick left", L"right stick right",
        L"D-pad up", L"D-pad down", L"D-pad left", L"D-pad right",
        L"north button", L"west button", L"east button", L"south button",
        L"left trigger", L"right trigger", L"left stick button", L"right stick button",
        L"left shoulder", L"right shoulder",
        L"left stick", L"right stick", L"D-pad", NULL,
    },
    [FamilyXbox] = {
        L"START", L"BACK",
        L"left thumbstick up", L"left thumbstick down", L"left thumbstick left", L"left thumbstick right",
        L"right thumbstick up", L"right thumbstick down", L"right thumbstick left", L"right thumbstick right",
        L"D-pad up", L"D-pad down", L"D-pad left", L"D-pad right",
        L"Y", L"X", L"B", L"A",
        L"left trigger", L"right trigger", L"left thumb", L"right thumb",
        L"LB", L"RB",
        L"left thumbstick", L"right thumbstick", L"D-pad", NULL,
    },
    [FamilyPlayStation] = {
        L"START", L"SELECT",
        L"left stick up", L"left stick down", L"left stick left", L"left stick right",
        L"right stick up", L"right stick down", L"right stick left", L"right stick right",
        L"directional button up", L"directional button down", L"directional button left",
        L"directional button right",
        L"Triangle", L"Square", L"Circle", L"Cross",
        L"L2", L"R2", L"L3", L"R3",
        L"L1", L"R1",
        L"left stick", L"right stick", L"directional button", NULL,
    },
    [FamilyNintendo] = {
        L"+", L"-",
        L"left stick up", L"left stick down", L"left stick left", L"left stick right",
        L"right stick up", L"right stick down", L"right stick left", L"right stick right",
        L"D-pad up", L"D-pad down", L"D-pad left", L"D-pad right",
        L"X", L"Y", L"A", L"B",
        L"ZL", L"ZR", L"left stick button", L"right stick button",
        L"L", L"R",
        L"left stick", L"right stick", L"D-pad", NULL,
    },
};

/* SDL names the face button at the bottom of the pad: A on an Xbox one, B on a Nintendo one, Cross on a
   PlayStation one. One reading of it is the whole family test. */
static PadFamilyKind FamilyFromPad(void) {
    switch (RiotSdlButtonLabel(SdlSouth)) {
        case 1:                      return FamilyXbox;         /* A */
        case 2:                      return FamilyNintendo;     /* B */
        case 5: case 6: case 7: case 8: return FamilyPlayStation;  /* Cross, Circle, Square, Triangle */
        default:                     return FamilyGeneric;
    }
}

/* Which inputs a font can draw as an icon: the ones RiotButtons holds artwork for, for this family. The family
   numbers above are RiotButtons.h's. Everything else is spelled, from the table above. */
static int InputIsDrawn(int Input) {
    return RiotButtonCode(ButtonFamily, Input) != 0;
}

static void GiveTheInputsTheirCodes(void) {
    for (int Input = 0; Input < PadInputCount; Input++) {
        const int Drawn = InputIsDrawn(Input);
        PadNames[Input][0] = (unsigned short)(Drawn ? RiotButtonCode(ButtonFamily, Input) : (unsigned)(SpelledCodeBase + Input));
        PadSpelled[Input] = (unsigned char)(!Drawn && ButtonNames[ButtonFamily][Input] != NULL);
    }
}

static void SettleTheButtonFamily(void) {
    if (!NameButtons || ButtonFamilySettled || !RiotSdlHasPad()) return;
    ButtonFamilySettled = 1;
    ButtonFamily = ButtonFamilyAsked >= 0 ? ButtonFamilyAsked : (int)FamilyFromPad();
    GiveTheInputsTheirCodes();
    int Drawn = 0;
    for (int Input = 0; Input < PadInputCount; Input++) Drawn += InputIsDrawn(Input);
    Log("Controller: the pad's buttons are named as \"%s\"%s; %d input(s) are drawn as icons, the rest are spelled",
        FamilyWord[ButtonFamily], ButtonFamilyAsked >= 0 ? " ([Controller] ButtonNames)" : ", which is what SDL says the pad is", Drawn);
}

static const wchar_t *NameBeingSpelled(void) {
    const LONG Input = NamedInput;
    if (Input < 0 || Input >= PadInputCount || !PadSpelled[Input]) return NULL;
    return ButtonNames[ButtonFamily][Input];
}

/* Both are methods of the object the call sites put in ecx, 0x5C9C98. Neither body reads ecx - which is what
   made them look like plain stdcall - but both carry it into 0x464000, whose first act is mov edi,ecx and whose
   second is to take a lock at [this+0x1C]. A hook that does not pass ecx through leaves that lock on a number,
   and the game dies inside the heap a few allocations later. */
typedef int (ThisCall *TextLengthFunctionType)(void *Self, void *Handle, unsigned short *Length, int One);
typedef int (ThisCall *TextCopyFunctionType)(void *Self, void *Handle, unsigned short *Buffer, int One, int Length);
static TextLengthFunctionType OriginalTextLength;
static TextCopyFunctionType OriginalTextCopy;

static int ThisCall WatchedTextLength(void *Self, void *Handle, unsigned short *Length, int One) {
    const wchar_t *const Ours = NameBeingSpelled();
    if (!Ours) return OriginalTextLength(Self, Handle, Length, One);
    size_t Count = 0;
    while (Ours[Count]) Count++;
    *Length = (unsigned short)(Count + 1);
    return 1;
}

static int ThisCall WatchedTextCopy(void *Self, void *Handle, unsigned short *Buffer, int One, int Length) {
    const wchar_t *const Ours = NameBeingSpelled();
    if (!Ours) return OriginalTextCopy(Self, Handle, Buffer, One, Length);
    int At = 0;
    while (Ours[At] && At + 1 < Length) { Buffer[At] = (unsigned short)Ours[At]; At++; }
    Buffer[At] = 0;
    NamedInput = -1;                 /* spent, so the next name is the game's unless our slot 14 says otherwise */
    return 1;
}

/* Our own slot 14, in place of the engine's generic one at 0x40E500: the same row, and a note of whose it is. */
static unsigned short *ThisCall SlotNameRow(void *Self, int Input) {
    (void)Self;
    if (Input < 0 || Input >= PadInputCount) return NULL;
    NamedInput = PadSpelled[Input] ? Input : -1;
    return PadNames[Input];
}

static void NamePadButtonsOurselves(void) {
    if (!NameButtons) { Log("Controller: the pad's buttons keep the game's own names ([Controller] ButtonNames=off)"); return; }
    if (CurrentGame == GameUnknown) return;
    /* The two calls the expander makes to size and copy a string. Ties That Bind's (read in Ghidra) are the same
       methods of the same global object (ecx = 0x63D3F0), at 0x40ECDA and 0x40ED78. */
    static const struct { DWORD LengthCall, Length, CopyCall, Copy; } Texts[GameCount] = {
        [GamePIH] = { 0x40E2DD, 0x4845C0, 0x40E389, 0x484500 },
        [GameTTB] = { 0x40ECDA, 0x48A690, 0x40ED78, 0x48A5D0 },
    };
    const typeof(Texts[0]) *T = &Texts[CurrentGame];
    OriginalTextLength = (TextLengthFunctionType)(size_t)T->Length;
    OriginalTextCopy = (TextCopyFunctionType)(size_t)T->Copy;
    const int Ok = RedirectCall(T->LengthCall, T->Length, (DWORD)WatchedTextLength)
                 & RedirectCall(T->CopyCall, T->Copy, (DWORD)WatchedTextCopy);
    Log("Controller: the pad's button names come from RiotFix, not the game's PlayStation 2 table: %s",
        Ok ? "2/2 call sites" : "FAILED (a call site is not the one expected)");
}

static void KeepHintToThePad(void);

static void KeepSdlReading(void) {
    KeepHintToThePad();
    SettleTheButtonFamily();
    RiotSdlReadPad();
    ReadPad(SdlNow);       /* the pad as it is now, whether or not the engine is reading it */
    KeepPadInRumbleList();
    if (Bindings) InstallRecords();
    if (Bindings && CurrentGame == GameTTB && TtbSecondTable) InstallSecondTable();
    if (Watching) ReportWatch();
}

/* ================================================================ The hint that names a controller
 * The game's hints carry markers like <LadderMove>, and the expander at SUFFERING.EXE+0x40DEA0 replaces each
 * with the keys bound to it. For every record of the action it appends that record's code to a list kept per
 * device, and those lists live in one stack array built a few instructions earlier with a count of **two** -
 * the keyboard and the mouse, which are all the devices the PC build can have:
 *
 *     0040E059  push 2                      ; two devices
 *     0040E05B  push 0xC                    ; twelve bytes each
 *     0040E0B8  mov  eax, [edi+4]           ; the record's device
 *     0040E0BB  cmp  eax, -1 / je           ; the only one it refuses
 *     0040E0C0  lea  esi, [eax+eax*2]       ; device * 3 dwords
 *     0040E0F9  mov  ecx, [esp+eax*4+0x80]  ; that device's list, read past the end for device 2
 *     0040E100  mov  [ecx+ebp*4], edx       ; and the code written through it
 *
 * Our pad is device 2. Reading one element past a two-element array hands it whatever the frame holds there, and
 * the code of the record is then written through that. The crash is a jump to an address equal to one of our own
 * input codes, which is exactly the value this line stores, and it needs two actions because <LadderMove> covers
 * 0x409 and 0x40A: the second pass is the one that reaches the return address.
 *
 * It is the game's own bug, uncovered rather than caused - the PC build simply never had a third device. The fix
 * is to make the test match the array that follows it: 'cmp eax, 2' with an unsigned 'jae' refuses device 2 and
 * everything above it, and still refuses -1, which is what the original line was for. Two byte values change and
 * no instruction moves. A hint then names the keyboard, as it did before the pad existed.
 *
 * The branch has to be re-aimed as well, and this is worth spelling out because aiming it wrong hangs the game
 * outright. The original jumps to 0x40E10A, which is **past** the 'add edi, 0x14' that steps to the next record:
 *
 *     0040E107  add edi, 0x14     ; step
 *     0040E10A  cmp [edi], ebp    ; same action? then round again
 *     0040E10C  je  0x40E0B8
 *
 * Refusing a record and landing at 0x40E10A reads the same record again, refuses it again, and never leaves -
 * harmless in the original, where no record carries the -1 it tests for, and an endless loop the moment the test
 * matches something real. So the jump is re-aimed at 0x40E107 (0x4A becomes 0x47), which steps past the refused
 * record first.
 *
 * The address is The Suffering's; Ties That Bind needs its own, so it is left alone until measured. */
static int FixHintDeviceList = 1;
static int HintGuardApplied;

/* The expander's own test of a record's device: cmp eax,-1 / je. Where it sits and where the je lands differ per
   game, so each carries its own address and the displacement that reaches the instruction that steps on to the
   next record (add edi, record size), which a refused record still has to execute. */
typedef struct { DWORD At; unsigned char Expected[5], Displacement; const char *Game; } HintGuard;
static const HintGuard HintGuards[GameCount] = {
    [GamePIH] = { 0x40E0BB, { 0x83, 0xF8, 0xFF, 0x74, 0x4A }, 0x47, "SUFFERING.EXE" },
    /* Ties That Bind (0x40EAA0 onwards, read in Ghidra): the je at 0x40EAD9 lands on the cmp that follows the
       "add edi, 0x18" at 0x40EB1C, so a record it refused would be tested again for ever; 0x40EADB + 0x41 is
       that add. The lists are {data, capacity, count} at esp+0x7C + device * 12, two of them. */
    [GameTTB] = { 0x40EAD6, { 0x83, 0xF8, 0xFF, 0x74, 0x44 }, 0x41, "SufferingTTB.exe" },
};

static void FixHintDeviceListNow(void) {
    if (!FixHintDeviceList) return;
    const HintGuard *G = &HintGuards[CurrentGame];
    unsigned char *const At = (unsigned char *)(size_t)G->At;
    if (memcmp(At, G->Expected, sizeof G->Expected) != 0) {
        Log("Controller: the device test at %s+%#lx is not the one expected, so the hint that "
            "names a controller is NOT fixed - avoid binding both walking actions", G->Game, G->At);
        return;
    }
    DWORD Protect = 0;
    if (!VirtualProtect(At, sizeof G->Expected, PAGE_EXECUTE_READWRITE, &Protect)) return;
    At[2] = 0x02;   /* cmp eax, 2  - the number of device lists the expander's stack array really holds */
    At[3] = 0x73;   /* jae         - above or equal, so -1 is still refused along with 2 and up */
    At[4] = G->Displacement;   /* and to the instruction that steps on to the next record */
    VirtualProtect(At, sizeof G->Expected, Protect, &Protect);
    HintGuardApplied = 1;
    Log("Hints that name a bound key count only the devices their list has room for (the pad no longer writes "
        "past it): ok");
}

/* ================================================================ Room for the pad in a hint ([Controller] PadInHints)
 *
 * The expander keeps one growable list of codes per device, and the array of those lists sits on its own stack
 * frame with room for exactly two. Section 7 of PadPort.md has the frame; the short of it is that a third
 * device's three fields land on the exception record - the saved SEH link, the handler and the try level - so
 * collecting the pad took the process down at once rather than mis-naming anything. FixHintDeviceList bought
 * safety by refusing device 2 and above, which is why a controller has never been named in a hint.
 *
 * Two is not a variable that happens to be two. It is an immediate in five places and a stack displacement in
 * nine more, and every one of them is replaced here in place, at the same length, so nothing is assembled and
 * nothing is jumped over:
 *
 *   the array's base   four accesses of the form esp + index*4 + disp32 become index*4 + disp32, the same seven
 *                      bytes; four lea reg,[esp+disp] become lea reg,[disp32] and one nop, also seven
 *   the counts         the 2 pushed to the array constructor at 0x40E053 and to the destructor at 0x40E3FC
 *   the bounds         cmp esi,0x50, two entries of the device table at 0x28 each, and cmp esi,2, the loop
 *                      that walks the lists themselves with edx stepping by 0xC
 *
 * Two more comparisons look the same and are not. cmp ebp,2 at 0x40E1C6 and at 0x40E3C3 read ebp from
 * [esp+0x20], which is how many keys the hint is about to list, and the test picks the joiner that goes
 * between them - the ", " and the " or ". Section 7 of PadPort.md counted them among the device bounds, so
 * 0.6.28d and 0.6.28e raised them with the rest. They are left alone now. The bytes at every site were
 * checked before being written; what went unchecked was what two of them counted.
 *
 * The buffer is static, which is sound because the expander was measured never to recurse and never to run on
 * more than one thread: a measuring wrapper (removed in 0.6.34) reported 200 calls in a session, at most one inside at a time,
 * one thread, deepest 1. That instrument stays in, so a session that ever says otherwise will say so.
 *
 * The device count has to match the engine's own table, which RiotFix has already moved and given one more
 * entry, so this runs after that move and not before. */
#define HintListDevices 3                       /* the engine's two and ours */
static DWORD HintLists[HintListDevices * 3];    /* {Data, Capacity, Count} each, as the frame held them */
static int PadInHints = 1;

typedef struct {
    DWORD Site; unsigned char Length, AddressAt; DWORD Plus;
    unsigned char Was[7], Now[7];
} HintListPatch;

static const HintListPatch PihHintListPatches[] = {
    /* the array constructor: the count it is given, and the array it is pointed at */
    { 0x40E059, 2, 0, 0, { 0x6A, 0x02 },                      { 0x6A, HintListDevices } },
    { 0x40E05D, 7, 2, 0, { 0x8D, 0x8C, 0x24, 0x90, 0, 0, 0 }, { 0x8D, 0x0D, 0, 0, 0, 0, 0x90 } },
    /* the three fields of the device's own list, indexed by Device * 3 */
    { 0x40E0C3, 7, 3, 8, { 0x8B, 0xAC, 0xB4, 0x88, 0, 0, 0 }, { 0x8B, 0x2C, 0xB5, 0, 0, 0, 0 } },
    { 0x40E0CA, 7, 3, 4, { 0x8B, 0x8C, 0xB4, 0x84, 0, 0, 0 }, { 0x8B, 0x0C, 0xB5, 0, 0, 0, 0 } },
    { 0x40E0D1, 7, 3, 0, { 0x8D, 0xB4, 0xB4, 0x80, 0, 0, 0 }, { 0x8D, 0x34, 0xB5, 0, 0, 0, 0 } },
    { 0x40E0F9, 7, 3, 0, { 0x8B, 0x8C, 0x84, 0x80, 0, 0, 0 }, { 0x8B, 0x0C, 0x85, 0, 0, 0, 0 } },
    /* the two loops that walk the lists beside the device table, and the table's own end */
    { 0x40E122, 7, 2, 8, { 0x8D, 0xBC, 0x24, 0x88, 0, 0, 0 }, { 0x8D, 0x3D, 0, 0, 0, 0, 0x90 } },
    { 0x40E149, 3, 0, 0, { 0x83, 0xFE, 0x50 },                { 0x83, 0xFE, HintListDevices * 0x28 } },
    { 0x40E17F, 7, 2, 8, { 0x8D, 0x94, 0x24, 0x88, 0, 0, 0 }, { 0x8D, 0x15, 0, 0, 0, 0, 0x90 } },
    { 0x40E1C1, 3, 0, 0, { 0x83, 0xFE, 0x02 },                { 0x83, 0xFE, HintListDevices } },
    /* and the destructor, which must free as many as were made */
    { 0x40E401, 2, 0, 0, { 0x6A, 0x02 },                      { 0x6A, HintListDevices } },
    { 0x40E405, 7, 2, 0, { 0x8D, 0x94, 0x24, 0x8C, 0, 0, 0 }, { 0x8D, 0x15, 0, 0, 0, 0, 0x90 } },
};

/* Ties That Bind's expander is 0x40E8D0, and its stack array is the same one: three words a list at esp+0x7C, two of
 * them, built with a count of 2 at 0x40EA81 for every <marker> and freed by a loop at 0x40EDEF. Its frame is smaller,
 * so the list ends exactly at the return address and a third list would overwrite it, the parameters included.
 * Read in Ghidra (0x40EA00-0x40EF00): every access to the lists is below, and no other instruction of the function
 * touches them. Three sites use a one-byte displacement (0x7C) and are four bytes long, which cannot hold an
 * absolute address, so the three instructions around the first one are re-cut in place into the same effect:
 *
 *     0040EADE  lea esi,[esi*4 + list]    ; esi was device * 3; now the address of that device's list
 *     0040EAE5  mov ebp,[esi+8]           ; its count
 *               mov ecx,[esi+4]           ; its capacity (and the 4-byte lea that followed, now nops)
 *     0040EB04  mov ecx,[esi]             ; its data, taken while esi still points at the list (it used to be
 *                                         ; read at 0x40EB11 by redoing the address); the 7 bytes there are nops
 *
 * Every instruction of the replaced ones is accounted for: eax is not read again before it is next written, and
 * esi is reloaded with the action at 0x40EB0A exactly as before. */
static const HintListPatch TtbHintListPatches[] = {
    { 0x40EA81, 2, 0, 0, { 0x6A, 0x02 },                      { 0x6A, HintListDevices } },
    { 0x40EA85, 7, 2, 0, { 0x8D, 0x84, 0x24, 0x88, 0, 0, 0 }, { 0x8D, 0x05, 0, 0, 0, 0, 0x90 } },
    { 0x40EADE, 7, 3, 0, { 0x8B, 0xAC, 0xB4, 0x84, 0, 0, 0 }, { 0x8D, 0x34, 0xB5, 0, 0, 0, 0 } },
    { 0x40EAE5, 7, 0, 0, { 0x8B, 0x8C, 0xB4, 0x80, 0, 0, 0 }, { 0x8B, 0x6E, 0x08, 0x8B, 0x4E, 0x04, 0x90 } },
    { 0x40EAEC, 4, 0, 0, { 0x8D, 0x74, 0xB4, 0x7C },          { 0x90, 0x90, 0x90, 0x90 } },
    { 0x40EB04, 3, 0, 0, { 0x8B, 0x47, 0x04 },                { 0x8B, 0x0E, 0x90 } },
    { 0x40EB0E, 7, 0, 0, { 0x8D, 0x04, 0x40, 0x8B, 0x4C, 0x84, 0x7C }, { 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90 } },
    /* the two loops that walk the lists beside the device table, and the table's own end */
    { 0x40EB33, 7, 2, 8, { 0x8D, 0xBC, 0x24, 0x84, 0, 0, 0 }, { 0x8D, 0x3D, 0, 0, 0, 0, 0x90 } },
    { 0x40EB59, 3, 0, 0, { 0x83, 0xFE, 0x50 },                { 0x83, 0xFE, HintListDevices * 0x28 } },
    { 0x40EB7B, 7, 2, 8, { 0x8D, 0x94, 0x24, 0x84, 0, 0, 0 }, { 0x8D, 0x15, 0, 0, 0, 0, 0x90 } },
    { 0x40EBAF, 3, 0, 0, { 0x83, 0xFE, 0x02 },                { 0x83, 0xFE, HintListDevices } },
    /* and the loop that frees them, which walks backwards from the end of the array */
    { 0x40EDEF, 7, 2, HintListDevices * 12, { 0x8D, 0xB4, 0x24, 0x94, 0, 0, 0 }, { 0x8D, 0x35, 0, 0, 0, 0, 0x90 } },
    { 0x40EDF6, 5, 0, 0, { 0xBB, 0x02, 0, 0, 0 },             { 0xBB, HintListDevices, 0, 0, 0 } },
};

static int HintsOpenToPad;   /* the guard's limit is ours to move: 3 while a pad is open, 2 (the engine's own two) otherwise */

static void KeepHintToThePad(void) {
    static int Limit;
    if (!HintsOpenToPad) return;
    const unsigned char Want = RiotSdlHasPad() ? HintListDevices : 2;
    if (Want == Limit) return;
    if (!WriteCode(HintGuards[CurrentGame].At + 2, &Want, 1)) return;
    Limit = Want;
    Log("Controller: hints %s the pad's buttons now (a pad is %s)", Want == 2 ? "leave out" : "name", Want == 2 ? "not connected" : "connected");
}

static void OpenHintsToThePad(void) {
    if (!PadInHints || CurrentGame == GameUnknown) return;
    const HintListPatch *const HintListPatches = CurrentGame == GameTTB ? TtbHintListPatches : PihHintListPatches;
    const DWORD Base = (DWORD)(size_t)HintLists;
    const size_t Count = CurrentGame == GameTTB ? sizeof TtbHintListPatches / sizeof *TtbHintListPatches
                                                : sizeof PihHintListPatches / sizeof *PihHintListPatches;

    /* Every site has to be the instruction it is expected to be before any of them is written. */
    for (size_t Index = 0; Index < Count; Index++) {
        const HintListPatch *const Patch = &HintListPatches[Index];
        if (memcmp((const void *)(size_t)Patch->Site, Patch->Was, Patch->Length) != 0) {
            Log("Controller: %s+%#lx is not the instruction expected, so the hint lists are left in "
                "the expander's frame and the pad stays out of hints", HintGuards[CurrentGame].Game,
                (unsigned long)(Patch->Site - 0x400000));
            return;
        }
    }
    for (size_t Index = 0; Index < Count; Index++) {
        const HintListPatch *const Patch = &HintListPatches[Index];
        unsigned char Bytes[7];
        memcpy(Bytes, Patch->Now, Patch->Length);
        if (Patch->AddressAt) { const DWORD Value = Base + Patch->Plus; memcpy(Bytes + Patch->AddressAt, &Value, 4); }
        if (!WriteCode(Patch->Site, Bytes, Patch->Length)) {
            Log("Controller: %s+%#lx could not be written, and %d site(s) before it already were - "
                "the hint lists are in an unfinished state", HintGuards[CurrentGame].Game,
                (unsigned long)(Patch->Site - 0x400000), (int)Index);
            return;
        }
    }
    /* The guard can now let the pad through: what it refuses is what is really past the end. It lets it through only
     * while a pad is there (KeepHintToThePad, every frame): the pad's bindings are in the table whether or not there
     * is a pad, and a hint that listed them without one read "Use <No Mapping>, Mouse4, Enter or E". */
    HintsOpenToPad = HintGuardApplied;
    KeepHintToThePad();
    Log("Controller: the hint lists moved out of the expander's frame to %p, with room for %d devices, so a pad "
        "can be named in a hint: %d sites", (void *)HintLists, HintListDevices, (int)Count);
}

void RiotPadApply(void) {
    A = &Addresses[CurrentGame];
    if (!IniInt("Controller", "NativeDevice", 1)) {
        Log("Controller: the pad is not given to the game as a device of its own ([Controller] NativeDevice=0)");
        return;
    }
    if (!A->Array) { Log("Controller: the device array is not known in this game yet, so no native pad"); return; }
    if (CurrentGame == GameTTB) {
        /* The one function the pad borrows from the keyboard must be what it is believed to be. */
        static const unsigned char Stub[] = { 0xC2, 0x04, 0x00 };
        if (!BytesAre(A->BorrowedSlot13, Stub, sizeof Stub)) {
            const unsigned char *At = (const unsigned char *)(size_t)A->BorrowedSlot13;
            Log("Controller: the keyboard's slot 13 at %#lx is not a plain \"ret 4\" (it starts %02X %02X %02X %02X), "
                "so the pad is not added", A->BorrowedSlot13, At[0], At[1], At[2], At[3]);
            return;
        }
    }
    PadDeadZone = (float)IniInt("Controller", "DeadZone", 6000) / 32767.0f;
    if (PadDeadZone < 0.0f || PadDeadZone > 0.9f) PadDeadZone = 6000.0f / 32767.0f;
    char Wanted[64];
    IniText("Controller", "Layout", CurrentGame == GameTTB ? TtbLayouts[0].Name : Layouts[0].Name,
                             Wanted, sizeof Wanted);
    if (CurrentGame != GameTTB) {
        for (size_t Index = 0; Index < sizeof Layouts / sizeof *Layouts; Index++)
            if (!_stricmp(Wanted, Layouts[Index].Name)) PadMap = &Layouts[Index];
        if (_stricmp(Wanted, PadMap->Name))
            Log("Controller: there is no layout called \"%s\", so \"%s\" is used", Wanted, PadMap->Name);
    }
    Bindings = IniInt("Controller", "Bindings", 1);
    if (!Bindings) Log("Controller: the pad is a device of the engine but nothing is bound to it ([Controller] "
                       "Bindings=0), which is the port as it stood before any record was installed");
    RumbleWanted = IniInt("Controller", "Rumble", 1);
    TtbSecondTable = IniInt("Controller", "TtbSecondTable", 1);
    /* Ties That Bind's rumble is the same mechanism as The Suffering's: the mixer (0x4108F0) reads the list at manager+0x6C
     * with its length at +0x74 (0x410B51-0x410B60) and calls the device's slot 19 (call [edx+0x4C], 0x410BAE) with the same
     * three-word array. */
    AnalogWalk = IniInt("Controller", "AnalogWalk", 1);
    if (!AnalogWalk) Log("Controller: the stick always runs ([Controller] AnalogWalk=0)");
    FixHintDeviceList = IniInt("Controller", "FixHintDeviceList", 1);
    FixHintDeviceListNow();
    PadInHints = IniInt("Controller", "PadInHints", 1);
    {
        char Family[32];
        IniText("Controller", "ButtonNames", "auto", Family, sizeof Family);
        ButtonFamilyAsked = -1;
        NameButtons = _stricmp(Family, "off") != 0;
        for (int Index = 0; Index < FamilyCount; Index++)
            if (_stricmp(Family, FamilyWord[Index]) == 0) ButtonFamilyAsked = Index;
        if (NameButtons && ButtonFamilyAsked < 0 && _stricmp(Family, "auto") != 0)
            Log("Controller: ButtonNames=\"%s\" is not a family (auto, generic, xbox, playstation, nintendo), "
                "so the pad is asked what it is", Family);
    }
    BindGroups = IniInt("Controller", "BindGroups", 31) & 31;
    if (BindGroups != 31)
        Log("Controller: only part of the bindings is installed ([Controller] BindGroups=%d): forward and back %s, "
            "camera %s, buttons %s, shared %s, sideways %s", BindGroups, (BindGroups & 1) ? "yes" : "no",
            (BindGroups & 2) ? "yes" : "no", (BindGroups & 4) ? "yes" : "no", (BindGroups & 8) ? "yes" : "no",
            (BindGroups & 16) ? "yes" : "no");
    if (CurrentGame == GameTTB) {
        for (size_t Index = 0; Index < sizeof TtbLayouts / sizeof *TtbLayouts; Index++)
            if (!_stricmp(Wanted, TtbLayouts[Index].Name)) TtbMap = &TtbLayouts[Index];
        if (_stricmp(Wanted, TtbMap->Name))
            Log("Controller: there is no Ties That Bind layout called \"%s\", so \"%s\" is used", Wanted, TtbMap->Name);
        BuildRowsTtb();
    } else BuildRows();
    SwapSticks = IniInt("Controller", "SwapSticks", CurrentGame == GameTTB ? TtbMap->SticksSwapped : 0);
    InvertMoveX = IniInt("Controller", "InvertMoveX", 0);
    InvertMoveY = IniInt("Controller", "InvertMoveY", 0);
    InvertLookX = IniInt("Controller", "InvertLookX", 0);
    InvertLookY = IniInt("Controller", "InvertLookY", 0);
    BuildVtable();
    if (!MoveArray()) { Log("Controller: NOT all references moved, so the pad is not in the array"); return; }
    OpenHintsToThePad();
    NamePadButtonsOurselves();
    PadOn = 1;
    RiotTimingOnFrame(KeepSdlReading);
    Log("Controller: a pad is device %d of the engine, with %d inputs, layout \"%s\"", A->Entries, PadInputCount,
        CurrentGame == GameTTB ? TtbMap->Name : PadMap->Name);
}

/* Following a button through the three steps it has to pass, counted over a couple of seconds rather than logged
 * one line at a time: how the pad itself reads (SdlNow, read every frame by RiotFix), what the engine last took
 * from the pad (PadValues, written only when the engine polls), and what the engine answers the game. A button that
 * does nothing is one of three faults, and the three numbers tell them apart: the pad moving while the polled value
 * stays at rest means the engine has stopped reading the device; both moving while the answer stays at zero means
 * the record is not being read; all three moving means the action is answered and the game is listening to another
 * one. The count of questions matters as much as the values: an action the engine never asks about in play can
 * never work, however well the pad reads. */
static struct { DWORD Action; int Input, Asked, Mode; float Pad, Polled, Answer; } Watch[48];
static int WatchCount;
static DWORD WatchSince;

void RiotPadWatchQuery(int Set, DWORD Action, int Mode, float Answer) {
    (void)Set;
    if (!PadOn) return;
    int Slot = -1;
    for (int Index = 0; Index < WatchCount; Index++) if (Watch[Index].Action == Action) { Slot = Index; break; }
    if (Slot < 0) {
        int Input = -1;
        for (const PadBinding *Row = PadRows; Row->Action; Row++)
            if (Row->Action == Action) { Input = InputFor(Row); break; }
        if (Input < 0 || WatchCount >= (int)(sizeof Watch / sizeof *Watch)) return;
        Slot = WatchCount++;
        Watch[Slot].Action = Action; Watch[Slot].Input = Input;
    }
    const int Input = Watch[Slot].Input;
    Watch[Slot].Asked++;
    Watch[Slot].Mode = Mode;
    if (SdlNow[Input] > Watch[Slot].Pad) Watch[Slot].Pad = SdlNow[Input];
    if (PadValues[Input] > Watch[Slot].Polled) Watch[Slot].Polled = PadValues[Input];
    if (Answer > Watch[Slot].Answer) Watch[Slot].Answer = Answer;
}

static void ReportWatch(void) {
    static DWORD LastPolls;
    const DWORD Now = GetTickCount();
    if (!WatchSince) { WatchSince = Now; return; }
    if (Now - WatchSince < 2000) return;
    const DWORD Polls = PollCount - LastPolls;
    LastPolls = PollCount;
    WatchSince = Now;
    int Interesting = 0;
    for (int Index = 0; Index < WatchCount; Index++)
        if (Watch[Index].Asked && (Watch[Index].Pad > 0.01f || Watch[Index].Answer > 0.01f)) Interesting = 1;
    static DWORD LastRumbles;
    const DWORD Rumbles = RumbleCount - LastRumbles;
    LastRumbles = RumbleCount;
    if (Interesting)
        Log("[pad] the last couple of seconds: the engine read the pad %lu times", Polls);
    /* Rumble answers a separate question - whether the mixer reaches our slot at all, and with what - so it is
     * reported whether or not an action was interesting. */
    if (Rumbles || RumbleLow > 0.0f || RumbleHigh > 0.0f) {
        Log("[pad] the engine asked for rumble %lu time(s) in the last couple of seconds, up to %.3f on the low "
            "motor and %.3f on the high one", Rumbles, (double)RumbleLow, (double)RumbleHigh);
        RumbleLow = RumbleHigh = 0.0f;
    }
    for (int Index = 0; Index < WatchCount; Index++) {
        const int Asked = Watch[Index].Asked;
        if (Interesting && (Asked || Watch[Index].Pad > 0.01f))
            Log("[pad]   action %#05lx (input %#04x, mode %d) asked %d time(s): the pad reads up to %.3f, the engine "
                "took up to %.3f from it and answered up to %.3f", Watch[Index].Action, (unsigned)Watch[Index].Input,
                Watch[Index].Mode, Asked, (double)Watch[Index].Pad, (double)Watch[Index].Polled,
                (double)Watch[Index].Answer);
        Watch[Index].Asked = 0; Watch[Index].Pad = Watch[Index].Polled = Watch[Index].Answer = 0.0f;
    }
}

void RiotPadWatch(void) { Watching = 1; }
int RiotPadIsNative(void) { return PadOn; }
const void *RiotPadArray(void) { return PadOn ? MovedArray : NULL; }
int RiotPadDeviceCount(void) { return PadOn ? A->Entries + 1 : 0; }
