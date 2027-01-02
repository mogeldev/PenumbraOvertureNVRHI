// Light with this value is white.
const float WHITE = 8.0;
// With this exposure the colors of the normal renderer stay as they are.
const float NEUTRAL_EXPOSURE = 0.8;

/** Display values for the modern light */
vec3 ToDisplay(vec3 light, float exposure)
{
	// Keeps dark colors as they are and lets bright ones fade to white
	vec3 c = light * exposure;
	c = min(c * (1.0 + c / (WHITE * WHITE)) / (1.0 + c), vec3(1.0));
	return pow(c, vec3(1.0 / 2.2));
}

/** The light with the exposure that has these display values */
vec3 FromDisplay(vec3 color)
{
	const float square = WHITE * WHITE;
	vec3 c = pow(clamp(color, 0.0, 1.0), vec3(2.2)), rest = 1.0 - c;
	return 0.5 * square * (sqrt(rest * rest + 4.0 * c / square) - rest);
}

/**
 * How the normal renderer draws a color with this exposure. The exposure is for linear light and
 * these are display values. Never darker than in the game, or the sky and the fog would be darker
 * than the bright ground below them.
 */
vec3 ExposedColor(vec3 color, float exposure)
{
	return min(clamp(color, 0.0, 1.0) * pow(max(exposure / NEUTRAL_EXPOSURE, 1.0), 1.0 / 2.2), vec3(1.0));
}
