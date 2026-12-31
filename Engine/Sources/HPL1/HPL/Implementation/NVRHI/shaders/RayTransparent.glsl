// Transparent objects, particles, billboards and beams along a ray. Needs RayScene.glsl.

/** What one of them does to the light behind it, with display values */
struct Layer
{
	vec4 color;
	// BLEND_...
	uint blend;
	float dist;
};

// More of them behind each other can hardly be told apart in a reflection.
const int MAX_LAYERS = 4;

/** The next layers, sorted by distance. \param mask MASK_... \return their number */
int FindLayers(uint mask, vec3 origin, vec3 direction, float tMin, float tMax, out Layer layers[MAX_LAYERS])
{
	int count = 0;
	rayQueryEXT query;
	rayQueryInitializeEXT(query, scene, gl_RayFlagsNoOpaqueEXT | gl_RayFlagsCullBackFacingTrianglesEXT, mask, origin, tMin, direction, tMax);
	// No hit is ever confirmed, so the ray goes through all of them.
	while(rayQueryProceedEXT(query))
	{
		if(rayQueryGetIntersectionTypeEXT(query, false) != gl_RayQueryCandidateIntersectionTriangleEXT) continue;
		float dist = rayQueryGetIntersectionTEXT(query, false);
		if(count == MAX_LAYERS && dist >= layers[count - 1].dist) continue;

		Instance i = instances[rayQueryGetIntersectionInstanceCustomIndexEXT(query, false)];
		uvec3 tri = LoadTriangle(i, rayQueryGetIntersectionPrimitiveIndexEXT(query, false));
		vec2 b = rayQueryGetIntersectionBarycentricsEXT(query, false);

		Layer layer;
		layer.dist = dist;
		layer.blend = (i.flags >> INSTANCE_BLEND_SHIFT) & 7u;
		float level = max(float(textureQueryLevels(TEXTURE(i.diffuseMap))) - 8.0, 0.0);
		vec4 color = textureLod(TEXTURE(i.diffuseMap), LoadTexCoord(i, tri, b), level);
		if(i.colors != uvec2(0))
			color *= clamp(LoadVec4(i.colors, tri.x) * (1.0 - b.x - b.y) + LoadVec4(i.colors, tri.y) * b.x +
								LoadVec4(i.colors, tri.z) * b.y, 0.0, 1.0);

		layer.color = color;

		int place = min(count, MAX_LAYERS - 1);
		for(; place > 0 && layers[place - 1].dist > dist; --place) layers[place] = layers[place - 1];
		layers[place] = layer;
		count = min(count + 1, MAX_LAYERS);
	}
	return count;
}
