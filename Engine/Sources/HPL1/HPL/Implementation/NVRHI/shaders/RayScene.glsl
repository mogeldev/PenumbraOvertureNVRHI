// The scene for shaders that trace rays: geometry, materials and textures.

#extension GL_EXT_ray_query : require
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_samplerless_texture_functions : require

layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer FloatArray { float v[]; };
layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer IndexArray { uint v[]; };

// Must match cRayInstance.
struct Instance
{
	uvec2 positions;
	uvec2 normals;
	uvec2 texCoords;
	uvec2 tangents;
	uvec2 indices;
	uint flags;
	uint lightList;
	uint diffuseMap;
	// For lit particles the first row in particleLight
	uint normalMap;
	uint specularMap;
	uint illuminationMap;
	vec4 ambient;
	// Rows of the matrix from the object to the world in the last picture
	vec4 lastTransform[3];
	// Positions in the last picture, 0 if the shape has not changed
	uvec2 lastPositions;
	// Colors of the vertices, 0 if there are none
	uvec2 colors;
};

// Must match eRayInstanceFlag.
const uint INSTANCE_LIT = 1;
const uint INSTANCE_NORMAL_MAP = 2;
const uint INSTANCE_SPECULAR = 4;
const uint INSTANCE_SPECULAR_MAP = 8;
const uint INSTANCE_METAL = 16;
const uint INSTANCE_HOLE_SHADOW = 32;
const uint INSTANCE_LIT_PARTICLES = 64;
// The roughness is in the second byte.
const uint INSTANCE_ROUGHNESS_SHIFT = 8;
// How transparent objects change the picture, one of BLEND_...
const uint INSTANCE_BLEND_SHIFT = 16;

// Must match eRayBlend.
const uint BLEND_ADD = 1;
const uint BLEND_ALPHA = 2;
const uint BLEND_MUL = 3;
const uint BLEND_MUL_X2 = 4;

// Must match eRayMask.
const uint MASK_VISIBLE = 1;
const uint MASK_WATER = 8;
const uint MASK_TRANSPARENT = 16;
const uint MASK_HOLE_SHADOW = 32;

// Must match cRayConstants.
struct Camera
{
	vec4 position;
	vec4 right;
	vec4 up;
	vec4 back;
	// x scale, y scale, x offset, y offset of the projection matrix
	vec4 projection;
};

layout(std140, set = 0, binding = 256) uniform RayConstants
{
	Camera camera;
	// near plane, far plane, width and height of the picture
	vec4 view;
	// x: number of changed lights, y: instance of the water that is drawn, z: mask of the shadow casters,
	// w: number of lights
	uvec4 counts;
	// Of the last picture, only valid if effects.w is set
	Camera lastCamera;
	// 1 for soft shadows, 1 for indirect light, number of the picture, 1 if there is a last picture
	uvec4 effects;
	// width and height of the picture with the indirect light, distance of the pixels for the filter
	uvec4 indirectSize;
	// 1 for the modern light, part of the new exposure in the next one, start and end of the fog
	vec4 look;
	// How far everything is moved in pixels, 1 if there is a last smooth picture,
	// size of the pixels for the filter of the textures or 0 if pictures are not put together
	vec4 jitter;
	// 1 for reflections, 1 if there are reflections of the last picture, time in seconds,
	// 1 if they show transparent objects
	vec4 mirror;
	// Position and range of the lights that got brighter or darker since the last picture.
	// The size must match klRayTracingChangedLights.
	vec4 changedLights[8];
	// x: how much their linear brightness changed
	vec4 lightChanges[8];
	// Color of the fog with display values, 1 if there is fog
	vec4 fog;
	// Light in the air: part that the dust in one meter sends on, 1 if the alpha channel of the modern
	// light is the depth, 1 if there is a last picture
	vec4 beams;
	// x: where the list with the rows of particleLight starts in lightLists, y: 1 for the better water,
	// z: number of these rows, w: where the list of the lights for the light beams starts
	uvec4 particles;
	// The pixels with a copy of the picture without the water that is drawn, left, bottom, right and top
	vec4 waterPart;
	// Color of the sky box, 1 + number of its sampler or 0 if there is none
	vec4 sky;
};

layout(set = 0, binding = 0) uniform accelerationStructureEXT scene;
layout(std430, set = 0, binding = 1) readonly buffer Instances { Instance instances[]; };
// Each instance's list starts with the count, then the indices into lights.
layout(std430, set = 0, binding = 3) readonly buffer LightLists { uint lightLists[]; };
// The light of every corner of the lit particles, see RayParticles.frag
layout(set = 0, binding = 8) uniform texture2D particleLight;
layout(set = 0, binding = 9) uniform textureCube skyBox;

layout(set = 1, binding = 0) uniform texture2D textures[];
// The size must match klRayTracingSamplers.
layout(set = 0, binding = 128) uniform sampler samplers[16];

// The number of a texture has its sampler in the upper bits.
#define TEXTURE(map)	nonuniformEXT(sampler2D(textures[(map) & 0xFFFFFFu], samplers[(map) >> 24]))

//-----------------------------------------------------------------------

/** One unit along the ray is one unit of depth. \param uv 0 to 1, the first row is at the bottom. */
vec3 CameraRay(Camera c, vec2 uv)
{
	vec2 p = (uv * 2.0 - 1.0 + c.projection.zw) / c.projection.xy;
	return c.right.xyz * p.x + c.up.xyz * p.y - c.back.xyz;
}

/** Part of the light that gets through the fog, for a way that starts at this depth */
float FogPart(float depth, float dist)
{
	float range = max(look.w - look.z, 0.001);
	float start = clamp((look.w - depth) / range, 0.0, 1.0), end = clamp((look.w - depth - dist) / range, 0.0, 1.0);
	return start > 0.0 ? end / start : 0.0;
}

//-----------------------------------------------------------------------

vec3 LoadPosition(Instance i, uint vertex)
{
	FloatArray a = FloatArray(i.positions);
	return vec3(a.v[vertex*4], a.v[vertex*4 + 1], a.v[vertex*4 + 2]);
}

vec3 LoadVec3(uvec2 address, uint vertex)
{
	FloatArray a = FloatArray(address);
	return vec3(a.v[vertex*3], a.v[vertex*3 + 1], a.v[vertex*3 + 2]);
}

vec4 LoadVec4(uvec2 address, uint vertex)
{
	FloatArray a = FloatArray(address);
	return vec4(a.v[vertex*4], a.v[vertex*4 + 1], a.v[vertex*4 + 2], a.v[vertex*4 + 3]);
}

uvec3 LoadTriangle(Instance i, uint triangle)
{
	IndexArray a = IndexArray(i.indices);
	return uvec3(a.v[triangle*3], a.v[triangle*3 + 1], a.v[triangle*3 + 2]);
}

vec2 LoadTexCoord(Instance i, uvec3 triangle, vec2 barycentrics)
{
	return LoadVec3(i.texCoords, triangle.x).xy * (1.0 - barycentrics.x - barycentrics.y) +
			LoadVec3(i.texCoords, triangle.y).xy * barycentrics.x + LoadVec3(i.texCoords, triangle.z).xy * barycentrics.y;
}

//-----------------------------------------------------------------------

struct Hit
{
	uint instance;
	uint triangle;
	vec2 barycentrics;
	float dist;
	bool front;
	mat4x3 objectToWorld;
	mat4x3 worldToObject;
};

/** The next object, with alpha test. \param flags gl_RayFlags... \param mask MASK_... */
bool TraceObject(uint flags, uint mask, vec3 origin, vec3 direction, float tMin, float tMax, out Hit hit)
{
	rayQueryEXT query;
	rayQueryInitializeEXT(query, scene, flags, mask, origin, tMin, direction, tMax);
	while(rayQueryProceedEXT(query))
	{
		// Only materials with holes get here.
		if(rayQueryGetIntersectionTypeEXT(query, false) != gl_RayQueryCandidateIntersectionTriangleEXT) continue;
		Instance i = instances[rayQueryGetIntersectionInstanceCustomIndexEXT(query, false)];
		vec2 uv = LoadTexCoord(i, LoadTriangle(i, rayQueryGetIntersectionPrimitiveIndexEXT(query, false)),
								rayQueryGetIntersectionBarycentricsEXT(query, false));
		// Same limit as in iRenderState::SetAlphaMode
		if(textureLod(TEXTURE(i.diffuseMap), uv, 0.0).a >= 0.6) rayQueryConfirmIntersectionEXT(query);
	}
	if(rayQueryGetIntersectionTypeEXT(query, true) != gl_RayQueryCommittedIntersectionTriangleEXT) return false;

	hit.instance = rayQueryGetIntersectionInstanceCustomIndexEXT(query, true);
	hit.triangle = rayQueryGetIntersectionPrimitiveIndexEXT(query, true);
	hit.barycentrics = rayQueryGetIntersectionBarycentricsEXT(query, true);
	hit.dist = rayQueryGetIntersectionTEXT(query, true);
	hit.front = rayQueryGetIntersectionFrontFaceEXT(query, true);
	hit.objectToWorld = rayQueryGetIntersectionObjectToWorldEXT(query, true);
	hit.worldToObject = rayQueryGetIntersectionWorldToObjectEXT(query, true);
	return true;
}

/** The solid object that the camera would draw, with back face culling. */
bool TraceVisible(vec3 origin, vec3 direction, float tMin, float tMax, out Hit hit)
{
	return TraceObject(gl_RayFlagsCullBackFacingTrianglesEXT, MASK_VISIBLE, origin, direction, tMin, tMax, hit);
}

/** Is there something that the camera would draw? Faster than TraceVisible, but it does not find the nearest one. */
bool TraceHidden(vec3 origin, vec3 direction, float tMin, float tMax)
{
	Hit hit;
	return TraceObject(gl_RayFlagsCullBackFacingTrianglesEXT | gl_RayFlagsTerminateOnFirstHitEXT, MASK_VISIBLE,
						origin, direction, tMin, tMax, hit);
}

/** Is there a shadow caster between the two points? Without the ones that have holes */
bool TraceShadow(vec3 from, vec3 to)
{
	vec3 way = to - from;
	rayQueryEXT query;
	rayQueryInitializeEXT(query, scene, gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsOpaqueEXT, counts.z, from, 0.0, way, 1.0);
	rayQueryProceedEXT(query);
	return rayQueryGetIntersectionTypeEXT(query, true) != gl_RayQueryCommittedIntersectionNoneEXT;
}

/** Like TraceShadow, but also with fences and other things with holes. This is slower. */
bool TraceHoleShadow(vec3 from, vec3 to)
{
	vec3 way = to - from;
	rayQueryEXT query;
	rayQueryInitializeEXT(query, scene, gl_RayFlagsTerminateOnFirstHitEXT, counts.z | MASK_HOLE_SHADOW, from, 0.0, way, 1.0);
	while(rayQueryProceedEXT(query))
	{
		if(rayQueryGetIntersectionTypeEXT(query, false) != gl_RayQueryCandidateIntersectionTriangleEXT) continue;
		Instance i = instances[rayQueryGetIntersectionInstanceCustomIndexEXT(query, false)];
		// Objects with a forced shadow have one without holes, like in the normal renderer.
		if((i.flags & INSTANCE_HOLE_SHADOW) != 0)
		{
			vec2 uv = LoadTexCoord(i, LoadTriangle(i, rayQueryGetIntersectionPrimitiveIndexEXT(query, false)),
									rayQueryGetIntersectionBarycentricsEXT(query, false));
			if(textureLod(TEXTURE(i.diffuseMap), uv, 0.0).a < 0.6) continue;
		}
		rayQueryConfirmIntersectionEXT(query);
	}
	return rayQueryGetIntersectionTypeEXT(query, true) != gl_RayQueryCommittedIntersectionNoneEXT;
}
