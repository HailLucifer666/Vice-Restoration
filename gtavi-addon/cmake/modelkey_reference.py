# Independent MurmurHash3_x64_128 (seed 0) reference, low 64 bits.
#
# Run with:  python -I cmake/modelkey_reference.py
#
# Why it exists: data::ModelKey is a C++ port of Kerosene's util::modelKey, and
# a port checked only against itself proves nothing. This implementation was
# written from the algorithm in a different language and produces the values
# pinned in test_main.cpp — the published player vector and "emerus". Agreement
# between two independent implementations is the cross-check; a disagreement
# with the game would surface on the first live delivery.
M = (1 << 64) - 1
def rotl(x, r): return ((x << r) | (x >> (64 - r))) & M
def fmix(k):
    k ^= k >> 33; k = (k * 0xff51afd7ed558ccd) & M
    k ^= k >> 33; k = (k * 0xc4ceb9fe1a85ec53) & M
    k ^= k >> 33; return k
def key(name):
    data = name.lower().encode()
    n = len(data); nb = n // 16
    h1 = h2 = 0
    c1, c2 = 0x87c37b91114253d5, 0x4cf5ad432745937f
    for i in range(nb):
        k1 = int.from_bytes(data[i*16:i*16+8], 'little')
        k2 = int.from_bytes(data[i*16+8:i*16+16], 'little')
        k1 = (k1 * c1) & M; k1 = rotl(k1, 31); k1 = (k1 * c2) & M; h1 ^= k1
        h1 = rotl(h1, 27); h1 = (h1 + h2) & M; h1 = (h1 * 5 + 0x52dce729) & M
        k2 = (k2 * c2) & M; k2 = rotl(k2, 33); k2 = (k2 * c1) & M; h2 ^= k2
        h2 = rotl(h2, 31); h2 = (h2 + h1) & M; h2 = (h2 * 5 + 0x38495ab5) & M
    tail = data[nb*16:]
    k1 = k2 = 0
    if len(tail) > 8:
        k2 = int.from_bytes(tail[8:], 'little')
        k2 = (k2 * c2) & M; k2 = rotl(k2, 33); k2 = (k2 * c1) & M; h2 ^= k2
    if len(tail) > 0:
        k1 = int.from_bytes(tail[:8], 'little')
        k1 = (k1 * c1) & M; k1 = rotl(k1, 31); k1 = (k1 * c2) & M; h1 ^= k1
    h1 ^= n; h2 ^= n; h1 = (h1 + h2) & M; h2 = (h2 + h1) & M
    h1 = fmix(h1); h2 = fmix(h2)
    return (h1 + h2) & M
for name in ["player_story000_00", "Emerus", "emerus", "banshee", "sultan", "a"]:
    print(name, "0x%016X" % key(name))
