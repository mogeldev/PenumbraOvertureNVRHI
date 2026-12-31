// Scramble a low-discrepancy sequence once per pixel. Consecutive frames
// cover the reflection lobe more evenly than independent random samples.
vec2 ReflectionSample()
{
	uvec2 pixel = uvec2(gl_FragCoord.xy);
	seed = (pixel.x * 1973u + pixel.y * 9277u) | 1u;
	vec2 offset = vec2(Random(), Random());
	return fract(offset + float(effects.z % 4096u) * vec2(0.754877666, 0.569840296));
}

vec3 TraceReflection(Surface s, float roughness, vec2 xi, out float dist)
{
	vec3 n = normalize(s.normal);
	vec3 u = normalize(cross(n, abs(n.y) < 0.9 ? vec3(0,1,0) : vec3(1,0,0)));
	vec3 v = cross(n, u);
	float a = roughness * roughness, r = xi.x, angle = xi.y * 6.2831853;
	float up = sqrt((1.0 - r) / (1.0 + (a * a - 1.0) * r)), side = sqrt(max(1.0 - up * up, 0.0));
	vec3 small = (u * cos(angle) + v * sin(angle)) * side + n * up;
	vec3 direction = reflect(-s.toEye, small);
	float under = dot(direction, s.faceNormal);
	if(under < 0.0) direction -= s.faceNormal * (2.0 * under);
	return BouncedLight(s.position + s.faceNormal * 0.002, direction, true, dist);
}
