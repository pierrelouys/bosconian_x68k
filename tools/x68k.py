"""X68000 video-format helpers (pure numpy/PIL, no emulation)."""
import numpy as np

def load_palette(path):
    """256 big-endian words, GGGGG RRRRR BBBBB I -> (256,3) uint8 RGB.
    The I bit is the LSB of a 6-bit channel value, as on real hardware."""
    a = np.frombuffer(open(path, 'rb').read(), '>u2')
    g, r, b, i = (a >> 11) & 31, (a >> 6) & 31, (a >> 1) & 31, a & 1
    c = lambda v: ((((v << 1) | i) * 255) // 63).astype(np.uint8)
    return np.stack([c(r), c(g), c(b)], 1), a

def tiles4(data, w=8, h=8):
    """4bpp packed tiles, high nibble = left pixel. 8x8 tile = 32 bytes, row-major."""
    d = np.frombuffer(data, np.uint8)
    n = len(d) // 32
    b = d[:n * 32].reshape(n, 8, 4)
    t = np.empty((n, 8, 8), np.uint8)
    t[:, :, 0::2] = b >> 4
    t[:, :, 1::2] = b & 15
    return t

def sprites16(data):
    """PCG 16x16 patterns: four 8x8 blocks in order TL, BL, TR, BR (128 bytes each)."""
    t = tiles4(data)
    n = len(t) // 4
    out = np.zeros((n, 16, 16), np.uint8)
    for i in range(n):
        q = t[i * 4:i * 4 + 4]
        out[i, :8, :8], out[i, 8:, :8], out[i, :8, 8:], out[i, 8:, 8:] = q[0], q[1], q[2], q[3]
    return out

def tiles8(data):
    """8bpp 8x8 tiles, 64 bytes each, row-major (CHRGRP)."""
    return np.frombuffer(data, np.uint8).reshape(-1, 8, 8)

def sheet(tiles, cols):
    n, h, w = tiles.shape
    rows = (n + cols - 1) // cols
    im = np.zeros((rows * h, cols * w), np.uint8)
    for i in range(n):
        im[(i // cols) * h:(i // cols) * h + h, (i % cols) * w:(i % cols) * w + w] = tiles[i]
    return im
