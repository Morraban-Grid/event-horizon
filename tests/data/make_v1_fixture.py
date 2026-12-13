#!/usr/bin/env python3
"""Regenerates v1_snapshot.ehs, a binary snapshot in the version 1 layout of v0.1.

The file is committed so the reader's backward compatibility is tested against
bytes that did not come from the current writer. It follows the v1 layout from
spec 001 (R7) exactly: 20-byte header, then frames of step, time and seven arrays
of N float64 (mass, x, y, z, vx, vy, vz). Run: python3 make_v1_fixture.py
"""
import struct

N = 3
FRAMES = [
    (0, 0.0, [1.0, 0.5, 0.25], [0.0, 1.0, -1.0], [0.0, 0.0, 2.0], [0.0, 0.5, 0.0],
     [0.0, 0.0, 0.5], [0.0, -1.0, 0.0], [0.125, 0.0, 0.0]),
    (10, 0.1, [1.0, 0.5, 0.25], [0.0625, 0.9375, -0.875], [0.0, 0.0, 1.9375], [0.0, 0.5, 0.0],
     [0.0, 0.0, 0.5], [0.0, -1.0, 0.0], [0.125, 0.0, 0.0]),
]

with open("v1_snapshot.ehs", "wb") as f:
    f.write(b"EHSNAP\0\0")
    f.write(struct.pack("<III", 1, N, 0))
    for step, time, *arrays in FRAMES:
        f.write(struct.pack("<Qd", step, time))
        for a in arrays:
            f.write(struct.pack("<%dd" % N, *a))
