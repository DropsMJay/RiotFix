#!/usr/bin/env python3
"""Assembles a ps_2_0, ps_2_x or vs_1_1 text shader (the subset RiotFix uses) into a C table of DWORDs.

Usage: AssemblePixelShader.py Source/RiotPixelShaderData.c Tools/Shaders/Name.psh [more .psh or .vsh ...]
Every shader becomes `const unsigned long RiotShader<Name>[]` plus `RiotShader<Name>Dwords`. The output is generated:
edit the .psh and run this again, never the table.
"""
import re, struct, sys, os

OPCODES = {'mov': (1, 2), 'add': (2, 3), 'sub': (3, 3), 'mad': (4, 4), 'mul': (5, 3), 'rcp': (6, 2), 'rsq': (7, 2),
           'dp3': (8, 3), 'dp4': (9, 3), 'min': (10, 3), 'max': (11, 3), 'lrp': (18, 4), 'frc': (19, 2),
           'exp': (14, 2), 'log': (15, 2), 'cmp': (0x58, 4), 'texld': (0x42, 3), 'texkill': (0x41, 1), 'nrm': (0x24, 2), 'pow': (0x20, 3), 'abs': (0x23, 2)}
TYPES = {'r': 0, 'v': 1, 'c': 2, 't': 3, 's': 10, 'oC': 8, 'oDepth': 9}
VERTEX_TYPES = {'r': 0, 'v': 1, 'c': 2, 'oPos': 4, 'oD': 5, 'oT': 6}   # vs_1_1: the instruction token carries no operand count
VERTEX_OPCODES = {'mov': (1, 2), 'add': (2, 3), 'mul': (5, 3), 'mad': (4, 4), 'dp3': (8, 3), 'dp4': (9, 3), 'm4x4': (20, 3)}
VERTEX_USAGES = {'position': 0, 'blendweight': 1, 'blendindices': 2, 'normal': 3, 'texcoord': 5, 'color': 10}
SAMPLERS = {'2d': 2, 'cube': 3, 'volume': 4}

def RegisterToken(Type, Number):
    return 0x80000000 | ((Type & 7) << 28) | (((Type >> 3) & 3) << 11) | Number

def ParseRegister(Text):
    M = re.fullmatch(r'(-?)(oC|oDepth|oPos|oD|oT|r|v|c|t|s)(\d*)(?:\.([xyzw]+))?', Text.strip())
    if not M: raise SystemExit('cannot read operand: %r' % Text)
    return M.group(1) == '-', M.group(2), int(M.group(3) or 0), M.group(4)

def Swizzle(Text):
    Text = Text or 'xyzw'
    Text = Text + Text[-1] * (4 - len(Text))
    return sum('xyzw'.index(C) << (2 * I) for I, C in enumerate(Text))

Types = TYPES   # the register table of the shader being assembled (pixel or vertex)

def DestinationToken(Text, Saturate):
    Negative, Kind, Number, Mask = ParseRegister(Text)
    Bits = sum(1 << 'xyzw'.index(C) for C in (Mask or 'xyzw'))
    return RegisterToken(Types[Kind], Number) | (Bits << 16) | (1 << 20 if Saturate else 0)

def SourceToken(Text):
    Negative, Kind, Number, Mask = ParseRegister(Text)
    return RegisterToken(Types[Kind], Number) | (Swizzle(Mask) << 16) | (1 << 24 if Negative else 0)

def AssembleVertex(Lines):
    global Types
    Types = VERTEX_TYPES
    Code = [0xFFFE0101]
    for Line in Lines:
        Name, _, Rest = Line.partition(' ')
        Operands = [O.strip() for O in Rest.split(',')] if Rest else []
        Name = Name.lower()
        if Name.startswith('dcl_'):   # dcl_position v0 : the usage, then the input register
            Code += [0x0000001F, VERTEX_USAGES[Name[4:]] | 0x80000000, DestinationToken(Operands[0], False)]
            continue
        if Name not in VERTEX_OPCODES: raise SystemExit('unknown vertex instruction: %s' % Line)
        Opcode, Count = VERTEX_OPCODES[Name]
        if len(Operands) != Count: raise SystemExit('%s needs %d operands: %s' % (Name, Count, Line))
        Code.append(Opcode)
        Code.append(DestinationToken(Operands[0], False))
        Code += [SourceToken(O) for O in Operands[1:]]
    Code.append(0x0000FFFF)
    Types = TYPES
    return Code

def Assemble(Source):
    Code = [0xFFFF0200]
    Lines = [re.split(r';|//', L)[0].strip() for L in Source.splitlines()]
    Lines = [L for L in Lines if L]
    First = Lines.pop(0).lower()
    if First == 'vs_1_1': return AssembleVertex(Lines)
    if First == 'ps_2_x': Code = [0xFFFF0201]   # the same instructions, with the limits the device reports (more slots and temporaries) instead of ps_2_0's
    elif First != 'ps_2_0': raise SystemExit('the first line must be ps_2_0, ps_2_x or vs_1_1')
    for Line in Lines:
        Name, _, Rest = Line.partition(' ')
        Operands = [O.strip() for O in Rest.split(',')] if Rest else []
        Name = Name.lower()
        if Name.startswith('dcl'):
            Kind = Name[4:] if Name != 'dcl' else ''
            Code += [0x0200001F, (SAMPLERS[Kind] << 27) | 0x80000000 if Kind else 0x80000000, DestinationToken(Operands[0], False)]
            continue
        if Name == 'def':
            Floats = [float(V) for V in Operands[1:]]
            Code += [0x05000051, DestinationToken(Operands[0], False)] + [struct.unpack('<I', struct.pack('<f', V))[0] for V in Floats]
            continue
        if len({re.sub(r'\..*', '', O.lstrip('-')) for O in Operands[1:] if re.match(r'-?c\d', O)}) > 1:
            print('WARNING: two different constant registers in one instruction, which this device refuses (0.6.46b): %s' % Line, file=sys.stderr)
        Saturate = Name.endswith('_sat')
        Name = Name.removesuffix('_sat')
        if Name not in OPCODES: raise SystemExit('unknown instruction: %s' % Line)
        Opcode, Count = OPCODES[Name]
        if len(Operands) != Count: raise SystemExit('%s needs %d operands: %s' % (Name, Count, Line))
        Code.append(Opcode | ((Count) << 24))
        Code.append(DestinationToken(Operands[0], Saturate))
        Code += [SourceToken(O) for O in Operands[1:]]
    Code.append(0x0000FFFF)
    return Code

def SelfCheck():
    """Encodings known from compiled shaders (fxc / D3DX output)."""
    assert Assemble('ps_2_0\ndcl_2d s0\nmov oC0, r0')[1:4] == [0x0200001F, 0x90000000, 0xA00F0800], 'dcl_2d s0'
    assert Assemble('ps_2_0\nmov oC0, r0')[1:4] == [0x02000001, 0x800F0800, 0x80E40000], 'mov oC0, r0'
    assert Assemble('ps_2_0\ndcl t0.xy')[1:4] == [0x0200001F, 0x80000000, 0xB0030000], 'dcl t0.xy'
    assert Assemble('ps_2_0\ndcl v0')[1:4] == [0x0200001F, 0x80000000, 0x900F0000], 'dcl v0'
    assert Assemble('ps_2_0\ntexkill r2')[1:3] == [0x01000041, 0x800F0002], 'texkill'
    assert Assemble('vs_1_1\ndcl_texcoord v1')[1:4] == [0x1F, 0x80000005, 0x900F0001], 'vertex dcl_texcoord'
    assert Assemble('ps_2_0\ntexld r0, t0, s0')[1:5] == [0x03000042, 0x800F0000, 0xB0E40000, 0xA0E40800], 'texld'
    # vertex shader words copied from a vertex shader of the game dumped in RiotFix.log (vertex shader #229, The Suffering)
    assert Assemble('vs_1_1\ndcl_position v0\nm4x4 r0, v0, c0\nmov oPos, r0') == [0xFFFE0101, 0x1F, 0x80000000, 0x900F0000, 0x14, 0x800F0000, 0x90E40000,
        0xA0E40000, 0x1, 0xC00F0000, 0x80E40000, 0xFFFF], 'vertex m4x4 and oPos'
    assert Assemble('vs_1_1\nmov oT1.xyz, v0')[1:4] == [0x1, 0xE0070001, 0x90E40000], 'vertex oT1'

def Main(Arguments):
    SelfCheck()
    Output, Inputs = Arguments[0], Arguments[1:]
    Text = ['/* Generated by Tools/AssemblePixelShader.py from the .psh files in Tools/Shaders. Do not edit: change the .psh and run it again. */',
            '#include "RiotPixelShaderData.h"', '']
    Header = ['/* Generated by Tools/AssemblePixelShader.py. Do not edit. */', '#ifndef RiotPixelShaderDataHeader',
              '#define RiotPixelShaderDataHeader', '']
    for Path in Inputs:
        Name = re.sub(r'\W', '', os.path.splitext(os.path.basename(Path))[0])
        Code = Assemble(open(Path).read())
        Text.append('const unsigned long RiotShader%s[] = {' % Name)
        for I in range(0, len(Code), 6):
            Text.append('    ' + ', '.join('0x%08X' % V for V in Code[I:I + 6]) + ',')
        Text += ['};', 'const unsigned RiotShader%sDwords = %d;' % (Name, len(Code)), '']
        Header += ['extern const unsigned long RiotShader%s[];' % Name, 'extern const unsigned RiotShader%sDwords;' % Name]
    Header += ['', '#endif', '']
    open(Output, 'w', newline='\n').write('\n'.join(Text))
    open(os.path.splitext(Output)[0] + '.h', 'w', newline='\n').write('\n'.join(Header))

if __name__ == '__main__':
    if len(sys.argv) < 3: raise SystemExit(__doc__)
    Main(sys.argv[1:])
