# Copyright 2026 MetalSharp
# SPDX-License-Identifier: AGPL-3.0-only
"""The numbers of docs/performance.md, which tools/drawings.py makes its two pictures from. `python3 tools/performance.py` writes the
same as tables for the page. They are from tests/speed/table.sh and tests/speed/window.py, whose heads say how."""

# A test, the nanoseconds of one step in arm64 code run by itself, in Mast and in Wine with FEX, and how long both take beside the first.
# table.sh works these out before it rounds, so they can differ by 0.01 from what the times here give.
CODE = [
    ('Integer, dependent', 1.049, 1.057, 1.060, 1.01, 1.01),
    ('Integer, side by side', 0.092, 0.092, 0.092, 1.00, 1.01),
    ('FP64', 0.312, 0.312, 0.317, 1.00, 1.01),
    ('FP32', 0.305, 0.313, 0.313, 1.03, 1.03),
    ('FP32, shuffled', 0.424, 0.499, 0.527, 1.18, 1.24),
    ('AVX2 i32x8', 1.680, 1.696, 2.610, 1.01, 1.55),
    ('Branches', 0.440, 0.448, 0.480, 1.02, 1.09),
    ('Memory read', 0.210, 0.218, 0.217, 1.04, 1.03),
    ('Memory write', 0.105, 0.106, 0.105, 1.01, 1.00),
    ('Pointer chase', 6.199, 6.410, 6.404, 1.03, 1.03),
    ('Call', 0.629, 0.637, 0.637, 1.01, 1.01),
    ('Indirect call', 0.629, 1.185, 1.354, 1.88, 2.15),
    ('Atomic, one thread', 1.290, 1.289, 1.290, 1.00, 1.00),
    ('Atomic, contended', 22.10, 21.83, 21.81, 0.99, 0.99),
    ('Thread-local', 0.726, 0.376, 0.435, 0.52, 0.60),
    ('4 threads', 0.116, 0.119, 0.123, 1.02, 1.06),
    ('10 threads', 0.166, 0.172, 0.182, 1.03, 1.09)]
CODE_NOTES = ['Apple M6, macOS 27.4. MetalSharp-Wine 17.0 with FEX. Median of 7 rounds of the same C file.',
              'Thread-local is below 1.00\u00d7 because the two compilers build that loop differently. It isn\u2019t faster than native code in general.']

# A way to draw, with the milliseconds until the program runs, its window is shown and its first picture is there, each for Mast, and
# Wine cold and warm; and the megabytes of Mast and of Wine.
WINDOW = [
    ('Plain window', (28, 265, 60), (52, 1337, 223), (65, 1337, 223), (43, 151)), ('Direct3D 9, Mullion', (43, 280, 90), (72, 1368, 257), (199, 2152, 1074), (97, 216)),
    ('Direct3D 11, Mullion', (46, 276, 90), (74, 1401, 265), (190, 2218, 1078), (58, 173)), ('Direct3D 12, Mullion', (45, 277, 91), (74, 1373, 262), (195, 2178, 1067), (66, 183)),
    ('Direct3D 11, DXVK', (44, 279, 84), (74, 1391, 256), (194, 2230, 1108), (72, 226)), ('Direct3D 12, VKD3D', (48, 268, 81), (76, 1368, 253), (228, 2265, 1100), (134, 282)),
    ('Vulkan', (48, 281, 89), (75, 1419, 272), (189, 2266, 1108), (53, 200)), ('OpenGL', (49, 1319, 157), (80, 1431, 266), (191, 2250, 1069), (79, 227))]
WINDOW_NOTES = ['Two seconds after the window is closed: Mast 0 MB, Wine 53 to 54 MB, as its server and services stay for a while.',
                'Median of 5 launches for times and of 3 for memory, after 2 to warm up. Memory counts every process that each one keeps open. '
                'Apple M6, macOS 27.4. MetalSharp-Wine 17.0 with FEX.']


def tables():
    print('| Test | Native arm64 | Mast | | Wine with FEX | |\n| --- | --: | --: | --: | --: | --: |')
    for name, native, mast, other, ours, theirs in CODE:
        print('| %s | %g ns | %g ns | %.2f\u00d7 | %g ns | %.2f\u00d7 |' % (name, native, mast, ours, other, theirs))
    print('\n| Path | Program starts | Window shown | First picture | Memory |\n| --- | --: | --: | --: | --: |')
    for name, *groups in WINDOW:
        print('| %s | %s |' % (name, ' | '.join(' / '.join('{:,}'.format(v) for v in g) for g in groups)))


if __name__ == '__main__':
    tables()
