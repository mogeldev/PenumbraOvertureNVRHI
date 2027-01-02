# usage: python water.py <maps folder of the game>
# Writes the test level test_water.dae and .hps: a corridor with 3 rooms with water on each side.
# Right is +x, the player starts at z = 0 and looks to -z. The water is at the same height everywhere, because the game
# only handles one liquid area well: every area turns the underwater effect and the floating of the others off.
import os
import sys
OUT = os.path.join(sys.argv[1] if len(sys.argv) > 1 else 'Game/maps', 'test_water')
H, CELL, WATER, DEEP = 4.0, 2.0, -0.15, -2.2
# material: picture, repeats per meter
TEX = {'brick': ('iron_mine_briks', 0.5), 'ground': ('iron_mine_ground', 0.5), 'ceiling': ('mine_cement_old', 0.5),
       'beam': ('iron_mine_beams', 0.5), 'tiles': ('locker_room_floortiles', 0.4), 'ice': ('ice_cave_water', 0.375),
       'dark': ('ice_cave_darkwater', 0.375), 'acid': ('water_cave_acid', 0.25), 'dirty': ('locker_room_dirty_water', 0)}
TGA = ('dark', 'acid')
geoms, nodes, lights = [], [], []


def nums(rows): return ' '.join('%g' % x for r in rows for x in r)


def source(i, rows, names):
    n = len(names)
    return (f'<source id="{i}"><float_array id="{i}-array" count="{len(rows)*n}">{nums(rows)}</float_array><technique_common>'
            f'<accessor source="#{i}-array" count="{len(rows)}" stride="{n}">' + ''.join(f'<param name="{c}" type="float"/>' for c in names) +
            '</accessor></technique_common></source>')


def geometry(name, mat, patches):
    """Every patch is a corner and two sides u and v, it is seen from where u x v points to."""
    pos, nrm, tex, tri = [], [], [], []
    repeat = TEX[mat][1]
    for o, u, v in patches:
        n = [u[1]*v[2] - u[2]*v[1], u[2]*v[0] - u[0]*v[2], u[0]*v[1] - u[1]*v[0]]
        length = sum(x*x for x in n) ** 0.5
        n = [x / length for x in n]
        nu, nv = (max(1, int(sum(x*x for x in s) ** 0.5 / CELL + 0.5)) for s in (u, v))
        first = len(pos)
        for j in range(nv + 1):
            for i in range(nu + 1):
                p = [o[k] + u[k]*i/nu + v[k]*j/nv for k in range(3)]
                pos.append(p)
                nrm.append(n)
                if repeat == 0: tex.append((i / nu, j / nv))
                elif abs(n[1]) > 0.5: tex.append((p[0]*repeat, p[2]*repeat))
                else: tex.append((p[2 if abs(n[0]) > 0.5 else 0]*repeat, p[1]*repeat))
        for j in range(nv):
            for i in range(nu):
                a = first + j*(nu + 1) + i
                tri += [a, a + 1, a + nu + 2, a, a + nu + 2, a + nu + 1]
    g = name + 'Shape-lib'
    geoms.append(f'<geometry id="{g}" name="{name}Shape"><mesh>' + source(g + '-pos', pos, 'XYZ') + source(g + '-nrm', nrm, 'XYZ') +
                 source(g + '-tex', tex, 'ST') + f'<vertices id="{g}-vtx"><input semantic="POSITION" source="#{g}-pos"/></vertices>'
                 f'<triangles material="{mat}" count="{len(tri)//3}"><input semantic="VERTEX" offset="0" source="#{g}-vtx"/>'
                 f'<input semantic="NORMAL" offset="1" source="#{g}-nrm"/><input semantic="TEXCOORD" offset="2" source="#{g}-tex"/>'
                 '<p>' + ' '.join(f'{i} {i} {i}' for i in tri) + '</p></triangles></mesh></geometry>')
    return f'<instance_geometry url="#{g}"/>'


def node(name, pos=(0, 0, 0), scale=(1, 1, 1), inside=''):
    nodes.append(f'<node id="{name}" name="{name}"><translate sid="translate">{nums([pos])}</translate>'
                 f'<scale sid="scale">{nums([scale])}</scale>{inside}</node>')


def sides(lo, hi):
    out = []
    for axis in range(3):
        a, b = (axis + 1) % 3, (axis + 2) % 3
        for side in (0, 1):
            u, v = [0, 0, 0], [0, 0, 0]
            p, q = (a, b) if side else (b, a)
            u[p], v[q] = hi[p] - lo[p], hi[q] - lo[q]
            o = list(lo)
            if side: o[axis] = hi[axis]
            out.append((o, u, v))
    return out


def box(name, mat, x, y, z):
    x, y, z = sorted(x), sorted(y), sorted(z)
    node(name, inside=geometry(name, mat, sides((x[0], y[0], z[0]), (x[1], y[1], z[1]))))


def ground(name, mat, a, b, z):
    """A surface to look at from above, from a to b (x and height)"""
    a, b = sorted((a, b))
    z = sorted(z)
    node(name, inside=geometry(name, mat, [((a[0], a[1], z[0]), (0, 0, z[1] - z[0]), (b[0] - a[0], b[1] - a[1], 0))]))


def water(name, mat, x, z, y=WATER): ground('nocollide_noshadow_' + name, mat, (x[0], y), (x[1], y), z)


def lamp(name, pos, color, reach):
    lights.append(f'<light id="{name}-lib" name="{name}"><technique_common><point><color sid="color">{nums([color])}</color></point></technique_common></light>')
    node(name, pos, (reach, 1, 1), f'<instance_light url="#{name}-lib"/>')


centers = [-6 - 8.3*r for r in range(3)]
end = -2 - 8.3*3
LOW = DEEP - 0.3
box('floor', 'ground', (-3.5, 3.5), (-0.3, 0), (end, 2.3))
box('ceiling1', 'ceiling', (-10.6, 10.6), (H, H + 0.3), (end, 2.3))
box('wallstart', 'brick', (-2.3, 2.3), (0, H), (2, 2.3))
box('wallend', 'brick', (-2, 2), (0, H), (end, end + 0.3))
for s, side in ((1, 'r'), (-1, 'l')):
    box('wallout' + side, 'brick', (10.3*s, 10.6*s), (LOW, H), (end, -1.7))
    box('wallfront' + side, 'brick', (2*s, 10.3*s), (LOW, H), (-2, -1.7))
    box('wallcorner' + side, 'brick', (2*s, 2.3*s), (0, H), (-1.7, 2))
    last = -2
    for r, c in enumerate(centers):
        box(f'wallin{side}{r}', 'brick', (2*s, 2.3*s), (0, H), (c + 1.5, last))
        box(f'wallover{side}{r}', 'brick', (2*s, 2.3*s), (2.8, H), (c - 1.5, c + 1.5))
        box(f'wallback{side}{r}', 'brick', (2*s, 10.3*s), (LOW, H), (c - 4.3, c - 4))
        last = c - 1.5
        box(f'wallin{side}{r}b', 'brick', (2*s, 2.3*s), (0, H), (c - 4, last))
        last = c - 4.3


def pool(name, mat, s, c):
    """Gets deeper away from the door, with a path next to the deep part"""
    z = (c - 3, c + 4)
    ground('ramp' + name, 'tiles', (3.5*s, 0), (9*s, DEEP), z)
    ground('bottom' + name, 'tiles', (9*s, DEEP), (10.3*s, DEEP), z)
    box('path' + name, 'tiles', (3.5*s, 10.3*s), (LOW, 0), (c - 4, c - 3))
    water('water' + name, mat, (3.7*s, 10.3*s), z)
    # Straight edges through the surface in shallow, medium and deep water
    for n, x in enumerate((5, 6.8, 8.6)):
        box(f'post{name}{n}', 'beam', ((x - 0.12)*s, (x + 0.12)*s), (LOW, 0.9), (c + 1.88, c + 2.12))


WHITE, WARM, RED, BLUE = (0.9, 0.9, 0.9), (1, 0.75, 0.45), (1, 0.12, 0.08), (0.15, 0.25, 1)
lamp('lampstart', (0, 3.2, 0.5), WARM, 5)
# Row 1: clear water, right with a lamp, left dark for the flashlight
pool('clear', 'ice', 1, centers[0])
lamp('lampclear', (7.5, 3.2, centers[0] + 1), WARM, 10)
pool('night', 'ice', -1, centers[0])
# Row 2: right acid, left dark water
pool('acid', 'acid', 1, centers[1])
lamp('lampacid', (7.5, 3.2, centers[1] + 1), WHITE, 10)
pool('dark', 'dark', -1, centers[1])
lamp('lampdark', (-7.5, 3.2, centers[1] + 1), WHITE, 10)
# Row 3: right puddles on the floor and a thin layer of acid, left clear water with things that float
c = centers[2]
box('floorpuddle', 'ground', (3.5, 6.5), (LOW, 0), (c - 4, c + 4))
box('floorthin', 'ground', (6.5, 10.3), (LOW, -0.25), (c - 4, c + 4))
water('puddle1', 'dirty', (4, 5.8), (c + 0.6, c + 2.6), 0.01)
water('puddle2', 'dirty', (4.4, 5.6), (c - 2, c - 0.8), 0.01)
water('thin', 'acid', (6.5, 10.3), (c - 4, c + 4))
lamp('lamppuddle', (7, 3.2, c), WHITE, 10)
pool('float', 'ice', -1, c)
lamp('lampred', (-6, 2.2, c + 3.4), RED, 9)
lamp('lampblue', (-8.5, 2.2, c - 3.4), BLUE, 9)
# The mine crate is too heavy for this water and lies on the ground
for name, x, z in (('mine_barrel_barrel1', -8.2, 0.6), ('mine_crate_crate1', -7.2, -1.6), ('mine_wood_plank_plank1', -6.4, 0.2),
                   ('modern_mine_woodcrate_small_box1', -9.2, -0.9)):
    node('_ref_' + name, (x, 0.8, c + z))
# Things to throw in
for n, x in enumerate((2.8, 3.1)):
    node(f'_ref_mine_rock01_small_rock{n}', (x, 0.3, centers[0] + 2.4))
node('_area_liquid_water', (0, (WATER + LOW)/2, end/2), (21, WATER - LOW, -end + 1),
     geometry('_area_liquid_water', 'brick', sides((-0.5,)*3, (0.5,)*3)))
node('_start_link1', (0, 0.2, 0.5))

images = ''.join(f'<image id="{k}-image" name="{k}"><init_from>{v[0]}.{"tga" if k in TGA else "jpg"}</init_from></image>' for k, v in TEX.items())
effects = ''.join(f'<effect id="{k}-fx" name="{k}"><profile_COMMON><technique sid="standard"><phong><diffuse><texture texture="{k}-image" texcoord="UVSET0"/>'
                  '</diffuse></phong></technique></profile_COMMON></effect>' for k in TEX)
materials = ''.join(f'<material id="{k}" name="{k}"><instance_effect url="#{k}-fx"/></material>' for k in TEX)
open(OUT + '.dae', 'w', newline='\n').write(
    '<?xml version="1.0" encoding="utf-8"?>\n<COLLADA xmlns="http://www.collada.org/2005/11/COLLADASchema" version="1.4.0">\n'
    '<asset><unit name="meter" meter="1"/><up_axis>Y_UP</up_axis></asset>\n'
    f'<library_images>{images}</library_images>\n<library_materials>{materials}</library_materials>\n<library_effects>{effects}</library_effects>\n'
    '<library_geometries>\n' + '\n'.join(geoms) + '\n</library_geometries>\n<library_lights>\n' + '\n'.join(lights) + '\n</library_lights>\n'
    '<library_visual_scenes><visual_scene id="DefaultScene" name="test_water">\n' + '\n'.join(nodes) +
    '\n<extra><technique profile="MAYA"><start_time>0</start_time><end_time>1</end_time></technique></extra>\n</visual_scene></library_visual_scenes>\n'
    '<scene><instance_visual_scene url="#DefaultScene"/></scene>\n</COLLADA>\n')
open(OUT + '.hps', 'w', newline='\n').write('''// Test level for water, made by tools/test-levels/water.py
void OnStart()
{
	GiveItem("flashlight", "item_flashlight.ent", -1);
	GiveItem("glowstick", "item_glowstick.ent", -1);
	GiveItem("flare01", "items_flare.ent", -1);
}

void OnLoad()
{
	SetAmbientColor(0.05, 0.05, 0.05);
	// The same as in the ice cave
	SetupLiquidArea("water", 70, 1, 1, "NormalWater", 0.5, 0.65, 1, true);
}

void OnUpdate()
{
}
''')
print('written', len(geoms), 'shapes,', len(nodes), 'nodes,', len(lights), 'lamps,', os.path.getsize(OUT + '.dae') // 1024, 'KB')
