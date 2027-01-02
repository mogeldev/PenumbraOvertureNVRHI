# Writes the showcase level: showcase.dae, showcase.hps and a few materials.
# usage: python showcase.py <maps folder of the game>
# Everything it shows comes from the game itself, the files only say where it is. Right is +x, the player starts at
# z = 1 and looks to -z. The route is a loop: corridor, bath, machine hall, passage, furnace room, cave, corridor.
import os
import sys
import numpy as np
from meshes import Level, Mesh, Noise, capsule, cave, cone, ellipsoid, smooth_min, unit

OUT = sys.argv[1] if len(sys.argv) > 1 else 'Game/maps'
# The same height everywhere, the game only handles one liquid area well.
WATER = -0.25

# Repeats per meter
REPEAT = {
    'mine_cement_old': 0.4, 'mine_cement_old_dirt': 0.4, 'modern_mine_concrete': 0.35, 'modern_mine_concrete03': 0.35, 'modern_mine_rock02': 0.4,
    'locker_room_walltiles': 0.8, 'locker_room_walltiles_dirty': 0.8, 'locker_room_concrete_dirty': 0.3, 'showcase_tiles': 0.5, 'locker_room_floortiles': 0.5,
    'new_storage_room_brick': 0.4, 'new_storage_room_ceiling': 0.35, 'modern_mine_tile01': 0.8, 'refinery_rust': 0.5, 'refinery_rust2': 0.6,
    'mine_rustymetal': 0.6, 'modern_mine_pipe': 1.0, 'new_storage_grating': 2.0, 'mine_chainfence': 2.6, 'iron_mine_briks': 0.7, 'iron_mine_beams': 0.9,
    'mine_woodenfloor': 0.5, 'refinery_concrete': 0.4, 'new_storage_room_door': 0.4, 'showcase_rock': 0.35, 'ice_cave_water': 0.375,
    'locker_room_dirty_water': 0.3, 'showcase_steel': 0.5, 'sign_exit': 1.0, 'sign_power_room_noarrow': 1.0, 'sign_forbidden': 1.0,
    'sign_lake': 1.0, 'showcase_night': 1.0, 'showcase_puddlewater': 1.0, 'water_cave_rock_glow': 0.35, 'decals_moist04': 1.0, 'decals_moist03': 1.0, 'decals_dirt01': 1.0, 'base_entrance_grunge01': 1.0}
level = Level({k: k + '.jpg' for k in REPEAT})


def M(material): return Mesh(material, REPEAT[material])


X, Y, Z = np.eye(3)


class Room:
    """Walls, floor and ceiling. holes: side -> list of (from, bottom, to, top), 'from' and 'to' are x or z in the world."""

    def __init__(self, name, x, z, h, wall, floor=None, ceiling=None, holes={}, thick=0.3, lower=None, lower_h=0):
        self.name, self.x, self.z, self.h = name, sorted(x), sorted(z), h
        (x0, x1), (z0, z1) = self.x, self.z
        walls = {'left': ((x0, 0, z1), -Z, z1 - z0, lambda a: z1 - a), 'right': ((x1, 0, z0), Z, z1 - z0, lambda a: a - z0),
                 'far': ((x0, 0, z0), X, x1 - x0, lambda a: a - x0), 'near': ((x1, 0, z1), -X, x1 - x0, lambda a: x1 - a)}
        for side, (o, u, size, place) in walls.items():
            cut = []
            for a, b, c, d in holes.get(side, ()):
                p, q = sorted((place(a), place(c)))
                cut.append((p, b, q, d))
            o = np.array(o, float)
            if lower:
                level.mesh(name + side + 'low', M(lower).panel(o, u, Y, (size, lower_h), [(a, b, c, min(d, lower_h)) for a, b, c, d in cut if b < lower_h], thick))
                level.mesh(name + side, M(wall).panel(o + Y * lower_h, u, Y, (size, h - lower_h),
                                                      [(a, max(b - lower_h, 0), c, d - lower_h) for a, b, c, d in cut if d > lower_h], thick))
            else: level.mesh(name + side, M(wall).panel(o, u, Y, (size, h), cut, thick))
        t = thick
        if floor: level.mesh(name + 'floor', M(floor).panel((x0 - t, 0, z0 - t), Z, X, (z1 - z0 + 2 * t, x1 - x0 + 2 * t), self.flat(holes.get('floor', ()), t), 0.3))
        if ceiling:
            cut = [(b, a, d, c) for a, b, c, d in self.flat(holes.get('ceiling', ()), t)]
            level.mesh(name + 'ceiling', M(ceiling).panel((x0 - t, h, z0 - t), X, Z, (x1 - x0 + 2 * t, z1 - z0 + 2 * t), cut, 0.3))

    def flat(self, holes, t):
        """(x0, z0, x1, z1) to the directions of the floor"""
        return [(min(b, d) - self.z[0] + t, min(a, c) - self.x[0] + t, max(b, d) - self.z[0] + t, max(a, c) - self.x[0] + t) for a, b, c, d in holes]


def frame(name, material, axis, at, a, b, top, depth=0.72, width=0.16):
    """Around a passage. axis: the one that the passage goes along, at: its middle, a and b: its sides"""
    m, k, s = M(material), 'xyz'.index(axis), 2 if axis == 'x' else 0

    def part(lo, hi, y0, y1):
        p, q = np.zeros(3), np.zeros(3)
        p[k], q[k], p[s], q[s], p[1], q[1] = at - depth / 2, at + depth / 2, lo, hi, y0, y1
        m.box(p, q, 0.02)
    part(a - width, a + 0.02, 0, top + width)
    part(b - 0.02, b + width, 0, top + width)
    part(a + 0.02, b - 0.02, top - 0.02, top + width)
    level.mesh(name, m)


def decal(name, material, o, u, v): level.mesh(name, M(material).quad(o, u, v, fit=True, cell=99), collide=False, shadow=False)


def puddle(name, x, z, w, d):
    """A flat shape with a wavy outline"""
    rng = np.random.default_rng(sum(map(ord, name)) * 7)
    k, rings = 72, 6
    a = np.arange(k) / k * 2 * np.pi
    r = 1 + sum(rng.uniform(0.1, 0.3) / n * np.sin(n * a + rng.uniform(0, 6.28)) for n in range(2, 7))
    f = np.arange(1, rings + 1) / rings
    px, pz = np.outer(f, r * np.cos(a)).ravel(), np.outer(f, r * np.sin(a)).ravel()
    tex = np.concatenate([[[0.5, 0.5]], np.stack([0.5 + 0.49 * np.outer(f, np.cos(a)).ravel(), 0.5 + 0.49 * np.outer(f, np.sin(a)).ravel()], 1)])
    pos = np.concatenate([[[x, 0.012, z]], np.stack([x + px * w / 2, 0 * px + 0.012, z + pz * d / 2], 1)])
    tri = [[0, 1 + (i + 1) % k, 1 + i] for i in range(k)]
    for j in range(rings - 1):
        for i in range(k):
            o, q = 1 + j * k + i, 1 + j * k + (i + 1) % k
            tri += [[o, q, q + k], [o, q + k, o + k]]
    level.mesh('puddlewater' + name, M('showcase_puddlewater').add(pos, Y, tex, tri), collide=False, shadow=False)



def bright(color, strength): return tuple(x * strength for x in color)


WARM, COLD, MOON, FIRE, RED = (1, 0.8, 0.55), (0.8, 0.95, 1), (0.62, 0.78, 1), (1, 0.5, 0.18), (1, 0.1, 0.06)

# 1. Corridor ------------------------------------------------------------------------------------------------------------
Room('corr', (-2, 2), (3, -10), 3.4, 'mine_cement_old', 'modern_mine_rock02', 'mine_cement_old_dirt', lower='mine_cement_old_dirt', lower_h=1.2,
     holes={'far': [(-1, 0, 1, 2.5)], 'right': [(-5.5, 0, -4.46, 2.14)]})
frame('corrframe', 'mine_rustymetal', 'z', -10.3, -1, 1, 2.5)
trim = M('refinery_concrete')
for s in (-1, 1):
    for z in (1.5, -2, -7.5): trim.box((s * 2, 0, z - 0.2), (s * 1.75, 3.4, z + 0.2), 0.03, skip='-y+y')
for z in (1.5, -2, -7.5): trim.box((-2, 3.1, z - 0.2), (2, 3.4, z + 0.2), 0.03, skip='+y')
level.mesh('corrribs', trim)
pipes = M('modern_mine_pipe')
pipes.pipe([(-1.55, 2.85, 3), (-1.55, 2.85, -10)], 0.1).pipe([(-1.3, 2.95, 3), (-1.3, 2.95, -10)], 0.05).pipe([(-1.78, 2.6, 3), (-1.78, 2.6, -8.6), (-1.78, 0, -8.6)], 0.06)
level.mesh('corrpipes', pipes)
level.entity('modern_mine_flourlight_strong', 'tube1', (0.2, 2.45, -6.9), 90)
level.entity('mine_paraffin_lamp_dynamic', 'carry1', (1.35, 1.0, 0.1))
level.entity('furniture_smalltable01', 'table1', (1.3, 0.0, 0.2), -90)
level.entity('modern_mine_emergency_light', 'em1', (0, 2.72, -9.98), 0, 90)
# The hinge is in front of the wall, and the opening has room for the corner of the door when it turns
level.entity('door_wooden_door', 'cavedoor', (2.07, 1.07, -5), 90)
level.entity('mine_barrel', 'barrel1', (-1.3, 0.56, -9.4))
level.entity('modern_mine_cardboardbox', 'card1', (1.5, 0.3, -8.6), 20)
puddle('p1', 0.3, -3.2, 2.2, 2.6)
puddle('p2', -0.5, -7.2, 1.8, 2.0)
decal('moist1', 'decals_moist04', (-1.99, 0.8, -3), (0, 0, -2.4), (0, 2.4, 0))
decal('signcave', 'sign_lake', (1.985, 1.5, -7.0), (0, 0, 1.3), (0, 0.65, 0))
level.sound('im_water_drip', 'drip1', (0, 3, -3))

# 2. Bath ----------------------------------------------------------------------------------------------------------------
H = 6.0
windows = [(-13.9, 2.0, -15.5, 4.9), (-17.5, 2.0, -19.1, 4.9), (-21.1, 2.0, -22.7, 4.9)]
Room('bath', (-8, 8), (-10.6, -26), H, 'locker_room_concrete_dirty', None, 'modern_mine_concrete', lower='locker_room_walltiles_dirty', lower_h=1.9,
     holes={'near': [(-1, 0, 1, 2.5)], 'far': [(-1.1, 0, 1.1, 2.7)], 'left': windows})
frame('bathframe1', 'mine_rustymetal', 'z', -26.3, -1.1, 1.1, 2.7)
PX, PZ, DEEP = (-3.2, 4.0), (-13.6, -23.4), -1.55
# Polished tiles to look at, normal ones to walk on
size, hole = (16.0, 16.6), [(PZ[1] + 26.3, PX[0] + 8.3, PZ[0] + 26.3, PX[1] + 8.3)]
level.mesh('bathfloor', M('showcase_tiles').panel((-8.3, 0, -26.3), Z, X, (16.0, 16.6), hole, 0.3), collide=False)
level.mesh('nodraw_bathwalk', M('locker_room_floortiles').panel((-8.3, 0, -26.3), Z, X, (16.0, 16.6), hole, 0.3))
pool = M('locker_room_walltiles')
pool.quad((PX[0], DEEP, PZ[1]), (0, 0, PZ[0] - PZ[1]), (PX[1] - PX[0], 0, 0))
pool.quad((PX[0], DEEP, PZ[0]), (0, 0, PZ[1] - PZ[0]), (0, -DEEP, 0)).quad((PX[1], DEEP, PZ[1]), (0, 0, PZ[0] - PZ[1]), (0, -DEEP, 0))
pool.quad((PX[0], DEEP, PZ[1]), (PX[1] - PX[0], 0, 0), (0, -DEEP, 0)).quad((PX[1], DEEP, PZ[0]), (PX[0] - PX[1], 0, 0), (0, -DEEP, 0))
level.mesh('bathpool', pool)
# Wide steps at the near end
steps = M('locker_room_walltiles')
n = 7
for i in range(n): steps.box((-1.6, DEEP, PZ[0] - 0.34 * (i + 1)), (1.6, DEEP * (i + 1) / (n + 1), PZ[0] - 0.34 * i), skip='-y+z')
level.mesh('nocollide_bathsteps', steps)
level.mesh('nodraw_bathramp', M('locker_room_floortiles').quad((-1.6, DEEP, PZ[0] - 0.34 * (n + 1)), (0, -DEEP, 0.34 * (n + 1)), (3.2, 0, 0)))
edge = M('modern_mine_concrete')
for x0, x1, z0, z1 in ((PX[0] - 0.3, PX[0], -23.7, -13.3), (PX[1], PX[1] + 0.3, -23.7, -13.3), (*PX, -23.7, -23.4), (PX[0], -1.6, -13.6, -13.3), (1.6, PX[1], -13.6, -13.3)):
    edge.box((x0, -0.05, z0), (x1, 0.1, z1), 0.025, skip='-y')
level.mesh('bathedge', edge)
level.mesh('waterpool', M('ice_cave_water').quad((PX[0], WATER, PZ[1]), (0, 0, PZ[0] - PZ[1]), (PX[1] - PX[0], 0, 0)), collide=False, shadow=False)
rail = M('showcase_steel')
for x in (-1.75, 1.75): rail.pipe([(x, 0, -13.1), (x, 0.95, -13.1), (x, 0.95, -14.3), (x, -0.5, -16.0)], 0.03, 12)
level.mesh('bathrail', rail)
columns = M('locker_room_walltiles')
for x in (-6.1, 5.4):
    for z in (-13, -16.7, -20.3, -24): columns.box((x - 0.28, 0, z - 0.28), (x + 0.28, H - 0.5, z + 0.28), 0.03, skip='-y+y')
level.mesh('bathcolumns', columns)
beams = M('refinery_concrete')
for x in (-6.1, 5.4): beams.box((x - 0.35, H - 0.5, -26), (x + 0.35, H, -10.6), 0.04, skip='+y-z+z')
for z in (-13, -16.7, -20.3, -24): beams.box((-8, H - 0.4, z - 0.25), (8, H, z + 0.25), 0.03, skip='+y-x+x')
level.mesh('bathbeams', beams)
# Windows: bars that cut the moonlight, and the bright night behind them
bars, glow = M('mine_rustymetal'), M('showcase_night')
for z1, y0, z0, y1 in windows:
    for k in (1, 2, 3): bars.box((-8.2, y0, z0 + (z1 - z0) * k / 4 - 0.025), (-8.14, y1, z0 + (z1 - z0) * k / 4 + 0.025))
    for k in (1, 2, 3): bars.box((-8.21, y0 + (y1 - y0) * k / 4 - 0.03, z0), (-8.13, y0 + (y1 - y0) * k / 4 + 0.03, z1))
    bars.box((-8.1, y0 - 0.08, z0 - 0.1), (-7.85, y0, z1 + 0.1), 0.02)
    glow.quad((-8.45, y0 - 0.5, z1 + 0.5), (0, 0, z0 - z1 - 1), (0, y1 - y0 + 1, 0), cell=99)
level.mesh('bathbars', bars)
level.mesh('bathglow', glow, collide=False, shadow=False)
# Low enough to cross the room above the water, on the water it would make a flat bright patch
level.spot('showcase_moon', 'moon1', (-38, 7.6, -11.8), (-8, 3.4, -18.3), bright(MOON, 2.4), 85, 23)
for n, z in enumerate((-14.9, -22.1)): level.entity('new_storage_lamp', f'bathlamp{n}', (7.96, 2.5, z), -90)
level.lamp('poollamp1', (PX[0] + 0.6, -0.95, -22.6), bright((0.35, 0.9, 0.85), 1.25), 7.5)
level.lamp('poollamp2', (PX[1] - 0.6, -0.95, -22.6), bright((0.35, 0.9, 0.85), 1.25), 7.5)
level.lamp('poollamp3', (0.4, -1.1, -17.2), (0.3, 0.8, 0.8), 6)
level.entity('furniture_locker_room_bench', 'bench1', (6.9, 0.04, -18.5), -90)
level.entity('furniture_handwash_basin', 'basin1', (7.95, 0, -12.2), 180)
level.entity('furniture_handwash_basin', 'basin2', (7.95, 0, -24.8), 180)
level.entity('boat_life_ring', 'ring1', (-4.3, 0.12, -19.6), 20, 90)
level.entity('mine_wood_plank', 'float1', (-1.6, 0.3, -18.5), 40, 90)
level.entity('boat_bucket01', 'bucket1', (-5.0, 0.25, -14.2))
level.entity('furniture_woodchair', 'chair1', (-6.9, 0.02, -24.6), 50)
for n, (x, z) in enumerate(((-2.5, -21.5), (1.5, -18.2))): level.particles('particle_water_mist', f'poolmist{n}', (x, WATER + 0.15, z))
puddle('p3', 1.8, -11.9, 2.4, 1.5)
level.sound('im_water_amb', 'bathwater', (-0.5, 0, -18.5))

# 3. Machine hall --------------------------------------------------------------------------------------------------------
H, FX, FZ = 8.0, 3.6, -33.5
Room('hall', (-9, 9), (-26.6, -50), H, 'new_storage_room_brick', 'modern_mine_tile01', 'new_storage_room_ceiling', lower='modern_mine_concrete03', lower_h=2.4,
     holes={'near': [(-1.1, 0, 1.1, 2.7)], 'right': [(-46.2, 0, -43.8, 2.7)], 'ceiling': [(FX - 1.05, FZ - 1.1, FX + 1.05, FZ + 1.1), (-5.2, -42.6, -1.8, -38.2)]})
frame('hallframe', 'mine_rustymetal', 'x', 9.3, -46.2, -43.8, 2.7)
steel = M('refinery_rust2')
for s in (-1, 1):
    for z in (-30, -35.5, -41, -48.5):
        for a, b in ((-0.22, -0.18), (0.18, 0.22)): steel.box((s * 8.99, 0, z + a), (s * 8.55, H, z + b), skip='-y+y')
        steel.box((s * 8.99, 0, z - 0.18), (s * 8.72, H, z + 0.18), skip='-y+y')
level.mesh('hallcolumns', steel)
steel = M('refinery_rust2')
for z in (-30, -36, -43.6, -48.5):
    steel.box((-9, H - 0.55, z - 0.2), (9, H - 0.5, z + 0.2)).box((-9, H - 0.5, z - 0.03), (9, H, z + 0.03))
level.mesh('hallgirders', steel)
# The shaft with the fan
shaft = M('mine_rustymetal')
for o, u in (((FX - 1.05, H, FZ + 1.1), (0, 0, -2.2)), ((FX + 1.05, H, FZ - 1.1), (0, 0, 2.2)), ((FX - 1.05, H, FZ - 1.1), (2.1, 0, 0)), ((FX + 1.05, H, FZ + 1.1), (-2.1, 0, 0))):
    shaft.panel(o, unit(u), Y, (np.linalg.norm(u), 3.0), (), 0.15)
level.mesh('hallshaft', shaft)
level.entity('refinery_fan', 'fan1', (FX + 0.15, H + 0.35, FZ - 0.05))
level.spot('showcase_moon', 'fanlight', (FX, 15.5, FZ), (FX, 0, FZ), bright((1, 0.9, 0.72), 2.2), 30, 25)
# A skylight with a grating
grate = M('new_storage_grating')
grate.quad((-5.3, H + 0.16, -42.7), (0, 0, 4.6), (3.6, 0, 0)).quad((-5.3, H + 0.15, -42.7), (3.6, 0, 0), (0, 0, 4.6))
level.mesh('hallskygrate', grate, collide=False)
level.spot('showcase_moon', 'skylight', (-1.0, 19, -41.5), (-4.0, 0, -40.0), bright(MOON, 2.2), 40, 26)
glow = M('showcase_night').quad((-6.5, H + 1.6, -44), (5.5, 0, 0), (0, 0, 7), cell=99).quad((FX - 1.2, H + 3.02, FZ - 1.2), (2.4, 0, 0), (0, 0, 2.4), cell=99)
level.mesh('hallglow', glow, collide=False, shadow=False)
# Gallery on the left, with a stair
GY, GX, G0, G1, S0 = 3.1, -6.7, -37.0, -50.0, -31.6
floor = M('new_storage_grating')
floor.quad((-9, GY, G1), (0, 0, G0 - G1), (GX + 9, 0, 0)).quad((-9, GY - 0.02, G1), (GX + 9, 0, 0), (0, 0, G0 - G1))
level.mesh('gallery', floor)
steel, rail = M('refinery_rust2'), M('showcase_steel')
steel.box((GX - 0.06, GY - 0.22, G1), (GX, GY + 0.03, G0)).box((-9, GY - 0.22, G0), (GX, GY + 0.02, G0 + 0.06))
for z in (-38.2, -42, -46, -49.5):
    steel.box((-8.72, GY - 0.2, z - 0.05), (GX - 0.06, GY - 0.03, z + 0.05)).box((GX - 0.14, 0, z - 0.07), (GX, GY - 0.22, z + 0.07))
N = 13
for i in range(N):
    y, z = GY * (i + 1) / N, S0 + (G0 - S0) * i / N
    steel.box((-8.5, y - 0.04, z - 0.46), (-7.1, y, z))
for x in (-8.55, -7.1):
    a, b = np.array([x, -0.1, S0 + 0.1]), np.array([x, GY - 0.05, G0])
    for o, u, v in ((a, b - a, 0.25 * Y), (a + 0.05 * X, 0.25 * Y, b - a)): steel.quad(o, u, v)
    steel.quad(a + 0.25 * Y, b - a, 0.05 * X)
    steel.quad(a, 0.05 * X, b - a)
level.mesh('nocollide_stair', steel)
level.mesh('nodraw_stairwalk', M('modern_mine_tile01').quad((-8.5, 0, S0 + 0.15), (1.4, 0, 0), (0, GY, G0 - S0 - 0.15)))
level.collider('stairside', (-7.07, 1.9, -34.5), (0.06, 3.9, 5.0), material='modern_mine_tile01')
level.collider('galleryrail', (GX - 0.03, GY + 0.55, (G0 + G1) / 2), (0.06, 1.1, G0 - G1), material='modern_mine_tile01')
level.collider('galleryend', (-6.9, GY + 0.55, G0 - 0.03), (0.4, 1.1, 0.06), material='modern_mine_tile01')
for y in (0.55, 1.05): rail.pipe([(GX - 0.03, GY + y, G1), (GX - 0.03, GY + y, G0), (-7.08, GY + y, G0), (-7.08, y, S0)], 0.022, 10)
for z in np.arange(G1 + 0.6, G0, 1.5): rail.pipe([(GX - 0.03, GY, z), (GX - 0.03, GY + 1.05, z)], 0.02, 8)
for t in (0, 0.33, 0.66, 1): rail.pipe([(-7.08, GY * t, S0 + (G0 - S0) * t), (-7.08, GY * t + 1.05, S0 + (G0 - S0) * t)], 0.02, 8)
level.mesh('nocollide_rails', rail)
level.entity('modern_mine_flourlight_strong', 'tube2', (-7.9, 5.9, -45.5))
# A fence with a work lamp behind it
fence, posts = M('mine_chainfence'), M('showcase_steel')
fence.quad((4.6, 0.05, -38.6), (4.4, 0, 0), (0, 2.5, 0)).quad((9.0, 0.05, -38.62), (-4.4, 0, 0), (0, 2.5, 0))
fence.quad((4.6, 0.05, -42.4), (0, 0, 3.8), (0, 2.5, 0)).quad((4.58, 0.05, -38.6), (0, 0, -3.8), (0, 2.5, 0))
level.mesh('hallfence', fence)
for x, z in ((4.6, -38.6), (6.8, -38.6), (8.9, -38.6), (4.6, -40.5), (4.6, -42.4)): posts.pipe([(x, 0, z), (x, 2.62, z)], 0.035, 12)
posts.pipe([(8.9, 2.55, -38.6), (4.6, 2.55, -38.6), (4.6, 2.55, -42.4)], 0.028, 12)
level.mesh('hallposts', posts)
level.entity('modern_mine_roadwork_light', 'work1', (7.5, 1.2, -40.9), 200)
level.entity('modern_mine_crate', 'cagecrate', (7.5, 0.6, -40.9), 12)
level.entity('modern_mine_gas_canister', 'gas1', (5.5, 0, -41.8))
level.entity('modern_mine_gas_canister', 'gas2', (5.95, 0, -41.4), 70)
# The machine
level.entity('modern_mine_machine_on', 'digger', (0.4, 0.12, -44.6))
pipes = M('modern_mine_pipe')
pipes.pipe([(8.2, 0, -28.6), (8.2, 5.2, -28.6), (8.2, 5.2, -49.9)], 0.17, 20).pipe([(7.75, 4.9, -26.7), (7.75, 4.9, -49.9)], 0.09)
pipes.pipe([(-8.3, 0, -28.2), (-8.3, 6.4, -28.2), (-8.3, 6.4, -49.9)], 0.14, 18).pipe([(4.2, 7.1, -26.7), (4.2, 7.1, -31.5), (8.2, 7.1, -31.5), (8.2, 5.2, -31.5)], 0.11)
level.mesh('hallpipes', pipes)
level.particles('particle_steam', 'steam1', (7.75, 4.85, -36.4))
level.particles('particle_steam', 'steam2', (-5.6, 0.1, -47.5))
level.particles('particle_dust_small', 'dust1', (FX, 3.5, FZ), (3, 4, 3))
level.entity('refinery_button', 'switch1', (1.9, 0, -27.2), 180)
level.entity('modern_mine_woodcrate', 'crate1', (-3.6, 0.6, -29.4), 15)
level.entity('modern_mine_woodcrate02', 'crate2', (-5.0, 0.6, -28.5), -8)
level.entity('modern_mine_woodcrate_small', 'crate3', (-3.7, 0.9, -29.3), 40)
level.entity('mine_barrel', 'barrel2', (6.3, 0.56, -28.2))
level.entity('modern_mine_emergency_light', 'em2', (9.0 - 0.02, 3.0, -45), 90, 90)
level.lamp('redlamp1', (8.7, 3.1, -45), RED, 5.5)
decal('signpower', 'sign_power_room_noarrow', (-2.9, 1.6, -26.62), (-1.1, 0, 0), (0, 0.85, 0))
decal('signforbid', 'sign_forbidden', (7.2, 1.3, -38.57), (0.9, 0, 0), (0, 0.9, 0))
decal('hallmoist1', 'decals_moist04', (-3.2, 2.2, -49.98), (3.2, 0, 0), (0, 4, 0))
decal('hallmoist2', 'decals_moist03', (8.98, 2.2, -36.9), (0, 0, 3.0), (0, 3.4, 0))
puddle('p4', 2.6, -31.8, 4.2, 4.2)
puddle('p5', -2.6, -36.2, 3.4, 4.4)
puddle('p6', 6.8, -45.2, 3.0, 2.2)
level.sound('refinery_fan', 'fansound', (FX, H, FZ))
level.sound('mine_steam_loop', 'steamsound', (7.75, 4.9, -36.4))

# 4. Passage, only lit by what comes back from the orange gate -------------------------------------------------------------
Room('pass', (9.6, 16.4), (-43.8, -46.2), 2.7, 'locker_room_concrete_dirty', 'modern_mine_concrete', 'locker_room_concrete_dirty', thick=0.3,
     holes={'left': [(-46.2, 0, -43.8, 2.7)], 'right': [(-46.2, 0, -43.8, 2.7)]})
gate = M('new_storage_room_door').quad((11.2, 0.02, -46.17), (2.6, 0, 0), (0, 2.5, 0), fit=True)
level.mesh('passgate', gate, collide=False)
frame('passframe', 'mine_rustymetal', 'z', -46.25, 11.2, 13.8, 2.5, 0.3, 0.1)
level.entity('iron_mine_searchlight', 'search1', (12.5, 2.35, -43.95), 180, 30)
level.entity('mine_canister', 'canister1', (15.4, 0.5, -44.4))

# 5. Furnace room ----------------------------------------------------------------------------------------------------------
H = 5.0
Room('fire', (17, 31), (-37, -51), H, 'iron_mine_briks', 'refinery_concrete', 'mine_cement_old_dirt',
     holes={'left': [(-46.2, 0, -43.8, 2.7)], 'near': [(23.0, 0, 25.0, 2.5)]})
frame('fireframe1', 'iron_mine_beams', 'x', 16.7, -46.2, -43.8, 2.7)
frame('fireframe2', 'iron_mine_beams', 'z', -36.7, 23, 25, 2.5)
wood = M('iron_mine_beams')
for x in (20.5, 27.5):
    for z in (-40.5, -45): wood.box((x - 0.17, 0, z - 0.17), (x + 0.17, H - 0.3, z + 0.17), 0.02, skip='-y+y')
for z in (-40.5, -45): wood.box((17, H - 0.35, z - 0.18), (31, H, z + 0.18), 0.02, skip='+y-x+x')
level.mesh('firebeams', wood)
level.entity('door_shaft_furnace_on', 'furnace1', (24.2, 0, -49.0))
level.lamp('firelight1', (22.85, 3.25, -48.5), bright(FIRE, 1.35), 12)
level.lamp('firelight2', (25.1, 3.25, -48.5), bright(FIRE, 1.35), 12)
level.entity('mine_paraffin_lamp_smaller', 'firelamp', (18.3, 1.16, -41.5))
level.entity('mine_crate', 'crate5', (19.4, 0.2, -48.4), 25)
level.entity('mine_barrel', 'barrel3', (29.6, 0.56, -42.2))
level.entity('mine_barrel', 'barrel4', (29.9, 0.56, -43.4), 50)
level.entity('mine_barrel', 'barrel5', (18.2, 0.56, -38.3), 20)
level.entity('modern_mine_woodcrate', 'crate6', (29.7, 0.6, -38.5), 30)
level.entity('furniture_woodchair', 'chair2', (22.3, 0.02, -43.3), 120)
level.entity('mine_smalltable', 'table2', (26.3, 0, -42.6), 10)
level.entity('mine_paraffin_lamp_dynamic', 'carry2', (26.3, 1.02, -42.6))
level.entity('kitchen_whiskeybottle', 'bottle1', (26.0, 0.9, -42.4))
level.entity('mine_keg_gunpowder', 'keg1', (18.3, 0.44, -41.5), 0)
level.particles('particle_smoke', 'smoke1', (20.0, 3.9, -48.6))
level.particles('particle_dust_falling', 'dust2', (24, 4.6, -41))
level.sound('refinery_buzz_low', 'firesound', (24.2, 1.5, -48))

# 6. Cave --------------------------------------------------------------------------------------------------------------------
noise, fine = Noise(5), Noise(11)
LAKE, ISLAND, HOLE = (28.5, -20.5), (30.2, -21.5), (30.2, -21.5)
SPIKES = [((21.5, 7.5, -25), -3.6, 0.75), ((22.6, 7.5, -24.2), -2.3, 0.5), ((34.5, 7.5, -16), -4.4, 0.9), ((33.2, 7.5, -14.6), -2.7, 0.55), ((26, 8, -13.2), -3.6, 0.7),
          ((20.2, 7.2, -17.2), -3.0, 0.6), ((36, 7, -24.5), -3.8, 0.8), ((25.2, 8.5, -28.5), -3.6, 0.6), ((30.5, 8, -12.8), -2.4, 0.5),
          ((20.0, -0.6, -23.9), 2.7, 0.7), ((21.0, -0.6, -22.7), 1.5, 0.45), ((35.3, -2.3, -17), 4.0, 0.85), ((34.1, -2.5, -15.6), 3.0, 0.6), ((24.0, -1.8, -14), 2.9, 0.65),
          ((36.0, -2, -25.6), 3.6, 0.8), ((22.9, -2.2, -16.1), 2.5, 0.5), ((32.6, -2.5, -27.6), 3.4, 0.7)]


def rounded(t): return t * t * (3 - 2 * t)


def ground(x, z):
    """Height of the floor"""
    d = np.hypot((x - LAKE[0]) / 8.2, (z - LAKE[1]) / 7.6)
    y = 0.0 - 2.35 * rounded(np.clip((1.12 - d) / 0.55, 0, 1))
    i = np.hypot(x - ISLAND[0], z - ISLAND[1])
    return np.maximum(y, 0.12 - 2.6 * rounded(np.clip((i - 1.1) / 2.2, 0, 1)))


def distance(p):
    """Below 0 in the air"""
    x, y, z = p[..., 0], p[..., 1], p[..., 2]
    d = ellipsoid(p, (28, 1.0, -20.5), (11.0, 7.4, 11.5))
    d = smooth_min(d, ellipsoid(p, (21, 1.2, -15.5), (5.5, 4.6, 5.5)), 1.5)
    for a, b, r in (((24, 1.1, -39), (24, 1.1, -33), 1.75), ((24, 1.1, -33), (25, 1.4, -28), 2.1),
                    ((20, 1.3, -13), (13.5, 1.2, -7.5), 1.9), ((13.5, 1.2, -7.5), (8, 1.1, -5), 1.75), ((8, 1.1, -5), (0, 1.1, -5), 1.6)):
        d = smooth_min(d, capsule(p, a, b, r), 0.8)
    top = (HOLE[0], 20, HOLE[1])
    d = smooth_min(d, capsule(p, (HOLE[0], 7, HOLE[1]), top, 2.3), 1.2)
    # The rough walls end smoothly at the doors
    calm = np.clip(np.minimum(np.hypot(x - 24, z + 37), np.hypot(x - 2.5, z + 5)) / 3.5, 0.12, 1)
    d = d + calm * (noise(p, 4.2, 4) * 0.62 + np.abs(fine(p * [1, 1.8, 1], 1.5, 2)) * 0.2)
    for base, height, radius in SPIKES: d = -smooth_min(-d, cone(p, base, height, radius) + 0.1 * fine(p, 0.9, 2), 0.45)
    low = ground(x, z) + calm * (fine(np.stack([x, 0 * x, z], -1), 2.4, 3) * 0.13) - 0.03
    return -smooth_min(-d, y - low, 0.35)


STEP = 0.32
pos, normal, tri = cave(distance, (2.62, -3.4, -37.18), (41.0, 14.0, 0.5), STEP)
# The picture comes from the side that a triangle faces most. Pieces keep the lists of lights short.
h = 1.2
coarse = np.stack([distance(pos + h * np.eye(3)[k]) - distance(pos - h * np.eye(3)[k]) for k in range(3)], -1)
axis = np.abs(unit(coarse)[tri].sum(1) + 0.3 * normal[tri].sum(1) * -1).argmax(1)
piece = np.floor(pos[tri].mean(1) / [8, 99, 8]).astype(int)
key = piece[:, 0] * 1000 + piece[:, 2]
# Veins that glow under the water and on a few stalagmites
middle = pos[tri].mean(1)
veins = middle[:, 1] < WATER - 0.5
for base, height, radius in SPIKES[9:]:
    veins |= (np.hypot(middle[:, 0] - base[0], middle[:, 2] - base[2]) < radius * 1.3) & (middle[:, 1] < base[1] + height + 0.3)
for n, (k, glowing) in enumerate([(k, g) for k in np.unique(key) for g in (False, True)]):
    m = M('water_cave_rock_glow' if glowing else 'showcase_rock')
    for a in range(3):
        t = tri[(key == k) & (axis == a) & (veins == glowing)]
        if not len(t): continue
        used, index = np.unique(t, return_inverse=True)
        p = pos[used]
        uv = np.stack([p[:, 2] if a == 0 else p[:, 0], p[:, 2] if a == 1 else p[:, 1]], 1) * m.repeat
        m.add(p, normal[used], uv, index.reshape(-1, 3))
    level.mesh(f'cave{n}', m)
level.mesh('waterlake', M('ice_cave_water').quad((18.5, WATER, -32), (0, 0, 22), (21, 0, 0)), collide=False, shadow=False)
level.mesh('caveglow', M('showcase_night').quad((HOLE[0] - 3, 13.6, HOLE[1] - 3), (6, 0, 0), (0, 0, 6), cell=99), collide=False, shadow=False)
level.spot('showcase_moon', 'moon2', (HOLE[0] + 1.5, 24, HOLE[1] + 1.5), (HOLE[0] - 0.4, 0, HOLE[1] - 0.4), bright(MOON, 2.6), 48, 20)
VEINS = (0.08, 0.38, 0.55)
for n, (x, y, z, reach) in enumerate(((34.0, -1.2, -17.0, 8), (24.0, -1.0, -16.2, 7), (33.0, -1.1, -26.3, 7.5), (27.5, -1.7, -19.0, 6.5))):
    level.lamp(f'vein{n}', (x, y, z), VEINS, reach)
# A jetty to the island
jetty, rng = M('mine_woodenfloor'), np.random.default_rng(3)
a, b = np.array([22.2, 0.16, -26.3]), np.array([29.1, 0.22, -22.1])
d = unit(b - a)
side = unit(np.cross(d, Y))
count = int(np.linalg.norm(b - a) / 0.24)


def board(mesh, c, along, across, length, width, high):
    """A turned box, c is the middle of its top"""
    up = unit(np.cross(across, along))
    if up[1] < 0: up = -up
    o = c - along * width / 2 - across * length / 2
    u, v, w = across * length, along * width, -up * high
    if np.dot(np.cross(u, v), up) < 0: u, v = v, u
    mesh.quad(o, u, v, cell=99).quad(o + w, v, u, cell=99)
    for p, q, r in ((o, w, u), (o + v, u, w), (o, v, w), (o + u, w, v)): mesh.quad(p, q, r, cell=99)


for i in range(count):
    c = a + (b - a) * (i + 0.5) / count + side * rng.uniform(-0.05, 0.05) + Y * rng.uniform(-0.008, 0.008)
    board(jetty, c, unit(d + side * rng.uniform(-0.03, 0.03)), side, 1.35 + rng.uniform(-0.08, 0.08), 0.21, 0.045)
level.mesh('nocollide_jetty', jetty)
level.mesh('nodraw_jettywalk', M('mine_woodenfloor').quad(a - d * 0.5 - side * 0.7 - Y * 0.12, side * 1.4, b - a + d + Y * 0.02) if np.cross(side, d)[1] > 0
           else M('mine_woodenfloor').quad(a - d * 0.5 - side * 0.7 - Y * 0.12, b - a + d + Y * 0.02, side * 1.4))
posts = M('iron_mine_beams')
for t in (0.12, 0.42, 0.72):
    for s in (-0.6, 0.6):
        c = a + (b - a) * t + side * s
        posts.box((c[0] - 0.07, -2.8, c[2] - 0.07), (c[0] + 0.07, c[1] + (0.75 if s > 0 else -0.05), c[2] + 0.07), 0.01)
    board(posts, a + (b - a) * t - Y * 0.05, d, side, 1.45, 0.12, 0.12)
level.mesh('jettyposts', posts)
c = a + (b - a) * 0.72 + side * 0.6
level.entity('mine_paraffin_lamp', 'jettylamp', (c[0], c[1] + 1.02, c[2]))
level.entity('items_artefact', 'artefact', (ISLAND[0], 0.95, ISLAND[1]))
stone = M('modern_mine_rock02').box((ISLAND[0] - 0.24, -0.3, ISLAND[1] - 0.24), (ISLAND[0] + 0.24, 0.79, ISLAND[1] + 0.24), 0.03, skip='-y')
level.mesh('altar', stone)
level.particles('particle_snow_falling', 'snow1', (HOLE[0], 8.5, HOLE[1]), (3, 1, 3))
level.particles('particle_water_mist', 'lakemist', (26.5, WATER + 0.2, -17.5))
timber = M('iron_mine_beams')
for z in (-35.2, -32.6):
    for x in (23.05, 24.95): timber.box((x - 0.11, -0.2, z - 0.11), (x + 0.11, 2.55, z + 0.11), 0.015)
    timber.box((22.7, 2.5, z - 0.13), (25.3, 2.76, z + 0.13), 0.015)
for x in (5.5, 9.0):
    zc = -5.0 if x < 8 else -5.3
    for s in (-0.95, 0.95): timber.box((x - 0.11, -0.2, zc + s - 0.11), (x + 0.11, 2.45, zc + s + 0.11), 0.015)
    timber.box((x - 0.13, 2.4, zc - 1.3), (x + 0.13, 2.66, zc + 1.3), 0.015)
level.mesh('timber', timber)
level.entity('mine_paraffin_lamp', 'tunnellamp1', (24, 2.2, -33.6))
level.entity('mine_paraffin_lamp_smaller', 'tunnellamp2', (9.0, 2.1, -5.3))
level.entity('mine_paraffin_lamp', 'shorelamp', (19.6, 0.27, -19.6))
level.entity('modern_mine_woodcrate_small', 'crate7', (26.2, 0.2, -18.5), 30)
level.entity('mine_wood_plank', 'float2', (31.5, 0.2, -17.5), 60, 90)
level.entity('mine_rock02_large', 'rock2', (22.6, 0.1, -27.6), 40)
level.entity('wc_military_box', 'box1', (18.6, 0.75, -16.0), 35, 90)
level.sound('wm_ambience_water', 'caveamb', (28, 1, -20))
level.sound('im_water_drip', 'drip2', (24, 4, -24))

# Areas, sounds and the start ------------------------------------------------------------------------------------------------
level.area('liquid', 'water', (-10, -4, -52), (42, WATER, 4))
ZONES = {
    'zonestart': ((-2, 0, -2.2), (2, 3, 0.2), 'Ray traced light: soft shadows and light that comes back from the walls'),
    'zonebath': ((-3, 0, -13), (3, 3, -11), 'Reflections, light beams and clear water'),
    'zonehall': ((-3, 0, -30), (3, 3, -28), 'Moving shadows in the air, shadows of fences and lit steam. The switch next to the door turns the big lamps off'),
    'zonepass': ((10.5, 0, -46.2), (12.5, 2.7, -43.8), 'The only lamp here shines on the gate. Everything else is light that comes back from it'),
    'zonefire': ((17.5, 0, -46.5), (19.5, 3, -43.5), 'Fire light and smoke. You can carry the lamp on the table'),
    'zonecave': ((22.5, -0.2, -34.5), (25.5, 3, -32.5), 'Moonlight on deep water, with snow and wet rock')}
for k, (lo, hi, text) in ZONES.items(): level.area('script', k, lo, hi)
level.node('_start_link1', (-0.3, 0.1, 1.0))
level.write(os.path.join(OUT, 'showcase.dae'))

lines = '\n'.join(f'\tif(asChild == "{k}") AddSubTitle("{v[2]}", 6);' for k, v in ZONES.items())
calls = '\n'.join(f'\tAddEntityCollideCallback("Enter", "Player", "{k}", "EnterZone");' for k in ZONES)
open(os.path.join(OUT, 'showcase.hps'), 'w', newline='\n').write(f'''// Showcase level, made by tools/test-levels/showcase.py

// Says once what there is to see
void EnterZone(string asParent, string asChild)
{{
{lines}
	RemoveEntityCollideCallback("Enter", "Player", asChild);
}}

// The switch in the machine hall
void UseSwitch(string asEntity)
{{
	bool bOn = GetLocalVar("dark") == 1;
	if(bOn) SetLocalVar("dark", 0);
	else SetLocalVar("dark", 1);
	SetLight3DVisible("fanlight", bOn);
	SetLight3DVisible("skylight", bOn);
	SetLampLit("tube2", bOn, true);
	SetLampLit("work1", bOn, true);
}}

void OnStart()
{{
	GiveItem("flashlight", "item_flashlight.ent", -1);
	GiveItem("glowstick", "item_glowstick.ent", -1);
	GiveItem("flare01", "items_flare.ent", -1);
	GiveItem("flare02", "items_flare.ent", -1);
	CreateLocalVar("dark", 0);
{calls}
	AddEntityCallback("PlayerInteract", "switch1", "UseSwitch");
}}

void OnLoad()
{{
	SetMapGameName("Showcase");
	SetAmbientColor(0.04, 0.045, 0.055);
	SetupLiquidArea("water", 70, 1, 1, "NormalWater", 0.5, 0.65, 1, true);
	// The fire is never still
	for(int i=1; i<=2; i++)
	{{
		SetLight3DFlicker("firelight"+i, 1.05, 0.47, 0.14, 1, 10.5, 0.05, 0.3, "", "", 0.05, 0.25, "", "", true, 0.12, 0.16);
		SetLight3DFlickerActive("firelight"+i, true);
	}}
	// The lamp inside of this model ends up at the start of the level
	SetLight3DVisible("furnace1_pointLight1", false);
	PlayGameMusic("penumbra_music_E1_A6", 0.45, 0.2, true, 0);
}}

void OnUpdate()
{{
}}
''')


def material(name, physics, picture, normal, shine):
    """Pictures of the game with a smoother surface. The name of the physics material says how smooth it is."""
    unit_ = lambda kind, file: f'    <{kind} File="{file}" Compress="false" Type="2D" Mipmaps="true" Wrap="Repeat" AnimMode="None" AnimFrameTime="1" />\n'
    open(os.path.join(OUT, name + '.mat'), 'w', newline='\n').write(
        f'<Material>\n  <Main Type="BumpColorSpecular" PhysicsMaterial="{physics}" UseAlpha="False" DepthTest="True" />\n  <TextureUnits>\n' +
        unit_('Diffuse', picture) + unit_('NMap', normal) + unit_('Illumination', '') + unit_('Specular', shine) + '  </TextureUnits>\n</Material>\n')


def picture(name, rows):
    """A TGA picture, rows have values from 0 to 255 in the order red, green, blue"""
    rows = np.clip(rows, 0, 255).astype(np.uint8)
    h, w = rows.shape[:2]
    with open(os.path.join(OUT, name + '.tga'), 'wb') as f:
        f.write(bytes([0, 0, 2] + [0] * 9 + [w & 255, w >> 8, h & 255, h >> 8, 32, 8]))
        f.write(np.concatenate([rows[..., ::-1], np.full((h, w, 1), 255, np.uint8)], 2).tobytes())


def flat_material(name, kind, physics, file, wrap='ClampToEdge'):
    open(os.path.join(OUT, name + '.mat'), 'w', newline='\n').write(
        f'<Material>\n  <Main Type="{kind}" PhysicsMaterial="{physics}" UseAlpha="False" DepthTest="True" />\n  <TextureUnits>\n'
        f'    <Diffuse File="{file}" Compress="false" Type="2D" Mipmaps="true" Wrap="{wrap}" AnimMode="None" AnimFrameTime="1" />\n  </TextureUnits>\n</Material>\n')


# Flat, so the wet floor reflects clearly. The joints still show because they have less shine.
picture('showcase_flat', np.full((8, 8, 3), (128, 128, 255)))
picture('showcase_night', np.full((8, 8, 3), (92, 122, 165)))
v, u = np.mgrid[0:128, 0:128] / 63.5 - 1
deep = np.clip((1 - np.hypot(u, v)) / 0.35, 0, 1)[..., None]
picture('showcase_puddlewater', 255 - deep * (255 - np.array([176, 166, 150])))
material('showcase_tiles', 'Glass', 'locker_room_floortiles.jpg', 'showcase_flat.tga', 'locker_room_floortiles_spec.jpg')
# The shine of the original rock is in large spots
material('showcase_rock', 'Rock', 'water_cave_rock.jpg', 'water_cave_rock_bump.tga', 'water_cave_tunnelwall_spec.jpg')
material('showcase_steel', 'Metal', 'modern_mine_bluemetal.jpg', 'modern_mine_bluemetal_bump.jpg', 'modern_mine_bluemetal_spec.jpg')
flat_material('showcase_night', 'Flat', 'Generic_Hard', 'showcase_night.tga')
flat_material('showcase_puddlewater', 'Modulative', 'NormalWater', 'showcase_puddlewater.tga')
# Like the spotlights of the game, but this one has shadows and therefore beams
open(os.path.join(OUT, 'showcase_moon.lnt'), 'w', newline='\n').write('''<LIGHTENTITY>
	<MAIN
		ProjectionImage ="base_entrance_spotlight.tga"
		Aspect = "1"
		FalloffImage = "mine_grate_falloff"
		CastsShadows = "true"
		NearClipPlane = "0.1"
		Specular = "0.6"
	/>
</LIGHTENTITY>
''')
print(f'{len(level.geometries)} shapes with {level.triangles} triangles, {len(level.nodes)} nodes, {len(level.lights)} own lamps, '
      f'{os.path.getsize(os.path.join(OUT, "showcase.dae")) // 1024} KB')
