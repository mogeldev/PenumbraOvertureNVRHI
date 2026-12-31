// The scene for shaders that trace rays: geometry, materials and textures.

#extension GL_EXT_ray_query : require
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require
#extension GL_EXT_nonuniform_qualifier : require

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
	uint normalMap;
	uint specularMap;
	uint illuminationMap;
	vec4 ambient;
	// Rows of the matrix from the object to the world in the last picture
	vec4 lastTransform[3];
};

// Must match eRayInstanceFlag.
const uint INSTANCE_LIT = 1;
const uint INSTANCE_NORMAL_MAP = 2;
const uint INSTANCE_SPECULAR = 4;
const uint INSTANCE_SPECULAR_MAP = 8;
const uint INSTANCE_METAL = 16;
// The roughness is in the second byte.
const uint INSTANCE_ROUGHNESS_SHIFT = 8;

// Must match eRayMask.
const uint MASK_VISIBLE = 1;
const uint MASK_WATER = 8;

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
	// z: mask of the shadow casters
	uvec4 counts;
	// Of the last picture, only valid if effects.w is set
	Camera lastCamera;
	// 1 for soft shadows, 1 for indirect light, number of the picture, 1 if there is a last picture
	uvec4 effects;
	// width and height of the picture with the indirect light, distance of the pixels for the filter
	uvec4 indirectSize;
	// 1 for the modern light, part of the new exposure in the next one
	vec4 look;
	// How far everything is moved in pixels, 1 if there is a last smooth picture,
	// size of the pixels for the filter of the textures or 0 if pictures are not put together
	vec4 jitter;
	// 1 for reflections, 1 if there are reflections of the last picture, time in seconds
	vec4 mirror;
};

layout(set = 0, binding = 0) uniform accelerationStructureEXT scene;
layout(std430, set = 0, binding = 1) readonly buffer Instances { Instance instances[]; };
// Each instance's list starts with the count, then the indices into lights.
layout(std430, set = 0, binding = 3) readonly buffer LightLists { uint lightLists[]; };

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

/** Is there a shadow caster between the two points? */
bool TraceShadow(vec3 from, vec3 to)
{
	vec3 way = to - from;
	rayQueryEXT query;
	rayQueryInitializeEXT(query, scene, gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsOpaqueEXT, counts.z, from, 0.0, way, 1.0);
	rayQueryProceedEXT(query);
	return rayQueryGetIntersectionTypeEXT(query, true) != gl_RayQueryCommittedIntersectionNoneEXT;
}
