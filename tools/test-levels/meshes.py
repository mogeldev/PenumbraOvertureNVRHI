# Shapes, caves and the COLLADA file for the showcase level. Units are meters, y is up.
import numpy as np

CELL = 2.0


def unit(v):
    v = np.asarray(v, float)
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-9)


class Mesh:
    """Triangles with one material. 'repeat' is how often the picture repeats per meter."""

    def __init__(self, material, repeat=0.5):
        self.material, self.repeat = material, repeat
        self.p, self.n, self.t, self.i, self.count = [], [], [], [], 0

    def add(self, pos, nrm, tex, tri):
        pos = np.asarray(pos, float)
        nrm = np.broadcast_to(np.asarray(nrm, float), pos.shape)
        if tex is None: tex = self.map(pos, nrm)
        self.p.append(pos)
        self.n.append(nrm)
        self.t.append(np.asarray(tex, float))
        self.i.append(np.asarray(tri, int).reshape(-1, 3) + self.count)
        self.count += len(pos)
        return self

    def map(self, pos, nrm):
        axis = np.abs(nrm).argmax(1)
        u = np.where(axis == 0, pos[:, 2], pos[:, 0])
        v = np.where(axis == 1, pos[:, 2], pos[:, 1])
        return np.stack([u, v], 1) * self.repeat

    def quad(self, o, u, v, fit=False, cell=CELL):
        """Seen from where u x v points to. fit: the picture is there once."""
        o, u, v = (np.asarray(x, float) for x in (o, u, v))
        nu, nv = (max(1, round(float(np.linalg.norm(x)) / cell)) for x in (u, v))
        a, b = np.meshgrid(np.arange(nu + 1) / nu, np.arange(nv + 1) / nv)
        a, b = a.ravel(), b.ravel()
        k = (np.arange(nv)[:, None] * (nu + 1) + np.arange(nu)).ravel()
        tri = np.concatenate([np.stack([k, k + 1, k + nu + 2], 1), np.stack([k, k + nu + 2, k + nu + 1], 1)])
        return self.add(o + a[:, None] * u + b[:, None] * v, unit(np.cross(u, v)), np.stack([a, b], 1) if fit else None, tri)

    def box(self, lo, hi, bevel=0.0, skip=''):
        """skip: sides to leave out, for example '-y' for the bottom"""
        lo, hi = np.minimum(lo, hi).astype(float), np.maximum(lo, hi).astype(float)
        for axis in range(3):
            for s in (0, 1):
                if ('+' if s else '-') + 'xyz'[axis] in skip: continue
                a, b = ((axis + 1) % 3, (axis + 2) % 3) if s else ((axis + 2) % 3, (axis + 1) % 3)
                o, u, v = lo + bevel, np.zeros(3), np.zeros(3)
                u[a], v[b] = hi[a] - lo[a] - 2 * bevel, hi[b] - lo[b] - 2 * bevel
                o[axis] = (hi if s else lo)[axis]
                self.quad(o, u, v)
        if bevel:
            # Round edges, they have the normals of both sides
            for axis in range(3):
                a, b = (axis + 1) % 3, (axis + 2) % 3
                for sa in (0, 1):
                    for sb in (0, 1):
                        na, nb = np.zeros(3), np.zeros(3)
                        na[a], nb[b] = 2 * sa - 1, 2 * sb - 1
                        e = lo + bevel
                        e[a], e[b] = (hi if sa else lo)[a], (hi if sb else lo)[b]
                        d = np.zeros(3)
                        d[axis] = hi[axis] - lo[axis] - 2 * bevel
                        p = [e - nb * bevel, e - nb * bevel + d, e - na * bevel + d, e - na * bevel]
                        self.add(p, [na, na, nb, nb], None, self.facing(p, na + nb, [[0, 1, 2], [0, 2, 3]]))
            for c in np.ndindex(2, 2, 2):
                s = np.array(c) * 2 - 1
                e = np.where(np.array(c) == 1, hi, lo)
                p = [e - s * bevel + np.eye(3)[k] * s * bevel for k in range(3)]
                self.add(p, [np.eye(3)[k] * s for k in range(3)], None, self.facing(p, s, [[0, 1, 2]]))
        return self

    @staticmethod
    def facing(p, normal, tri):
        p = np.asarray(p, float)
        return [t if np.dot(np.cross(p[t[1]] - p[t[0]], p[t[2]] - p[t[0]]), normal) > 0 else t[::-1] for t in tri]

    def pipe(self, points, radius, sides=16, caps=True):
        points = [np.asarray(p, float) for p in points]
        for a, b in zip(points, points[1:]):
            d = unit(b - a)
            x = unit(np.cross(d, [0, 1, 0] if abs(d[1]) < 0.9 else [1, 0, 0]))
            y = np.cross(d, x)
            length = np.linalg.norm(b - a)
            w = np.arange(sides + 1) / sides * 2 * np.pi
            ring = np.cos(w)[:, None] * x + np.sin(w)[:, None] * y
            around = max(1, round(2 * np.pi * radius * self.repeat))
            tex = np.stack([np.tile(w / (2 * np.pi) * around, 2), np.repeat([0, length * self.repeat], sides + 1)], 1)
            k = np.arange(sides)
            m = sides + 1
            tri = np.concatenate([np.stack([k, k + 1, k + m + 1], 1), np.stack([k, k + m + 1, k + m], 1)])
            self.add(np.concatenate([a + ring * radius, b + ring * radius]), np.concatenate([ring, ring]), tex, tri)
            if caps:
                for c, n in ((a, -d), (b, d)):
                    p = np.concatenate([[c], c + ring * radius])
                    t = np.stack([0 * k, k + 1, k + 2], 1)
                    self.add(p, n, None, t if np.dot(n, d) > 0 else t[:, ::-1])
        for c in points[1:-1]: self.ball(c, radius * 1.15, sides)
        return self

    def ball(self, center, radius, sides=16, squash=1.0):
        rows = sides // 2
        b, a = np.meshgrid(np.arange(rows + 1) / rows * np.pi, np.arange(sides + 1) / sides * 2 * np.pi, indexing='ij')
        n = np.stack([np.sin(b) * np.cos(a), np.cos(b), np.sin(b) * np.sin(a)], -1).reshape(-1, 3)
        k = (np.arange(rows)[:, None] * (sides + 1) + np.arange(sides)).ravel()
        m = sides + 1
        tri = np.concatenate([np.stack([k, k + 1, k + m + 1], 1), np.stack([k, k + m + 1, k + m], 1)])
        pos = np.asarray(center, float) + n * radius * [1, squash, 1]
        return self.add(pos, n, np.stack([a.ravel(), b.ravel()], 1) / np.pi, tri)

    def panel(self, o, u, v, size, holes=(), thick=0.3):
        """A plate from o along the directions u and v with rectangular holes (u0, v0, u1, v1). Its front is where
        u x v points to, the back is 'thick' behind it."""
        o, u, v = (np.asarray(x, float) for x in (o, u, v))
        n = np.cross(u, v)
        lines = []
        for k in (0, 1):
            s = sorted({0.0, float(size[k])} | {float(h[j]) for h in holes for j in (k, k + 2)})
            s = [x for x in s if 0 <= x <= size[k]]
            out = [s[0]]
            for a, b in zip(s, s[1:]):
                m = max(1, round((b - a) / CELL))
                out += [a + (b - a) * j / m for j in range(1, m + 1)]
            lines.append(out)
        us, vs = lines

        def solid(i, j):
            if not (0 <= i < len(us) - 1 and 0 <= j < len(vs) - 1): return False
            a, b = (us[i] + us[i + 1]) / 2, (vs[j] + vs[j + 1]) / 2
            return not any(h[0] < a < h[2] and h[1] < b < h[3] for h in holes)

        for i in range(len(us) - 1):
            for j in range(len(vs) - 1):
                if not solid(i, j): continue
                c = o + u * us[i] + v * vs[j]
                du, dv, back = u * (us[i + 1] - us[i]), v * (vs[j + 1] - vs[j]), -n * thick
                self.quad(c, du, dv, cell=99)
                self.quad(c + back, dv, du, cell=99)
                if not solid(i - 1, j): self.quad(c, dv, back, cell=99)
                if not solid(i + 1, j): self.quad(c + du, back, dv, cell=99)
                if not solid(i, j - 1): self.quad(c, back, du, cell=99)
                if not solid(i, j + 1): self.quad(c + dv, du, back, cell=99)
        return self

    def arrays(self):
        return np.concatenate(self.p), np.concatenate(self.n), np.concatenate(self.t), np.concatenate(self.i)


# Caves ----------------------------------------------------------------------------------------------------------------

class Noise:
    def __init__(self, seed): self.table = np.random.default_rng(seed).random((32, 32, 32)) * 2 - 1

    def one(self, p):
        k = np.floor(p).astype(int)
        f = p - k
        f = f * f * (3 - 2 * f)
        out = 0
        for c in np.ndindex(2, 2, 2):
            w = np.prod(np.where(np.array(c) == 1, f, 1 - f), axis=-1)
            q = (k + np.array(c)) % 32
            out = out + w * self.table[q[..., 0], q[..., 1], q[..., 2]]
        return out

    def __call__(self, p, size, octaves=4):
        out, strength = 0, 1.0
        for o in range(octaves):
            out = out + strength * self.one(np.asarray(p) / size * 2 ** o + 17.3 * o)
            strength *= 0.5
        return out


def smooth_min(a, b, k):
    h = np.clip(0.5 + 0.5 * (b - a) / k, 0, 1)
    return b + (a - b) * h - k * h * (1 - h)


def ellipsoid(p, center, radius):
    q = (p - np.asarray(center, float)) / np.asarray(radius, float)
    return (np.linalg.norm(q, axis=-1) - 1) * min(radius)


def capsule(p, a, b, radius):
    a, b = np.asarray(a, float), np.asarray(b, float)
    t = np.clip(((p - a) @ (b - a)) / ((b - a) @ (b - a)), 0, 1)
    return np.linalg.norm(p - a - t[..., None] * (b - a), axis=-1) - radius


def cone(p, base, height, radius):
    """A stalagmite, or with a negative height one that hangs down. The tip is round."""
    q = p - np.asarray(base, float)
    h = np.clip(q[..., 1] / height, 0, 1)
    r = radius * (1 - h) ** 1.3 + 0.03
    side = np.hypot(q[..., 0], q[..., 2]) - r
    return np.maximum(side * 0.9, np.maximum(-q[..., 1] * np.sign(height) - 1.0, (q[..., 1] - height) * np.sign(height)))


def cave(distance, lo, hi, step):
    """Surface nets: vertices, normals into the air and triangles of the border of distance(p) < 0"""
    lo, hi = np.asarray(lo, float), np.asarray(hi, float)
    size = np.ceil((hi - lo) / step).astype(int) + 1
    grid = np.stack(np.meshgrid(*(np.arange(s) for s in size), indexing='ij'), -1)
    d = distance(lo + grid * step)
    inside = d < 0
    total, count = np.zeros((*(size - 1), 3)), np.zeros(size - 1)
    corners = list(np.ndindex(2, 2, 2))

    def part(a, c): return a[tuple(slice(c[k], size[k] - 1 + c[k]) for k in range(3))]
    for a in corners:
        for k in range(3):
            if a[k]: continue
            b = tuple(x + (j == k) for j, x in enumerate(a))
            da, db = part(d, a), part(d, b)
            cross = (da < 0) != (db < 0)
            t = np.where(cross, da / np.where(cross, da - db, 1), 0)
            for j in range(3): total[..., j] += cross * (a[j] + (t if j == k else 0))
            count += cross
    used = count > 0
    number = np.full(size - 1, -1)
    number[used] = np.arange(used.sum())
    cells = np.argwhere(used)
    pos = lo + (cells + total[used] / count[used][:, None]) * step
    quads = []
    for k in range(3):
        a, b = (k + 1) % 3, (k + 2) % 3
        s0, s1 = [slice(None)] * 3, [slice(None)] * 3
        s0[k], s1[k] = slice(None, -1), slice(1, None)
        e = np.argwhere(inside[tuple(s0)] != inside[tuple(s1)])
        e = e[(e[:, a] > 0) & (e[:, b] > 0) & (e[:, a] < size[a] - 1) & (e[:, b] < size[b] - 1)]
        q = []
        for x, y in ((0, 0), (1, 0), (1, 1), (0, 1)):
            f = e.copy()
            f[:, a] -= x
            f[:, b] -= y
            q.append(number[f[:, 0], f[:, 1], f[:, 2]])
        quads.append(np.stack(q, 1))
    q = np.concatenate(quads)
    tri = np.concatenate([q[:, [0, 1, 2]], q[:, [0, 2, 3]]])
    h = step * 0.5
    normal = -unit(np.stack([distance(pos + h * np.eye(3)[k]) - distance(pos - h * np.eye(3)[k]) for k in range(3)], -1))
    face = np.cross(pos[tri[:, 1]] - pos[tri[:, 0]], pos[tri[:, 2]] - pos[tri[:, 0]])
    flip = (face * normal[tri].sum(1)).sum(1) < 0
    tri[flip] = tri[flip][:, ::-1]
    return pos, normal, tri


# The level file ---------------------------------------------------------------------------------------------------------

def nums(rows): return ' '.join('%.5g' % x for x in np.asarray(rows, float).ravel())


class Level:
    def __init__(self, pictures):
        self.pictures = pictures
        self.geometries, self.nodes, self.lights, self.materials, self.names = [], [], [], set(), set()
        self.triangles = 0

    def unique(self, name):
        if name in self.names: raise ValueError('two nodes have the name ' + name)
        self.names.add(name)

    def geometry(self, name, mesh):
        p, n, t, i = mesh.arrays()
        self.materials.add(mesh.material)
        self.triangles += len(i)
        g = name + 'Shape-lib'

        def source(kind, rows, names):
            return (f'<source id="{g}-{kind}"><float_array id="{g}-{kind}-array" count="{rows.size}">{nums(rows)}</float_array><technique_common>'
                    f'<accessor source="#{g}-{kind}-array" count="{len(rows)}" stride="{len(names)}">' +
                    ''.join(f'<param name="{c}" type="float"/>' for c in names) + '</accessor></technique_common></source>')
        self.geometries.append(
            f'<geometry id="{g}" name="{name}Shape"><mesh>' + source('pos', p, 'XYZ') + source('nrm', n, 'XYZ') + source('tex', t, 'ST') +
            f'<vertices id="{g}-vtx"><input semantic="POSITION" source="#{g}-pos"/></vertices><triangles material="{mesh.material}" count="{len(i)}">'
            f'<input semantic="VERTEX" offset="0" source="#{g}-vtx"/><input semantic="NORMAL" offset="1" source="#{g}-nrm"/>'
            f'<input semantic="TEXCOORD" offset="2" source="#{g}-tex"/><p>' + ' '.join(f'{k} {k} {k}' for k in i.ravel()) + '</p></triangles></mesh></geometry>')
        return f'<instance_geometry url="#{g}"/>'

    def node(self, name, pos=(0, 0, 0), turn=(0, 0, 0), scale=(1, 1, 1), inside=''):
        """turn: degrees around y, then x, then z of the object"""
        self.unique(name)
        rot = ''.join(f'<rotate sid="rotate{a}">{v} {w:.5g}</rotate>' for a, v, w in
                      (('Y', '0 1 0', turn[0]), ('X', '1 0 0', turn[1]), ('Z', '0 0 1', turn[2])) if w)
        self.nodes.append(f'<node id="{name}" name="{name}"><translate sid="translate">{nums(pos)}</translate>{rot}'
                          f'<scale sid="scale">{nums(scale)}</scale>{inside}</node>')

    def mesh(self, name, mesh, collide=True, shadow=True):
        if not mesh.count: return  # A wall that is all hole
        name = ('' if collide else 'nocollide_') + ('' if shadow else 'noshadow_') + name
        self.node(name, inside=self.geometry(name, mesh))

    def area(self, kind, name, lo, hi):
        lo, hi = np.minimum(lo, hi).astype(float), np.maximum(lo, hi).astype(float)
        name = f'_area_{kind}_{name}'
        self.node(name, (lo + hi) / 2, scale=hi - lo, inside=self.geometry(name, Mesh(sorted(self.pictures)[0]).box([-0.5] * 3, [0.5] * 3)))

    def collider(self, name, center, size, turn=(0, 0, 0), material=None):
        name = '_collider_box_' + name
        self.node(name, center, turn, size, self.geometry(name, Mesh(material or sorted(self.pictures)[0]).box([-0.5] * 3, [0.5] * 3)))

    def entity(self, kind, name, pos, turn=0, tilt=0, roll=0): self.node(f'_ref_{kind}_{name}', pos, (turn, tilt, roll))
    def particles(self, kind, name, pos, size=(1, 1, 1), turn=(0, 0, 0)): self.node(f'_ps_{kind}_{name}', pos, turn, size)
    def sound(self, kind, name, pos): self.node(f'_sound_{kind}_{name}', pos)
    def billboard(self, kind, name, pos, size, forward=0.1): self.node(f'_bb_{kind}_{name}', pos, scale=(size, size, forward))

    def lamp(self, name, pos, color, reach, shadow=True, shine=0.6):
        self.lights.append(f'<light id="{name}-lib" name="{name}"><technique_common><point><color sid="color">{nums(color)}</color></point></technique_common></light>')
        self.node(name, pos, scale=(reach, shine, 1 if shadow else 0), inside=f'<instance_light url="#{name}-lib"/>')

    def spot(self, kind, name, pos, target, color, reach, angle, roll=0):
        name = f'{kind}_{name}'
        d = unit(np.asarray(target, float) - np.asarray(pos, float))
        turn = (np.degrees(np.arctan2(-d[0], -d[2])) if np.hypot(d[0], d[2]) > 1e-6 else 0, np.degrees(np.arcsin(d[1])), roll)
        self.lights.append(f'<light id="{name}-lib" name="{name}"><technique_common><spot><color sid="color">{nums(color)}</color>'
                           f'<falloff_angle sid="angle">{angle:g}</falloff_angle></spot></technique_common></light>')
        self.node(name, pos, turn, (reach, 1, 1), f'<instance_light url="#{name}-lib"/>')

    def write(self, path):
        m = sorted(self.materials)
        text = ('<?xml version="1.0" encoding="utf-8"?>\n<COLLADA xmlns="http://www.collada.org/2005/11/COLLADASchema" version="1.4.0">\n'
                '<asset><unit name="meter" meter="1"/><up_axis>Y_UP</up_axis></asset>\n<library_images>' +
                ''.join(f'<image id="{k}-image" name="{k}"><init_from>{self.pictures[k]}</init_from></image>' for k in m) +
                '</library_images>\n<library_materials>' + ''.join(f'<material id="{k}" name="{k}"><instance_effect url="#{k}-fx"/></material>' for k in m) +
                '</library_materials>\n<library_effects>' + ''.join(
                    f'<effect id="{k}-fx" name="{k}"><profile_COMMON><technique sid="standard"><phong><diffuse><texture texture="{k}-image" texcoord="UVSET0"/>'
                    '</diffuse></phong></technique></profile_COMMON></effect>' for k in m) +
                '</library_effects>\n<library_geometries>\n' + '\n'.join(self.geometries) + '\n</library_geometries>\n<library_lights>\n' + '\n'.join(self.lights) +
                '\n</library_lights>\n<library_visual_scenes><visual_scene id="DefaultScene" name="showcase">\n' + '\n'.join(self.nodes) +
                '\n<extra><technique profile="MAYA"><start_time>0</start_time><end_time>1</end_time></technique></extra>\n</visual_scene></library_visual_scenes>\n'
                '<scene><instance_visual_scene url="#DefaultScene"/></scene>\n</COLLADA>\n')
        with open(path, 'w', encoding='utf-8', newline='\n') as f: f.write(text)
