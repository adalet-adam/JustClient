#version 450
#extension GL_ARB_separate_shader_objects : enable

layout(binding = 0) uniform sampler2D gTextureSampler;

layout(location = 0) noperspective in vec2 texCoord;
layout(location = 1) noperspective in vec4 vertColor;

layout(location = 0) out vec4 FragClr;

void main()
{
	vec3 c = texture(gTextureSampler, texCoord).rgb;

	// Live GPU Contrast-Adaptive Sharpening (5-tap CAS)
	if(vertColor.g > 0.001)
	{
		vec2 px = 1.0 / vec2(textureSize(gTextureSampler, 0));
		vec3 n = texture(gTextureSampler, texCoord + vec2(0.0, -px.y)).rgb;
		vec3 s = texture(gTextureSampler, texCoord + vec2(0.0, px.y)).rgb;
		vec3 w = texture(gTextureSampler, texCoord + vec2(-px.x, 0.0)).rgb;
		vec3 e = texture(gTextureSampler, texCoord + vec2(px.x, 0.0)).rgb;
		vec3 mn = min(c, min(min(n, s), min(w, e)));
		vec3 mx = max(c, max(max(n, s), max(w, e)));
		vec3 amp = clamp(min(mn, 1.0 - mx) / max(mx, vec3(0.001)), 0.0, 1.0);
		vec3 weight = sqrt(amp) * (-0.18 * vertColor.g);
		c = clamp((c + (n + s + w + e) * weight) / (1.0 + 4.0 * weight), 0.0, 1.0);
	}

	// Live perceptual Color Vibrance
	float vib = vertColor.r * 0.85;
	if(vib > 0.001)
	{
		float maxC = max(c.r, max(c.g, c.b));
		float minC = min(c.r, min(c.g, c.b));
		float sat = maxC - minC;
		float luma = dot(c, vec3(0.299, 0.587, 0.114));
		float factor = 1.0 + vib * (1.0 - sat);
		c = clamp(mix(vec3(luma), c, factor), 0.0, 1.0);
	}

	FragClr = vec4(c, 1.0);
}
