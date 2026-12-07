#!/usr/bin/env python3
"""Encode symbol trees in mayhem/fakedia/dia2.h's input format (used to make the committed seeds
and test inputs; not run by the build).

usage: mkseed.py <outdir>   writes <name>.sym (CLI test input) and the fuzz seeds (option byte + .sym)
"""

import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
inc = open(os.path.join(HERE, "dia2_methods.inc")).read()
enum = inc[inc.index("enum FdProp {") : inc.index("P_COUNT")]
PROPS = {m: i for i, m in enumerate(re.findall(r"P_(\w+),", enum))}
kinds = re.findall(r"(K_\w+), // (\w+)", inc)
KIND = {n: k for k, n in kinds}

SymTagData, SymTagUDT, SymTagEnum, SymTagPointerType, SymTagArrayType, SymTagBaseType, SymTagTypedef = 7, 11, 12, 14, 15, 16, 17
LocIsThisRel, LocIsBitField, LocIsConstant = 4, 6, 10
DataIsMember, DataIsConstant = 7, 9


def enc(syms):
    """syms: list of (props dict, children index list); symbol 0 is the global scope."""
    out = bytearray()
    for i, (props, children) in enumerate(syms):
        if i:
            out.append(0xFF)
        for name, val in props.items():
            out.append(PROPS[name])
            k = KIND[name]
            if k in ("K_BOOL", "K_U8", "K_REF"):
                out += struct.pack("<B", val)
            elif k == "K_U16":
                out += struct.pack("<H", val)
            elif k == "K_U32":
                out += struct.pack("<I", val)
            elif k == "K_I32":
                out += struct.pack("<i", val)
            elif k in ("K_U64", "K_I64"):
                out += struct.pack("<Q", val)
            elif k == "K_STR":
                b = val.encode()
                out += bytes([len(b)]) + b
            elif k == "K_VARIANT":
                out += bytes([val[0]]) + struct.pack("<I", val[1])
            else:
                raise ValueError(k)
        for c in children:
            out += bytes([0xFE, c])
    return bytes(out)


G = {"name": "sample.pdb", "age": 1, "machineType": 0x8664}


def member(name, off, typ, bitpos=None, bits=None):
    p = {"symTag": SymTagData, "name": name, "dataKind": DataIsMember, "offset": off, "type": typ}
    if bits is None:
        p["locationType"] = LocIsThisRel
    else:
        p.update(locationType=LocIsBitField, bitPosition=bitpos, length=bits)
    return (p, [])


def base(bt, size):
    return ({"symTag": SymTagBaseType, "baseType": bt, "length": size}, [])


# struct POINT { int x; int y; };  + enum COLOR, typedef, pointer
point = [
    (G, [1, 4, 5, 7, 8]),
    ({"symTag": SymTagUDT, "name": "POINT", "udtKind": 0, "length": 8}, [2, 3]),
    member("x", 0, 9),
    member("y", 4, 9),
    ({"symTag": SymTagEnum, "name": "COLOR", "length": 4, "type": 10}, [6]),
    ({"symTag": SymTagTypedef, "name": "PPOINT", "type": 7}, []),
    ({"symTag": SymTagData, "name": "RED", "dataKind": DataIsConstant, "locationType": LocIsConstant, "value": (4, 1)}, []),
    ({"symTag": SymTagPointerType, "length": 8, "type": 8}, []),
    ({"symTag": SymTagUDT, "name": "SHAPE", "udtKind": 1, "length": 16}, [11, 12]),
    base(6, 4),  # int
    base(7, 4),  # unsigned int
    member("origin", 0, 13),
    member("count", 8, 14),
    ({"symTag": SymTagUDT, "name": "POINT", "udtKind": 0, "length": 8}, []),
    base(14, 4),  # unsigned long
]
# struct FLAGS { unsigned a:3; unsigned b:5; unsigned c:16; char tail; }  -- a 3-byte bitfield
# group followed by a 1-byte member, and one that ends the struct (d55833345c's case)
flags = [
    (G, [1, 7, 8]),
    ({"symTag": SymTagUDT, "name": "FLAGS", "udtKind": 0, "length": 4}, [2, 3, 4, 5]),
    member("a", 0, 6, 0, 3),
    member("b", 0, 6, 3, 5),
    member("c", 1, 6, 0, 16),
    member("tail", 3, 8),
    base(7, 4),
    ({"symTag": SymTagUDT, "name": "TRIPLE", "udtKind": 2, "length": 3}, [9, 10]),
    base(2, 1),  # char
    member("lo", 0, 11, 0, 8),
    member("hi", 1, 11, 0, 16),
    base(7, 4),
]

out = sys.argv[1]
os.makedirs(out, exist_ok=True)
for name, tree in (("point", point), ("flags", flags)):
    data = enc(tree)
    open(os.path.join(out, name + ".sym"), "wb").write(data)
    for opt in (0x00, 0x02 | 0x08, 0x20 | 0x10, 0x40 | 0x04, 0x60 | 0x01, 0x80, 0x80 | 0x60):
        open(os.path.join(out, f"{name}-{opt:02x}.seed"), "wb").write(bytes([opt]) + data)
