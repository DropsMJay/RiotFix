"""Checks Source/RiotTextureFormat.c outside the game.

Random block data is wrapped in a .dds, run through the C code, and decoded with an independent decoder written here:
the flipped chunk must decode to the picture turned over, flipping twice must give the original blocks back, the
header must change only where it should, and bad files must be refused. Run: python3 Scripts/TextureFormatTest.py
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

import numpy as np

Root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def Colour565(Value):
    return np.array([(Value >> 11 & 31) * 255 / 31, (Value >> 5 & 63) * 255 / 63, (Value & 31) * 255 / 31])


def DecodeColour(Block):
    C0, C1, Bits = struct.unpack("<HHI", Block)
    P0, P1 = Colour565(C0), Colour565(C1)
    Palette = [P0, P1, (2 * P0 + P1) / 3, (P0 + 2 * P1) / 3] if C0 > C1 else [P0, P1, (P0 + P1) / 2, np.zeros(3)]
    return [[Palette[(Bits >> (2 * (Row * 4 + Column))) & 3] for Column in range(4)] for Row in range(4)]


def DecodeAlpha(Block):
    A0, A1 = Block[0], Block[1]
    Bits = int.from_bytes(Block[2:8], "little")
    Table = [A0, A1] + ([((7 - I) * A0 + I * A1) / 7 for I in range(1, 7)] if A0 > A1
                        else [((5 - I) * A0 + I * A1) / 5 for I in range(1, 5)] + [0, 255])
    return [[Table[(Bits >> (3 * (Row * 4 + Column))) & 7] for Column in range(4)] for Row in range(4)]


def Decode(Blocks, Width, Height, Alpha):
    Size = 16 if Alpha else 8
    Image = np.zeros((Height, Width, 4))
    for Y in range(Height // 4):
        for X in range(Width // 4):
            Offset = (Y * (Width // 4) + X) * Size
            Colour = DecodeColour(Blocks[Offset + Size - 8:Offset + Size])
            A = DecodeAlpha(Blocks[Offset:Offset + 8]) if Alpha else [[255] * 4] * 4
            for Row in range(4):
                for Column in range(4):
                    Image[Y * 4 + Row, X * 4 + Column, :3] = Colour[Row][Column]
                    Image[Y * 4 + Row, X * 4 + Column, 3] = A[Row][Column]
    return Image


def Dds(Width, Height, Blocks, Four="DXT5", Dx10=None):
    Header = bytearray(128)
    Header[0:4] = b"DDS "
    struct.pack_into("<IIII", Header, 4, 124, 0x81007, Height, Width)
    struct.pack_into("<I", Header, 76, 32)
    struct.pack_into("<I", Header, 80, 4)
    Header[84:88] = Four.encode()
    return bytes(Header) + (struct.pack("<5I", Dx10, 3, 0, 1, 0) if Dx10 else b"") + Blocks


def Run(Driver, Work, Name, DdsBytes, Header, Flip):
    InputPath, HeaderPath, OutPath = (os.path.join(Work, Name + Suffix) for Suffix in (".dds", ".hdr", ".out"))
    open(InputPath, "wb").write(DdsBytes)
    open(HeaderPath, "wb").write(Header)
    Result = subprocess.run([Driver, InputPath, HeaderPath, str(Flip), OutPath], capture_output=True, text=True)
    return Result.stdout.strip(), (open(OutPath, "rb").read() if Result.returncode == 0 and os.path.exists(OutPath) else None)


def Main():
    Random = random.Random(7)
    with tempfile.TemporaryDirectory() as Work:
        Driver = os.path.join(Work, "driver")
        subprocess.run(["gcc", "-O1", "-Wall", "-Wextra", "-o", Driver, os.path.join(Root, "Scripts/TextureFormatTest.c"),
                        os.path.join(Root, "Source/RiotTextureFormat.c")], check=True)
        Failures = 0

        def Check(Condition, What):
            nonlocal Failures
            print(("ok   " if Condition else "FAIL ") + What)
            Failures += not Condition

        # Original headers as measured in the game: 5_0457 (DXT5 128x128) and 5_0168 (DXT1 256x256).
        Dxt5Header = struct.pack("<12I", 128, 128, 128, 8, 4, 0xFFFFFFFF, 0x500020A, 0x43000000, 3, 2, 1, 0)
        Dxt1Header = struct.pack("<12I", 256, 256, 128, 4, 0, 0xFFFFFFFF, 0x20A, 0x43800000, 2, 2, 1, 0)

        for Name, Width, Height, Alpha, Original in (("dxt5", 16, 12, True, Dxt5Header), ("dxt1", 20, 8, False, Dxt1Header),
                                                     ("dxt5big", 64, 32, True, Dxt1Header)):
            Size = 16 if Alpha else 8
            Blocks = bytes(Random.randrange(256) for _ in range(Width // 4 * Height // 4 * Size))
            File = Dds(Width, Height, Blocks, "DXT5" if Alpha else "DXT1")
            _, Straight = Run(Driver, Work, Name + "s", File, Original, 0)
            _, Flipped = Run(Driver, Work, Name + "f", File, Original, 1)
            Check(Straight is not None and Straight[48:] == Blocks, Name + ": without the flip the blocks are copied as they are")
            Picture = Decode(Blocks, Width, Height, Alpha)
            Check(np.allclose(Decode(Flipped[48:], Width, Height, Alpha), Picture[::-1]), Name + ": flipped blocks decode to the picture turned over")
            _, Twice = Run(Driver, Work, Name + "t", Dds(Width, Height, Flipped[48:], "DXT5" if Alpha else "DXT1"), Original, 1)
            Check(Twice[48:] == Blocks, Name + ": flipping twice gives the original blocks")
            Words = struct.unpack("<12I", Flipped[:48])
            Old = struct.unpack("<12I", Original)
            Check(Words[0:2] == (Width, Height) and Words[2] == Width * (8 if Alpha else 4) // 8 and Words[3] == (8 if Alpha else 4) and Words[8] == (3 if Alpha else 2),
                  Name + ": width, height, bytes per row, bits per pixel and type follow the image")
            Same = Old[8] == Words[8]
            Check(Words[5] == Old[5] and Words[7] == Old[7] and Words[9:] == Old[9:] and (not Same or (Words[4] == Old[4] and Words[6] == Old[6])),
                  Name + ": the rest of the header is the original's" + ("" if Same else " (alpha bits and flags follow the new format)"))
            Check(len(Flipped) == 48 + len(Blocks), Name + ": chunk length is the header plus the blocks")

        # DX10 header, BC3 and BC1
        Blocks = bytes(Random.randrange(256) for _ in range(16))
        Text, Chunk = Run(Driver, Work, "dx10", Dds(4, 4, Blocks, "DX10", 77), Dxt5Header, 0)
        Check(Chunk is not None and Chunk[48:] == Blocks and "type 3" in Text, "DX10 header, BC3_UNORM accepted")
        Text, Chunk = Run(Driver, Work, "dx10b", Dds(4, 4, Blocks[:8], "DX10", 71), Dxt1Header, 0)
        Check(Chunk is not None and "type 2" in Text, "DX10 header, BC1_UNORM accepted")

        # Refusals
        Text, _ = Run(Driver, Work, "r1", Dds(6, 8, bytes(64)), Dxt5Header, 0); Check("refused" in Text, "size not a multiple of 4 refused")
        Text, _ = Run(Driver, Work, "r2", Dds(16, 16, bytes(10)), Dxt5Header, 0); Check("refused" in Text, "truncated file refused")
        Text, _ = Run(Driver, Work, "r3", Dds(16, 16, bytes(256), "DXT3"), Dxt5Header, 0); Check("refused" in Text, "DXT3 refused")
        Text, _ = Run(Driver, Work, "r4", b"nope" * 64, Dxt5Header, 0); Check("refused" in Text, "not a .dds refused")
        Text, _ = Run(Driver, Work, "r5", Dds(4, 4, bytes(16), "DX10", 28), Dxt5Header, 0); Check("refused" in Text, "uncompressed DX10 refused")

        # Names
        for Name, Expected in (("5_0457.dds", "0x00050457"), ("5_014c.DDS", "0x0005014C"), ("12_0A.dds", "0x000C000A"),
                               ("5_0457.png", "no"), ("0457.dds", "no"), ("5_.dds", "no"), ("5_12345.dds", "no"), ("x_0457.dds", "no")):
            Output = subprocess.run([Driver, "n", Name], capture_output=True, text=True).stdout.strip()
            Check(Output == Expected, "name %s -> %s" % (Name, Output))
        return Failures


if __name__ == "__main__":
    sys.exit(1 if Main() else 0)
