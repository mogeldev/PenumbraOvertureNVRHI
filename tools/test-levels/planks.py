# usage: python planks.py <maps folder of the game>
# Writes the test level test_plank.dae and .hps: a closed room with 4 planks near the walls. Uses the functions of particles.py.
import os
import sys
t = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'particles.py'), encoding='utf-8').read()
exec(t[:t.index('centers = [')])
OUT = os.path.join(sys.argv[1] if len(sys.argv) > 1 else 'Game/maps', 'test_plank')
R = 5.0
box('floor1', 'ground', (-R - 0.3, -0.3, -R - 0.3), (R + 0.3, 0, R + 0.3))
box('ceiling1', 'ceiling', (-R - 0.3, H, -R - 0.3), (R + 0.3, H + 0.3, R + 0.3))
for s, n in ((1, 'r'), (-1, 'l')):
    x, z = sorted((R * s, (R + 0.3) * s)), sorted((R * s, (R + 0.3) * s))
    box('wallx' + n, 'brick', (x[0], 0, -R - 0.3), (x[1], H, R + 0.3))
    box('wallz' + n, 'brick', (-R, 0, z[0]), (R, H, z[1]))
lamp('lamp1', (0, 3.2, 0), (1, 0.75, 0.45), 12)
for i, (x, z, a) in enumerate(((3, -1, 0), (3, 3.6, 0), (-3, -1.5, 30), (-2.5, 3, 90))):
    n = f'_ref_mine_wood_plank_plank{i + 1}'
    nodes.append(f'<node id="{n}" name="{n}"><translate sid="translate">{x} 0.15 {z}</translate><rotate sid="rotateZ">0 0 1 0</rotate>'
                 f'<rotate sid="rotateY">0 1 0 {a}</rotate><rotate sid="rotateX">1 0 0 -90</rotate></node>')
node('_start_link1', (0, 0.2, 0))
exec(t[t.index("images = ''"):t.index("open(OUT + '.hps'")])
open(OUT + '.hps', 'w', newline='\n').write('// Test level for held planks, made by tools/test-levels/planks.py\nvoid OnStart()\n{\n}\n\nvoid OnLoad()\n{\n\tSetAmbientColor(0.2, 0.2, 0.2);\n}\n\nvoid OnUpdate()\n{\n}\n')
print('level written')
