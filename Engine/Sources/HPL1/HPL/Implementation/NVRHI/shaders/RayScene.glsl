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
	uint sectorWord;
	uint diffuseMap;
	uint normalMap;
	uint specularMap;
	uint padding;
	vec4 ambient;
};

// Must match eRayInstanceFlag.
const uint INSTANCE_LIT = 1;
const uint INSTANCE_NORMAL_MAP = 2;
const uint INSTANCE_SPECULAR = 4;
const uint INSTANCE_SPECULAR_MAP = 8;

// Must match eRayMask.
const uint MASK_VISIBLE = 1;

// Must match cRayConstants.
layout(std140, set = 0, binding = 256) uniform RayConstants
{
	vec4 cameraPosition;
	vec4 cameraRight;
	vec4 cameraUp;
	vec4 cameraBack;
	// x scale, y scale, x offset, y offset of the projection matrix
	vec4 projection;
	// near plane, far plane, width and height of the picture
	vec4 view;
	// number of lights, words per object in sectorBits, mask of the shadow casters
	uvec4 counts;
};

layout(set = 0, binding = 0) uniform accelerationStructureEXT scene;
layout(std430, set = 0, binding = 1) readonly buffer Instances { Instance instances[]; };
layout(std430, set = 0, binding = 3) readonly buffer SectorBits { uint sectorBits[]; };

layout(set = 1, binding = 0) uniform texture2D textures[];
// The size must match klRayTracingSamplers.
layout(set = 0, binding = 128) uniform sampler samplers[16];

// The number of a texture has its sampler in the upper bits.
#define TEXTURE(map)	nonuniformEXT(sampler2D(textures[(map) & 0xFFFFFFu], samplers[(map) >> 24]))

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
	mat4x3 objectToWorld;
	mat4x3 worldToObject;
};

/** The solid object that the camera would draw, with back face culling and alpha test. */
bool TraceVisible(vec3 origin, vec3 direction, float tMin, float tMax, out Hit hit)
{
	rayQueryEXT query;
	rayQueryInitializeEXT(query, scene, gl_RayFlagsCullBackFacingTrianglesEXT, MASK_VISIBLE, origin, tMin, direction, tMax);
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
	hit.objectToWorld = rayQueryGetIntersectionObjectToWorldEXT(query, true);
	hit.worldToObject = rayQueryGetIntersectionWorldToObjectEXT(query, true);
	return true;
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
