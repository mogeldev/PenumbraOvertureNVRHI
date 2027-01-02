# Ray Tracing

The Vulkan backend can light the solid objects with rays. On top of that there are soft shadows, indirect light, reflections, smooth edges and a modern look for the light with light beams, lit particles, better water and HDR bloom. Without them the picture is meant to be the same as without rays, so that every difference is a mistake that can be found.

## Try it

It needs the Vulkan backend and a GPU with `VK_KHR_ray_query`, `VK_KHR_acceleration_structure` and `VK_KHR_ray_tracing_pipeline`, for example a GeForce RTX. Everything else falls back to the normal lighting.

| What | `settings.cfg`, section `Graphics` | Environment variable |
|---|---|---|
| Vulkan backend | `RenderBackend="Vulkan"` | `PENUMBRA_RENDER_BACKEND=Vulkan` |
| Ray tracing | `RayTracing="true"` | `PENUMBRA_RAYTRACING=1` |
| Soft shadows, on by default | `SoftShadows="false"` turns them off | |
| Indirect light, on by default | `IndirectLight="false"` turns it off | |
| Modern light, on by default | `ModernLight="false"` turns it off | |
| Fence shadows, on by default, need Modern light | `FenceShadows="false"` turns them off | |
| Ambient light of the levels, off by default with Modern light | `AmbientLight="Dim"` or `"Original"` turns it on | |
| Light beams, on by default, need Modern light | `LightBeams="false"` turns them off | |
| Lit particles, on by default, need Modern light | `LitParticles="false"` turns them off | |
| Better water, on by default, needs Modern light | `BetterWater="false"` turns it off | |
| HDR bloom, on by default, needs Modern light and the bloom of the game | `HdrBloom="false"` brings the original bloom back | |
| Reflections, on by default | `Reflections="false"` turns them off | |
| Particles and transparent objects in reflections, on by default | `ReflectionEffects="false"` turns them off | |
| Smooth edges, on by default | `AntiAliasing="false"` turns them off | |
| DLSS or FSR, on by default if their files are there | `DLSS="Off"` turns both off, `Upscaler` chooses one | |
| Ray Reconstruction, off by default, needs DLSS and Modern light | `RayReconstruction="true"` turns it on | |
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

`SelectLights` builds a list for each lit mesh instance every frame. It skips lights outside the object's sector when the light requires it, and lights whose range misses the object's bounding box. The box follows the object's transform and is rebuilt when its vertices change. Direct light, indirect light and reflections all use the same lists. `SampleLight` still checks the exact distance at the hit point.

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

- **`GetSourceRadius`** is not the size of a light. Only the 2D renderer uses it, and the default is 10. The game has no size for its 3D lights, so `cLightDefinition::mfSize` is made up: 1% of the range, at most 8 cm.
- **`GetIntensity`, `GetSpecularColor` and `GetNearAttenuation`** have no effect on 3D lights. The strength of highlights is the alpha channel of the diffuse color.
- **`p.z` and not `p.w`** divides the coordinates of the projection map, because the original shaders do that. The picture is slightly larger near the light.
- **`GetOnlyAffectInSector`** lights end at the border of their sector, even without a wall. Ignoring that gives light leaks if the light has no shadows.

### Shadows

A light only has shadows if `mbCastShadows` is set. Objects cast them under the same rules as in `iLight3D::AddShadowCaster`: visible, marked as shadow caster and with a material that has no holes and is not transparent. `SetForceShadow` overrides all of that, also for invisible objects. The shadow setting of the game decides if moving objects are included.

With the modern light and `SetFenceShadows`, materials with holes cast shadows too, and `TraceHoleShadow` looks at the texture for them. Fences, gratings and chains do it even if the level turns their shadows off, `GetMaterial` finds them by their physics material. Only direct light has these shadows, indirect light and reflections leave them out because they are slow.

## Effects

`iRayTracing::SetSoftShadows`, `SetIndirectLight`, `SetModernLight`, `SetFenceShadows`, `SetLightBeams`, `SetLitParticles`, `SetBetterWater`, `SetHdrBloom`, `SetReflections`, `SetReflectionEffects`, `SetAntiAliasing`, `SetUpscaler`, `SetDlss` and `SetRayReconstruction` turn them on. They are off in the engine and the game turns them on, so tests get the plain picture.

**Soft shadows:** `LightVisibility` sends rays to 4 points at the edge of the lamp and to 12 more if they do not agree. With the smooth edges or DLSS, which put several pictures together, 2 and 6 are enough. Many lamps have a cage a few centimeters around the light. With a real lamp its shadow would dissolve, so half shadows have a limit of 3% of the distance to the light.

**Indirect light:** Light that comes back from lit surfaces, with one bounce.

1. `RayIndirectTrace.frag` sends 4 rays per pixel into the room, in a picture with half the size. Where they hit, it adds up all lights with hard shadows. Only one lamp per ray is asked for its shadow and stands for all of them, the brighter ones more often, so many lamps in a room cost hardly more than one. The result is mixed with the last pictures, up to 20, as long as the same surface was visible there. When a lamp gets brighter or darker, `PictureLimit` in `RayLights.glsl` lets fewer old pictures count near it, so its light does not stay after it is off.
2. `RayIndirectFilter.frag` takes out the rest of the noise in 3 passes without mixing different surfaces.
3. `RayLitObjects.frag` multiplies the light with the color of the surface. The ambient light of the level stays as it is.

## Modern light

This look is not meant to be the one of the original game. It changes the light of solid objects, and everything else is drawn on top like before. [Lit particles](#lit-particles), [better water](#better-water), [light beams](#light-beams) and [HDR bloom](#hdr-bloom) have their own sections.

- **No limit:** The colors of the game become linear values, and a lamp is `LAMP_STRENGTH` times as bright as its color. The light goes into a picture of its own with 16 bit floats. Highlights depend on the angle of the light too.
- **No flat ambient light:** The ambient light of the level only arrives along rays that have up to 4 meters of room, so corners get dark. The indirect light bounces several times, as far as the surfaces were in the last picture. This is always on with the modern light. The game leaves the ambient light of the level out by default, then all light comes from lamps. `cRenderer3D::SetAmbientPart` decides how much of it is drawn. Saved games and enemies still use the full value.
- **Exposure:** `RayExposure.frag` measures the picture and changes the exposure over about a second. It only follows a part of the way, so dark rooms stay dark.
- **Back to the screen:** `RayToneMapping.frag` lets bright colors fade to white and writes display values into the picture of the normal renderer.
- **Everything drawn over it:** Fog, particles, halos, transparent objects and illumination maps get brighter with the exposure, see `hplFinishFragment` in `FragmentCommon.glsl`. They never get darker than in the game, or the sky would be darker than bright snow. Materials that multiply the picture and refractions already have the exposure.

## Light beams

Dust in the air sends a part of the light of the lamps to the camera, so their beams can be seen. This needs the modern light.

1. `RayBeamsTrace.frag` works at half width and height. `CollectBeamLights` leaves out the lamps that reach nothing in the picture. For every other one it finds the part of the way that the lamp can reach, a sphere or the cone of a spotlight, and asks at 4 points if the lamp shines there. The points change with every picture and the result is mixed with up to 12 pictures. `WayLimit` lets fewer of them count when a lamp near the way gets brighter or darker.
2. `RayBeamsFilter.frag` takes out the rest of the noise and applies the exposure.
3. `RayBeams.frag` adds the light in `EndWorld`, before DLSS or the smooth edges and after everything else in the world. With Ray Reconstruction, DLSS is already done by then.

- Only lamps with shadows have beams. The others are there to brighten a room, and their light would go through walls.
- `kfDust` in `RayTracingNVRHI.cpp` is the amount of dust. Point lights only get 12% of it, and lamps close to the camera, like the flashlight, 3%, or they would fill the picture with haze.
- Many levels already have painted beams made of transparent objects. They stay, the new light is added to them.

## Lit particles

In the game, smoke, dust and snow always have the color of their texture, also where no lamp shines. With the modern light they get the light around them.

1. `CollectSprites` gives every emitter rows in a picture with one pixel for every corner of a particle. Only materials with `Alpha` blending get light. Fire and sparks are added to the picture and keep their own brightness.
2. `RayParticles.frag` finds the light for each corner: all lamps with their shadows, and 6 rays for the light of the surfaces around. The place is halfway between the corner and the center of the particle, because corners are often in a wall. If the center is in one too, the light comes from the place in front of the wall that the camera sees.
3. The normal renderer still draws the particles. `VertexCommon.glsl` reads the light and `FragmentCommon.glsl` multiplies it with the color. `RayTransparent.glsl` does the same in reflections.

- `LAMP_PART` is how much of the light of a lamp smoke sends on, compared with a surface that faces the lamp.
- `MIN_LIGHT` is added everywhere, or thick smoke in a dark room would be a black wall in front of the player.
- There is no noise that changes with every picture, or the particles would flicker.
- The picture has room for 65536 corners. Particles without room look like in the game.
- Billboards and beams are not lit.

## Better water

The water of the game is a flat picture over the floor. It looks the same at every depth, and the one of the ice cave also glows in the dark.

1. `BeforeTransparentDrawn` copies the picture around the water before the normal renderer draws it, and turns off the waves of the original water. They would stick out at the edges.
2. `RayWater.frag` replaces the water. It bends the view at the waves, follows it to the floor with a ray and reads the color of that place from the copy. Places that the camera does not see show what is straight behind the water.
3. If reflections are on, the same shader blends them over it.

- `GetWater` makes the values from the material: acid and dirty puddles (`Modulative`, `Water`) take the color of their texture, dark water (`Alpha`) its alpha channel, and everything else is clear water.
- `film` is water that is added everywhere, or flat puddles would have no color.
- `BEND` in `RayWater.glsl` is how strong the waves bend the view.
- Seen from below, flat views show a mirror, like in real water. Without reflections they show what is straight behind the surface.
- `ExposedColor` in `RayToneMapping.glsl` is the color that the normal renderer gives the fog. Water has to use the same one, or it is darker than the fog around it.
- The shader has to return after `discard`. The GPU can run on, which is slow, and reading vertices through undefined addresses crashed it.

## HDR bloom

Bright things like lamps spread light around them. This needs the modern light and takes the place of the bloom of the game, which also brightens lit walls.

1. `RayBloomStart.frag` turns the finished world back into light with `FromDisplay` and keeps what is brighter than `BRIGHT`, at half width and height.
2. `RayBloomDown.frag` halves the picture several times, and `RayBloomUp.frag` puts the steps together again from the smallest one on. The number of steps depends on the height of the screen, so the light spreads equally far with every resolution.
3. `RayBloom.frag` adds the result to the picture as light. `STRENGTH` is how much of it.

- It runs at the end of `EndWorld`, after DLSS or the smooth edges, because small lamps would flicker before that.
- `EndWorld` returns if there is bloom, then `cRendererPostEffects` leaves out its own. The bloom switch in the menu of the game works for both.
- The picture has display values, so nothing in it is brighter than `WHITE`.

## Reflections

**Solid objects:** `RayReflectionTrace.frag` traces at half width and height and accumulates up to 16 frames. Each pixel samples a different part of the reflection lobe each frame using a low-discrepancy sequence. Metal gets a second sample on the opposite side and uses the pixel footprint for normal and specular maps to reduce shimmer. Only materials with highlights reflect something.

- A rare ray that finds a lamp or a lit wall can be hundreds of times brighter than the rest of the reflection, especially in dark rooms where the exposure is high. Before it goes into the history, a new sample may be at most three times as bright as the brightest matching pixel around it in the last picture, or as the indirect light there. The filter after it also dims pixels that are more than four times as bright as the others around them. Without this they stay as sparkling spots for many pictures. Reflections in dark rooms lose a few percent of their light because of it.

- The game has no values for this, so they come from what is there. `GetRoughness` in `RayTracingNVRHI.cpp` looks at the name of the physics material: glass and ice are the smoothest, then wet rock and flesh, then metal, then wood. Snow, paper and dirt do not reflect.
- The map for the highlights says how much a surface reflects. Metal gives the reflection its own color.
- Things with an illumination map glow in reflections.
- Rays that hit nothing show the sky box. Without one it is black there, as in the normal picture.
- `RayTransparent.glsl` adds fog and the nearest 4 transparent objects, particles, billboards and beams on the way of the ray. Particles face the camera there too, and the ones more than 40 meters away are left out. `SetReflectionEffects` turns all of them off except the fog, which needs no ray of its own.

**Water:** The normal renderer draws it, or `RayWater.frag` with the [better water](#better-water). The same shader blends sharp reflections with small waves over it. No ray can hit a lamp, because it is only a point, so `LampReflection` adds the lamps with shadows. Water is every transparent material with `water` in its name, apart from splashes, drops and signs, and only where the surface is flat. The reflections of each surface are drawn right after the surface itself, so things in front of the water stay in front.

Water and wet rock reflect more than real ones. Real water only sends back 2 to 4 percent from above, in the dark levels that could not be seen.

## Smooth edges

Every picture is drawn a part of a pixel further, and `RayAntiAliasing.frag` mixes it with the ones before. This is for everything in the world, also for what the normal renderer draws. Menus and post effects come later and are not touched.

- `iRayTracing::BeginWorld` moves the viewport, so no matrix changes. The rays of `RayLitObjects.frag` move with it.
- A ray per pixel finds the surface and its place in the last picture. Every object has its last matrix for that, so doors and the things in the hands of the player work too. Animated models also keep the vertices of the last picture.
- Colors that are not around the pixel any more are limited to the ones that are. That is what keeps moving things from leaving trails.
- The noise of the soft shadows changes with every picture here, so they get smooth as well.

`TextureAnisotropy="16"` in `settings.cfg`, or Anisotropy in the graphics menu, makes textures sharp that are seen from the side. It works with every backend.

## DLSS

With DLSS the world is drawn into a smaller picture, and a neural network of NVIDIA makes one with the size of the screen out of it and the ones before. Post effects, menus and text come later with all pixels.

- `cDlssNVRHI` talks to the NVIDIA driver directly. It declares the few functions it needs, so building needs nothing of the DLSS SDK. The model is in `nvngx_dlss.dll` next to the game. The Windows zip of a release has this file, and `PENUMBRA_BUNDLE_DLSS` downloads it for your own build.
- `cLowLevelGraphicsNVRHI::SetWorldTarget` changes where everything is drawn, between `BeginWorld` and `EndWorld`. The screen seems to be smaller for the renderer in this time.
- `RayMotion.frag` writes the depth and the way of every pixel since the last picture. It uses the same ray as the smooth edges.
- Regular DLSS gets the picture after tone mapping, including fog and transparent objects.
- Refractions copy parts of the screen while the world is drawn, so with `Refractions="true"` there is only `DLAA`. Depth of field and motion blur need the depth of the world afterwards. While they are active there is neither DLSS nor smooth edges.
- DLSS needs one sample per pixel. The game leaves out `FSAA` if DLSS is on and its file is there.

### FSR

`cFsrNVRHI` is the same for FSR of AMD. Both classes come from `cUpscalerNVRHI`, which has the pictures, so FSR gets the same color, depth, movement and jitter as DLSS.

- The interface of `amd_fidelityfx_loader_vk.dll` is declared in the cpp file too. The loader finds `amd_fidelityfx_upscaler_vk.dll` and chooses the version: FSR 4 if the card and its driver can run it, otherwise FSR 3.1.
- FSR does not know the format with 16 bits per color that the modern light uses. Then the world is copied to one with floats before, and the result is copied back.
- Its shaders need more features of the GPU than the game. `cVulkanContext::CreateDevice` turns on everything that the GPU has, like the sample of AMD, but only with ray tracing and if the files are there.

### Ray Reconstruction

With `RayReconstruction="true"` and `ModernLight="true"`, the game asks NGX for Ray Reconstruction. The model is in `nvngx_dlssd.dll`, which is also in the Windows zip of a release, or the driver supplies it. The Super Resolution model setting applies only when using regular DLSS.

`RayReconstruction.frag` traces one unfiltered reflection per reflective pixel at the DLSS input resolution. It writes HDR color, depth, motion, world-space normal, roughness, diffuse and specular albedo and reflection hit distance from the same camera sample. Indirect light still uses the engine's own filter. NGX reconstructs the lighting at display resolution before exposure and tone mapping. `RayReconstructionResolve.frag` restores the mask for surfaces drawn by the normal renderer.

Raster depth, fog, transparent objects, water, light beams and bloom stay at display resolution and outside reconstruction. The debug renderer line shows `DLSS RR` while active. Check `hpl.log` for fallback to Super Resolution.

## How it works

`cRenderer3D` calls `iRayTracing::DrawLitObjects` instead of its passes per light. Everything before and after stays the same, so fog, sky, transparent objects and post effects still work.

| File in `Implementation/NVRHI` | Content |
|---|---|
| `RayTracingNVRHI` | Collects objects, materials and lights in every frame and builds the scene |
| `VertexBufferNVRHI` | Has the acceleration structure of its mesh, built again when the vertices change |
| `shaders/RayScene.glsl` | Access to the scene, `TraceVisible` and `TraceShadow` |
| `shaders/RayLights.glsl` | `SampleLight`, the formula above |
| `shaders/RayIndirect.glsl` | `ReadLight` and `FindLight`, the indirect light and the reflections for a pixel or a point |
| `shaders/RayBounce.glsl` | `BouncedLight`, what a ray sees with all lights |
| `shaders/RayTransparent.glsl` | `FindLayers`, the transparent things on the way of a ray |
| `shaders/RayReflection.glsl` | `TraceReflection`, one ray of a reflection |
| `shaders/RaySurface.glsl` | `LoadSurface`, everything about the surface that a ray has hit |
| `shaders/RayLighting.glsl` | `ShadeSurface`, all light of a surface that the camera sees |
| `shaders/RayMotion.glsl` | Where things were in the last picture |
| `shaders/RayToneMapping.glsl` | `ToDisplay` and `FromDisplay`, between light and display values |
| `shaders/RayBeamsTrace.frag` | The light in the air |
| `shaders/RayParticles.frag` | The light for particles |
| `shaders/RayWater.glsl` | `FindWater` and `LightBehind`, the surface of water and what is below it |
| `shaders/RayWater.frag` | Water and its reflections |
| `shaders/RayBloom.glsl` | What the passes of the bloom have in common |
| `shaders/RayLitObjects.frag` | Puts it together for every pixel |

New effects should use `RayScene.glsl` and `RayLights.glsl`, then they have the same lights and shadows as the rest.

## Test

`PenumbraRenderTest` has a scene for every property of a light, no game data is needed:

```bash
mkdir vk rays
PenumbraRenderTest lights vulkan core vk
PenumbraRenderTest lights raytracing core rays
PenumbraRenderTest compare vk rays
```

`effects` instead of `raytracing` turns on soft shadows and indirect light, `modern` also everything else except DLSS. The bloom is only in the picture `world_high_bloom`. There is nothing to compare these pictures with, they are for looking at.

These environment variables change `modern`: `PENUMBRA_TEST_NO_BEAMS=1` leaves out the light beams, and `PENUMBRA_TEST_DLSS=1` or `PENUMBRA_TEST_FSR=1` turns on DLSS or FSR with Quality.

For a shimmer test, set `PENUMBRA_TEST_METAL` to `native`, `dlss`, `rr` or `fsr` and run `PenumbraRenderTest world modern core <output-directory>`. The test uses a metal floor and captures 32 consecutive frames after warm-up. The last three request Quality and require the corresponding files. The test fails if the requested mode fell back. Compare the same area of the floor across frames with a stationary camera.

`world raytracing` draws the bigger scene. There the highlights on the floor are different: the normal shaders calculate their direction per vertex, and the floor has only four of them. The rays do it per pixel. With shader quality `Low` and `Medium` the rays still use the full quality.

## Known limits

- The silhouettes have no multisampling, `AntiAliasing` is there for them.
- Particles and fog have no place in the last picture of their own, only the limit for colors keeps them clean. With DLSS or FSR they can leave light trails. A ray per pixel that looks for particles was tried, it took 3.4 ms in snow and made no visible difference.
- Materials without lights, for example `Flat` and `EnvironmentMapReflect`, are drawn by the normal renderer. They still cast shadows.
- Large meshes such as a floor spanning several rooms can still have long light lists. At the start of the levels of the game the longest one has 11 lights, and the average is 2 or less.
- Light beams are added over transparent objects too, as if those were as far away as the solid surface behind them. Reflections do not show the beams.
- Reflections show water as in the original game, also with the better water. Under the better water, places that the camera does not see are replaced with what is straight behind the surface, so edges can look wrong there.
- HDR bloom only sees what is in the picture, so the glow of a lamp goes away when the lamp leaves the screen. While depth of field or motion blur is active the edges are not smooth, then small lamps can flicker in it.
- Reflections do not show halos or other reflections. Light on things that the camera does not see has no indirect light there, only a part of the ambient light.
- Indirect light needs up to 20 pictures to follow things that move. After a lamp was switched it has more noise for a moment. Surfaces with an illumination map, the sky and transparent objects do not give any.
- Fog, transparent objects, halos and illumination maps only follow the exposure of the modern light upwards.
- Without smooth edges, soft shadows have a fine, fixed pattern in wide half shadows.
