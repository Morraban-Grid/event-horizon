#!/usr/bin/env python3
"""Regenerates v2_snapshot.ehs, a binary snapshot in the version 2 layout of v0.2.

Committed so the reader's backward compatibility with v2 is tested against bytes the
current writer did not produce. Layout (spec 002 R19): 20-byte header (version 2), then
frames of: uint64 step, float64 time, uint32 n, uint32 0, uint32 id[n], then float64
mass[n], radius[n], x[n], y[n], z[n], vx[n], vy[n], vz[n]. Frames may differ in n.
Run: python3 make_v2_fixture.py
"""
import struct

FRAMES = [
    # step, time, ids, mass, radius, x, y, z, vx, vy, vz
    (0, 0.0, [0, 1, 2], [3.0, 1.0, 0.5], [0.25, 0.125, 0.0], [0.0, 1.0, -2.0],
     [0.0, 0.5, 0.0], [0.0, 0.0, 1.0], [0.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, -0.5]),
    # body 1 merged away: n = 2, ids have a gap
    (7, 0.5, [0, 2], [4.0, 0.5], [0.3125, 0.0], [0.125, -2.0], [0.0, 0.0], [0.0, 1.0],
     [0.0, 0.0], [0.25, 0.0], [0.0, -0.5]),
]

with open("v2_snapshot.ehs", "wb") as f:
    f.write(b"EHSNAP\0\0")
    f.write(struct.pack("<III", 2, 0, 0))
    for step, time, ids, *arrays in FRAMES:
        n = len(ids)
        f.write(struct.pack("<QdII", step, time, n, 0))
        f.write(struct.pack("<%dI" % n, *ids))
        for a in arrays:
            f.write(struct.pack("<%dd" % n, *a))
