/** Display values for the modern light */
vec3 ToDisplay(vec3 light, float exposure)
{
	// Keeps dark colors as they are and lets bright ones fade to white
	const float white = 8.0;
	vec3 c = light * exposure;
	c = min(c * (1.0 + c / (white * white)) / (1.0 + c), vec3(1.0));
	return pow(c, vec3(1.0 / 2.2));
}
