# Ray Tracing

The Vulkan backend can light the solid objects with rays. This is the base for later effects, not a new look: the picture is meant to be the same as without rays, so that every difference is a mistake that can be found.

## Try it

It needs the Vulkan backend and a GPU with `VK_KHR_ray_query`, for example a GeForce RTX. Everything else falls back to the normal lighting.

| What | `settings.cfg`, section `Graphics` | Environment variable |
|---|---|---|
| Vulkan backend | `RenderBackend="Vulkan"` | `PENUMBRA_RENDER_BACKEND=Vulkan` |
| Ray tracing | `RayTracing="true"` | `PENUMBRA_RAYTRACING=1` |
| Write all lights to `hpl.log` | | `PENUMBRA_LIGHT_TRACE=1` |

The log says `Ray tracing: on` or the reason why it is not possible. The list of lights works with every backend. It is written when a level starts and when lights are added or removed.

## Light sources

`cLightDefinition` in `Graphics/LightDefinition.h` is the only place that says what a light is. It has all values in world space, and renderers need nothing else from `iLight3D`. `RayLights.glsl` has the same for shaders.

| Source in the game | With rays |
|---|---|
| Point light | Light |
| Spotlight, also the flashlight | Light with a projection map |
| Ambient color, multiplied by the color of the sector | Part of every object, not a light |
| Illumination map of a material | Only brightens its own surface, drawn by the normal renderer |
| Billboards, halos, beams, particles, fog, sky box | Only pictures, they give no light |

### Which lights are on

A light is on if it is visible, has a range above 0 and a color that is not black. A spotlight also needs a projection map. `CollectLights` returns all lights of the world that are on:

- Also the ones that the camera does not see, because rays can reach them.
- In the order in which they were created, so it stays the same from frame to frame.
- Without a limit. The normal renderer draws at most 30 lights.

### How much light arrives

For a surface with the color `diffuse` and the normal `N`, the direction to the light `L` and the half vector `H` between `L` and the direction to the camera:

```
d         = distance / range                         no light if d >= 1
falloff   = falloffMap(d * d)                        the square, not d
p         = worldToProjection * position             spotlights only, no light if p.z <= 0
projected = projectionMap(p.xy / p.z)                white for point lights

light = falloff * ( diffuse * color * projected.rgb * dot(N, L)
                  + highlight * specular * projected.a * pow(dot(N, H), 16) )
```

`highlight` depends on the material: 0 without highlights, 1 for `DiffuseSpecular`, the alpha channel of the normal map for `BumpSpecular` and the specular map for `BumpColorSpecular`. Every light is limited to the range from 0 to 1 before it is added. All values are display values, not linear ones.

### Pitfalls

- **`GetSourceRadius`** is not the size of a light. Only the 2D renderer uses it, and the default is 10. The game has no size for its 3D lights, soft shadows need a value of their own.
- **`GetIntensity`, `GetSpecularColor` and `GetNearAttenuation`** have no effect on 3D lights. The strength of highlights is the alpha channel of the diffuse color.
- **`p.z` and not `p.w`** divides the coordinates of the projection map, because the original shaders do that. The picture is slightly larger near the light.
- **`GetOnlyAffectInSector`** lights end at the border of their sector, even without a wall. Ignoring that gives light leaks if the light has no shadows.

### Shadows

A light only has shadows if `mbCastShadows` is set. Objects cast them under the same rules as in `iLight3D::AddShadowCaster`: visible, marked as shadow caster and with a material that has no holes and is not transparent. `SetForceShadow` overrides all of that, also for invisible objects. The shadow setting of the game decides if moving objects are included.

## How it works

`cRenderer3D` calls `iRayTracing::DrawLitObjects` instead of its passes per light. Everything before and after stays the same, so fog, sky, transparent objects and post effects still work.

| File in `Implementation/NVRHI` | Content |
|---|---|
| `RayTracingNVRHI` | Collects objects, materials and lights in every frame and builds the scene |
| `VertexBufferNVRHI` | Has the acceleration structure of its mesh, built again when the vertices change |
| `shaders/RayScene.glsl` | Access to the scene, `TraceVisible` and `TraceShadow` |
| `shaders/RayLights.glsl` | `SampleLight`, the formula above |
| `shaders/RayLitObjects.frag` | Puts it together for every pixel |

New effects should use the two `.glsl` files, then they have the same lights and shadows as the rest.

## Test

`PenumbraRenderTest` has a scene for every property of a light, no game data is needed:

```bash
mkdir vk rays
PenumbraRenderTest lights vulkan core vk
PenumbraRenderTest lights raytracing core rays
PenumbraRenderTest compare vk rays
```

`world raytracing` draws the bigger scene. There the highlights on the floor are different: the normal shaders calculate their direction per vertex, and the floor has only four of them. The rays do it per pixel. With shader quality `Low` and `Medium` the rays still use the full quality.

## Known limits

- The silhouettes have no multisampling.
- Materials without lights, for example `Flat` and `EnvironmentMapReflect`, are drawn by the normal renderer. They still cast shadows.
- Every pixel checks all lights. That is fine for a base, but levels with many lights will need a selection.
- Lights can not be reached through mirrors or by bouncing yet.
