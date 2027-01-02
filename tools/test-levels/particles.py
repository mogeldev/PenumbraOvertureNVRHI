# usage: python particles.py <maps folder of the game>
# Writes the test level test_particles.dae and .hps: a corridor with 4 rooms on each side.
# Only new files, nothing of the game is changed. Right is +x, the player starts at z = 0 and looks to -z.
import os
import sys
OUT = os.path.join(sys.argv[1] if len(sys.argv) > 1 else 'Game/maps', 'test_particles')
H, CELL = 4.0, 2.0
TEX = {'brick': 'iron_mine_briks', 'ground': 'iron_mine_ground', 'ceiling': 'mine_cement_old', 'beam': 'iron_mine_beams'}
geoms, nodes, lights = [], [], []


def nums(rows): return ' '.join('%g' % x for r in rows for x in r)


def source(i, rows, names):
    n = len(names)
    return (f'<source id="{i}"><float_array id="{i}-array" count="{len(rows)*n}">{nums(rows)}</float_array><technique_common>'
            f'<accessor source="#{i}-array" count="{len(rows)}" stride="{n}">' + ''.join(f'<param name="{c}" type="float"/>' for c in names) +
            '</accessor></technique_common></source>')


def geometry(name, mat, lo, hi):
    pos, nrm, tex, tri = [], [], [], []
    for axis in range(3):
        for side in (0, 1):
            # u x v points out of the box
            u, v = ((axis + 1) % 3, (axis + 2) % 3) if side else ((axis + 2) % 3, (axis + 1) % 3)
            nu, nv = (max(1, int((hi[a] - lo[a]) / CELL + 0.5)) for a in (u, v))
            first = len(pos)
            normal = [0, 0, 0]
            normal[axis] = 1 if side else -1
            for j in range(nv + 1):
                for i in range(nu + 1):
                    p = [0, 0, 0]
                    p[axis] = (hi if side else lo)[axis]
                    p[u] = lo[u] + (hi[u] - lo[u]) * i / nu
                    p[v] = lo[v] + (hi[v] - lo[v]) * j / nv
                    pos.append(p)
                    nrm.append(normal)
                    # upright on walls
                    a, b = (p[0], p[2]) if axis == 1 else (p[2 if axis == 0 else 0], p[1])
                    tex.append((a / 2, b / 2))
            for j in range(nv):
                for i in range(nu):
                    a = first + j * (nu + 1) + i
                    tri += [a, a + 1, a + nu + 2, a, a + nu + 2, a + nu + 1]
    g = name + 'Shape-lib'
    geoms.append(f'<geometry id="{g}" name="{name}Shape"><mesh>' + source(g + '-pos', pos, 'XYZ') + source(g + '-nrm', nrm, 'XYZ') +
                 source(g + '-tex', tex, 'ST') + f'<vertices id="{g}-vtx"><input semantic="POSITION" source="#{g}-pos"/></vertices>'
                 f'<triangles material="{mat}" count="{len(tri)//3}"><input semantic="VERTEX" offset="0" source="#{g}-vtx"/>'
                 f'<input semantic="NORMAL" offset="1" source="#{g}-nrm"/><input semantic="TEXCOORD" offset="2" source="#{g}-tex"/>'
                 '<p>' + ' '.join(f'{i} {i} {i}' for i in tri) + '</p></triangles></mesh></geometry>')
    return g


def node(name, pos=(0, 0, 0), scale=(1, 1, 1), inside=''):
    nodes.append(f'<node id="{name}" name="{name}"><translate sid="translate">{nums([pos])}</translate>'
                 f'<scale sid="scale">{nums([scale])}</scale>{inside}</node>')


def box(name, mat, lo, hi): node(name, inside=f'<instance_geometry url="#{geometry(name, mat, lo, hi)}"/>')


def area(name, pos, size):
    g = geometry('_area_script_' + name, 'brick', (-0.5,) * 3, (0.5,) * 3)
    node('_area_script_' + name, pos, size, f'<instance_geometry url="#{g}"/>')


def lamp(name, pos, color, reach):
    lights.append(f'<light id="{name}-lib" name="{name}"><technique_common><point><color sid="color">{nums([color])}</color></point></technique_common></light>')
    node(name, pos, (reach, 1, 1), f'<instance_light url="#{name}-lib"/>')


def particles(kind, name, pos): node(f'_ps_{kind}_{name}', pos)


centers = [-6 - 8.3 * r for r in range(4)]
end = -2 - 8.3 * 4
box('floor1', 'ground', (-10.6, -0.3, end), (10.6, 0, 2.3))
box('ceiling1', 'ceiling', (-10.6, H, end), (10.6, H + 0.3, 2.3))
box('wallstart', 'brick', (-2.3, 0, 2), (2.3, H, 2.3))
box('wallend', 'brick', (-2, 0, end), (2, H, end + 0.3))
for s, side in ((1, 'r'), (-1, 'l')):
    def X(a, b): return (min(a * s, b * s), max(a * s, b * s))
    def wall(name, x, y, z): box(name, 'brick', (x[0], y[0], z[0]), (x[1], y[1], z[1]))
    wall('wallout' + side, X(10.3, 10.6), (0, H), (end, -1.7))
    wall('wallfront' + side, X(2.3, 10.3), (0, H), (-2, -1.7))
    last = 2
    for r, c in enumerate(centers):
        wall(f'wallin{side}{r}', X(2, 2.3), (0, H), (c + 1.2, last))
        wall(f'wallover{side}{r}', X(2, 2.3), (2.6, H), (c - 1.2, c + 1.2))
        wall(f'wallback{side}{r}', X(2.3, 10.3), (0, H), (c - 4.3, c - 4))
        last = c - 1.2
    wall(f'wallin{side}4', X(2, 2.3), (0, H), (end, last))

WHITE, WARM, RED, BLUE = (0.9, 0.9, 0.9), (1, 0.75, 0.45), (1, 0.12, 0.08), (0.15, 0.25, 1)
lamp('lampstart', (0, 3.2, 0.5), WARM, 4)
# Row 1: steam, right with a lamp, left dark
particles('particle_steam', 'steamr', (6.3, 0.4, centers[0]))
lamp('lampsteam', (7.5, 3.3, centers[0] + 1.5), WARM, 9)
particles('particle_steam', 'steaml', (-6.3, 0.4, centers[0]))
# Row 2: right between a red and a blue lamp, left thick mist with the shadows of posts
particles('particle_steam', 'steamcolor', (6.3, 0.4, centers[1]))
lamp('lampred', (6.3, 2, centers[1] + 3.2), RED, 8)
lamp('lampblue', (6.3, 2, centers[1] - 3.2), BLUE, 8)
particles('particle_mist_thick', 'mistl', (-6.3, 0.6, centers[1]))
lamp('lampmist', (-9.6, 2, centers[1]), WHITE, 10)
for n in range(3):
    z = centers[1] + (n - 1) * 1.1
    box(f'post{n}', 'beam', (-8.7, 0, z - 0.15), (-8.4, H, z + 0.15))
# Row 3: explosions from the script, right with a lamp, left dark
area('explor', (6.3, 1, centers[2]), (0.5, 0.5, 0.5))
area('explol', (-6.3, 1, centers[2]), (0.5, 0.5, 0.5))
lamp('lampexplo', (8.5, 3.3, centers[2] + 2), WARM, 9)
# Row 4: right falling snow with a lamp, left fire, which has light of its own
particles('particle_snow_falling_small', 'snowr', (6.3, 3.6, centers[3]))
lamp('lampsnow', (8.5, 3, centers[3] + 2), WHITE, 9)
particles('particle_fire01', 'firel', (-6.3, 0.3, centers[3]))
# Something to push around that casts shadows
for n, (x, z) in enumerate(((8.6, centers[0] - 2.5), (8.6, centers[2] - 2.5), (-4.2, centers[1] - 2.6))):
    node(f'_ref_mine_barrel_barrel{n}', (x, 0.6, z))
node('_start_link1', (0, 0.2, 0.5))

images = ''.join(f'<image id="{k}-image" name="{k}"><init_from>{v}.jpg</init_from></image>' for k, v in TEX.items())
effects = ''.join(f'<effect id="{k}-fx" name="{k}"><profile_COMMON><technique sid="standard"><phong><diffuse><texture texture="{k}-image" texcoord="UVSET0"/>'
                  '</diffuse></phong></technique></profile_COMMON></effect>' for k in TEX)
materials = ''.join(f'<material id="{k}" name="{k}"><instance_effect url="#{k}-fx"/></material>' for k in TEX)
open(OUT + '.dae', 'w', newline='\n').write(
    '<?xml version="1.0" encoding="utf-8"?>\n<COLLADA xmlns="http://www.collada.org/2005/11/COLLADASchema" version="1.4.0">\n'
    '<asset><unit name="meter" meter="1"/><up_axis>Y_UP</up_axis></asset>\n'
    f'<library_images>{images}</library_images>\n<library_materials>{materials}</library_materials>\n<library_effects>{effects}</library_effects>\n'
    '<library_geometries>\n' + '\n'.join(geoms) + '\n</library_geometries>\n<library_lights>\n' + '\n'.join(lights) + '\n</library_lights>\n'
    '<library_visual_scenes><visual_scene id="DefaultScene" name="test_particles">\n' + '\n'.join(nodes) +
    '\n<extra><technique profile="MAYA"><start_time>0</start_time><end_time>1</end_time></technique></extra>\n</visual_scene></library_visual_scenes>\n'
    '<scene><instance_visual_scene url="#DefaultScene"/></scene>\n</COLLADA>\n')
open(OUT + '.hps', 'w', newline='\n').write('''// Test level for lit particles, made by tools/test-levels/particles.py
void Explode(string asTimer)
{
	CreateParticleSystem("explor", "particle_expl_tnt", "explor", 1,1,1);
	CreateParticleSystem("explol", "particle_expl_tnt", "explol", 1,1,1);
	if(asTimer == "exploA") CreateTimer("exploB", 6, "Explode", false);
	else CreateTimer("exploA", 6, "Explode", false);
	DestroyTimer(asTimer);
}

void OnStart()
{
	GiveItem("flashlight", "item_flashlight.ent", -1);
	GiveItem("glowstick", "item_glowstick.ent", -1);
	GiveItem("flare01", "items_flare.ent", -1);
	CreateTimer("exploA", 2, "Explode", false);
}

void OnLoad()
{
	SetAmbientColor(0.05, 0.05, 0.05);
}

void OnUpdate()
{
}
''')
print('written', len(geoms), 'shapes,', len(nodes), 'nodes,', len(lights), 'lamps,', os.path.getsize(OUT + '.dae') // 1024, 'KB')
