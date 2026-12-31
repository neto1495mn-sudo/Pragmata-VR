"""Builds the hand fade texture: red = how solid each point of the glove is (opaque at the finger tips, fading up
the finger). Put in the hand material's ATOC slot, it makes the hand see-through in the hack.
usage: python -I tools/hand_fade.py <player .mesh> <out .tex.251111100> [palm=0.2] [tip_cm=1.5] [end_cm=7]"""
import os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hand_mesh

SIZE = 1024
DOT = 3                                                    # texels: smaller dots vanish in the filtering

def sub(a, b): return [a[i] - b[i] for i in range(3)]
def dot(a, b): return sum(a[i] * b[i] for i in range(3))

def alpha_per_vertex(pos, tri, palm, tip_m, end_m):
    weld = {}
    vid = [weld.setdefault(tuple(round(c, 5) for c in p), len(weld)) for p in pos]
    point = [None] * len(weld)
    for i, p in enumerate(pos): point[vid[i]] = p
    par = list(range(len(weld)))
    def root(a):
        while par[a] != a:
            par[a] = par[par[a]]; a = par[a]
        return a
    edges = {}
    for t in tri:
        a, b, c = (vid[i] for i in t)
        for x, y in ((a, b), (b, c), (c, a)):
            par[root(x)] = root(y)
            k = (min(x, y), max(x, y)); edges[k] = edges.get(k, 0) + 1
    parts = {}
    for i in range(len(point)): parts.setdefault(root(i), []).append(i)
    alpha = [palm] * len(point)
    for members in parts.values():
        if len(members) > 400: continue                     # the two palms
        ring = {v for k, n in edges.items() if n == 1 and root(k[0]) == root(members[0]) for v in k}
        base = [sum(point[v][i] for v in ring) / len(ring) for i in range(3)]
        tip = max(members, key=lambda v: dot(sub(point[v], base), sub(point[v], base)))
        axis = sub(point[tip], base)
        length = dot(axis, axis) ** 0.5
        for v in members:
            from_tip = max(0.0, length - dot(sub(point[v], base), axis) / length)
            x = min(1.0, max(0.0, (end_m - from_tip) / (end_m - tip_m)))
            alpha[v] = palm + (1 - palm) * x * x * (3 - 2 * x)
    return [alpha[vid[i]] for i in range(len(pos))]

def raster(uv, tri, alpha):
    img = [None] * (SIZE * SIZE)
    for t in tri:
        (x0, y0), (x1, y1), (x2, y2) = ((uv[i][0] * SIZE, uv[i][1] * SIZE) for i in t)
        den = (y1 - y2) * (x0 - x2) + (x2 - x1) * (y0 - y2)
        if abs(den) < 1e-9: continue
        for y in range(max(0, int(min(y0, y1, y2))), min(SIZE, int(max(y0, y1, y2)) + 1)):
            for x in range(max(0, int(min(x0, x1, x2))), min(SIZE, int(max(x0, x1, x2)) + 1)):
                a = ((y1 - y2) * (x + 0.5 - x2) + (x2 - x1) * (y + 0.5 - y2)) / den
                b = ((y2 - y0) * (x + 0.5 - x2) + (x0 - x2) * (y + 0.5 - y2)) / den
                if a >= -0.01 and b >= -0.01 and a + b <= 1.01:
                    img[y * SIZE + x] = a * alpha[t[0]] + b * alpha[t[1]] + (1 - a - b) * alpha[t[2]]
    for _ in range(6):                                      # spread past the seams
        grown = list(img)
        for p, v in enumerate(img):
            if v is None:
                near = [img[q] for q in (p - 1, p + 1, p - SIZE, p + SIZE) if 0 <= q < len(img) and img[q] is not None]
                if near: grown[p] = sum(near) / len(near)
        img = grown
    return img

def tex(img):
    """Uncompressed R8G8B8A8, one mip, the layout of the game's own small textures."""
    data = bytearray(b"\xff" * (SIZE * SIZE * 4))
    # The alpha test cuts all or nothing: the fade is made of dots (interleaved gradient noise). The mod lowers the
    # material's AlphaTestRef to 0.2; at the game's 0.5 the filtered dots of the palm are all cut away.
    for p, v in enumerate(img):
        y, x = divmod(p, SIZE)
        noise = (52.9829189 * ((0.06711056 * (x // DOT) + 0.00583715 * (y // DOT)) % 1.0)) % 1.0
        data[4 * p] = 255 if v is None or v > noise else 0
    head = struct.pack("<4sIHHHBBIiII Q", b"TEX\0", 251111100, SIZE, SIZE, 1, 1, 16, 28, -1, 0, 0x80, 0)
    head += struct.pack("<QIIII", 0x38, SIZE * 4, len(data), len(data), 0)
    return head + data

if __name__ == "__main__":
    mesh, out = sys.argv[1], sys.argv[2]
    palm, tip_cm, end_cm = (float(v) for v in (sys.argv[3:] + ["0.2", "1.5", "7"][len(sys.argv) - 3:]))
    pos, uv, tri = hand_mesh.load(mesh)
    blob = tex(raster(uv, tri, alpha_per_vertex(pos, tri, palm, tip_cm / 100, end_cm / 100)))
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    with open(out, "wb") as f:
        f.write(blob)
    print("wrote", out, len(blob))
