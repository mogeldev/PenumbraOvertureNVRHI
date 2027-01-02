# Test levels

Levels for trying out the renderer and the physics. They have no enemies. They only contain the layout and a few small materials, the models and textures come from your own copy of the game.

| Level | What is in it |
|---|---|
| `showcase` | A walk through six areas with all ray tracing effects: corridor, bath, machine hall, passage, furnace room and cave |
| `test_particles` | Steam, mist, explosions, snow and fire, in rooms with and without lamps |
| `test_water` | Clear water, dark water, acid and puddles |
| `test_plank` | A closed room with planks to hold against the walls |

## Play them

1. Copy everything in `maps` into the folder `maps` of the game.
2. Open **Debug** in the launcher, choose the level and click **Spawn**.

## Change them

The files in `maps` are made by the Python scripts here. `showcase.py` needs NumPy.

```bash
python tools/test-levels/showcase.py <maps folder of the game>
```

`particles.py`, `water.py` and `planks.py` work the same way.
