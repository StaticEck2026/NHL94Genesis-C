#pragma once

// Metal Shading Language source for the Metal renderer, compiled when the renderer starts.
// The maths matches the software renderer (SoftwareRendererAPI.cpp, PostProcess.cpp).
namespace Slapshot::MetalShaders {

	inline constexpr const char* Source = R"METAL(
#include <metal_stdlib>
using namespace metal;

// ---- Quads ------------------------------------------------------------------------------------

struct QuadVertexIn
{
	float3 Position [[attribute(0)]];
	float4 Color [[attribute(1)]];
	float2 TexCoord [[attribute(2)]];
	float TexIndex [[attribute(3)]];
	float PaletteRow [[attribute(4)]];
	int EntityID [[attribute(5)]];
};

struct QuadVaryings
{
	float4 Position [[position]];
	float4 Color;
	float2 TexCoord;
	float TexIndex [[flat]];
	float PaletteRow [[flat]];
	int EntityID [[flat]];
};

struct SceneUniforms
{
	float4x4 ViewProjection;
};

// Per texture slot: 1 = linear filtering, 1 = repeat wrapping, 1 = palette-indexed.
struct TextureFlags
{
	uint Linear[16];
	uint Repeat[16];
	uint Indexed[16];
};

struct ColorOut
{
	float4 Color [[color(0)]];
};

struct ColorAndIDOut
{
	float4 Color [[color(0)]];
	int EntityID [[color(1)]];
};

vertex QuadVaryings QuadVertex(QuadVertexIn in [[stage_in]], constant SceneUniforms& uniforms [[buffer(1)]])
{
	QuadVaryings out;
	out.Position = uniforms.ViewProjection * float4(in.Position, 1.0);
	out.Color = in.Color;
	out.TexCoord = in.TexCoord;
	out.TexIndex = in.TexIndex;
	out.PaletteRow = in.PaletteRow;
	out.EntityID = in.EntityID;
	return out;
}

static int2 FetchCoordinate(float2 uv, uint2 size, bool repeat)
{
	int2 coordinate = int2(floor(uv * float2(size)));
	int2 extent = int2(size);
	if (repeat)
		return ((coordinate % extent) + extent) % extent;
	return clamp(coordinate, int2(0), extent - 1);
}

static float4 ShadeQuad(QuadVaryings in, texture2d<float> texture, uint slot, texture2d<float> palette, constant TextureFlags& flags, thread bool& discardIt)
{
	discardIt = false;
	float4 color = in.Color;

	if (flags.Indexed[slot] != 0)
	{
		// Indexed art without a palette row draws nothing (as in the software renderer).
		if (in.PaletteRow < 0.0)
		{
			discardIt = true;
			return color;
		}
		uint2 size = uint2(texture.get_width(), texture.get_height());
		int2 coordinate = FetchCoordinate(in.TexCoord, size, flags.Repeat[slot] != 0);
		uint index = uint(round(texture.read(uint2(coordinate)).r * 255.0));
		uint2 paletteSize = uint2(palette.get_width(), palette.get_height());
		uint2 entry = min(uint2(index, uint(in.PaletteRow)), paletteSize - 1);
		color *= palette.read(entry);
	}
	else
	{
		constexpr sampler nearestClamp(filter::nearest, address::clamp_to_edge);
		constexpr sampler nearestRepeat(filter::nearest, address::repeat);
		constexpr sampler linearClamp(filter::linear, address::clamp_to_edge);
		constexpr sampler linearRepeat(filter::linear, address::repeat);
		bool linear = flags.Linear[slot] != 0;
		bool repeat = flags.Repeat[slot] != 0;
		float4 texel = linear ? (repeat ? texture.sample(linearRepeat, in.TexCoord) : texture.sample(linearClamp, in.TexCoord))
			: (repeat ? texture.sample(nearestRepeat, in.TexCoord) : texture.sample(nearestClamp, in.TexCoord));
		color *= texel;
	}

	discardIt = !(color.a > 0.0);
	return color;
}

fragment ColorOut QuadFragment(QuadVaryings in [[stage_in]], array<texture2d<float>, 16> textures [[texture(0)]],
	texture2d<float> palette [[texture(16)]], constant TextureFlags& flags [[buffer(0)]])
{
	bool discardIt;
	uint slot = min(uint(in.TexIndex), 15u);
	float4 color = ShadeQuad(in, textures[slot], slot, palette, flags, discardIt);
	if (discardIt)
		discard_fragment();
	return { color };
}

fragment ColorAndIDOut QuadFragmentWithID(QuadVaryings in [[stage_in]], array<texture2d<float>, 16> textures [[texture(0)]],
	texture2d<float> palette [[texture(16)]], constant TextureFlags& flags [[buffer(0)]])
{
	bool discardIt;
	uint slot = min(uint(in.TexIndex), 15u);
	float4 color = ShadeQuad(in, textures[slot], slot, palette, flags, discardIt);
	if (discardIt)
		discard_fragment();
	return { color, in.EntityID };
}

// ---- Circles ----------------------------------------------------------------------------------

struct CircleVertexIn
{
	float3 WorldPosition [[attribute(0)]];
	float3 LocalPosition [[attribute(1)]];
	float4 Color [[attribute(2)]];
	float Thickness [[attribute(3)]];
	float Fade [[attribute(4)]];
	int EntityID [[attribute(5)]];
};

struct CircleVaryings
{
	float4 Position [[position]];
	float3 LocalPosition;
	float4 Color [[flat]];
	float Thickness [[flat]];
	float Fade [[flat]];
	int EntityID [[flat]];
};

vertex CircleVaryings CircleVertex(CircleVertexIn in [[stage_in]], constant SceneUniforms& uniforms [[buffer(1)]])
{
	CircleVaryings out;
	out.Position = uniforms.ViewProjection * float4(in.WorldPosition, 1.0);
	out.LocalPosition = in.LocalPosition;
	out.Color = in.Color;
	out.Thickness = in.Thickness;
	out.Fade = in.Fade;
	out.EntityID = in.EntityID;
	return out;
}

static float4 ShadeCircle(CircleVaryings in)
{
	float fade = max(in.Fade, 1.0e-5);
	float distance = 1.0 - length(in.LocalPosition.xy);
	float circle = smoothstep(0.0, fade, distance) * smoothstep(in.Thickness + fade, in.Thickness, distance);
	float4 color = in.Color;
	color.a *= circle;
	return color;
}

fragment ColorOut CircleFragment(CircleVaryings in [[stage_in]])
{
	float4 color = ShadeCircle(in);
	if (!(color.a > 0.0))
		discard_fragment();
	return { color };
}

fragment ColorAndIDOut CircleFragmentWithID(CircleVaryings in [[stage_in]])
{
	float4 color = ShadeCircle(in);
	if (!(color.a > 0.0))
		discard_fragment();
	return { color, in.EntityID };
}

// ---- User interface ---------------------------------------------------------------------------

struct UIVertexIn
{
	float2 Position [[attribute(0)]];
	float2 TexCoord [[attribute(1)]];
	uchar4 Color [[attribute(2)]];
};

struct UIVaryings
{
	float4 Position [[position]];
	float2 TexCoord;
	float4 Color;
};

struct UIUniforms
{
	float2 TargetSize;
};

vertex UIVaryings UIVertex(UIVertexIn in [[stage_in]], constant UIUniforms& uniforms [[buffer(1)]])
{
	UIVaryings out;
	out.Position = float4(in.Position.x / uniforms.TargetSize.x * 2.0 - 1.0, 1.0 - in.Position.y / uniforms.TargetSize.y * 2.0, 0.0, 1.0);
	out.TexCoord = in.TexCoord;
	out.Color = float4(in.Color) / 255.0;
	return out;
}

fragment ColorOut UIFragment(UIVaryings in [[stage_in]], texture2d<float> texture [[texture(0)]])
{
	constexpr sampler nearest(filter::nearest, address::clamp_to_edge);
	float4 color = in.Color * texture.sample(nearest, in.TexCoord);
	if (!(color.a > 0.0))
		discard_fragment();
	return { color };
}

fragment ColorAndIDOut UIFragmentWithID(UIVaryings in [[stage_in]], texture2d<float> texture [[texture(0)]])
{
	constexpr sampler nearest(filter::nearest, address::clamp_to_edge);
	float4 color = in.Color * texture.sample(nearest, in.TexCoord);
	if (!(color.a > 0.0))
		discard_fragment();
	// User interface pixels are never pickable.
	return { color, -1 };
}

// ---- Presentation: scaling, bloom and CRT -----------------------------------------------------

struct FullscreenVaryings
{
	float4 Position [[position]];
	float2 UV;
};

// One triangle covering the viewport; UV 0..1 across it, v = 0 at the top.
vertex FullscreenVaryings FullscreenVertex(uint id [[vertex_id]])
{
	float2 corner = float2((id << 1) & 2, id & 2);
	FullscreenVaryings out;
	out.Position = float4(corner * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
	out.UV = corner;
	return out;
}

struct PostUniforms
{
	uint CRTEnabled;
	float ScanlineIntensity;
	float MaskIntensity;
	float Vignette;
	uint BloomEnabled;
	float BloomIntensity;
	uint Linear;
	float SourceHeight;
};

fragment float4 PresentFragment(FullscreenVaryings in [[stage_in]], texture2d<float> source [[texture(0)]], texture2d<float> bloom [[texture(1)]],
	constant PostUniforms& post [[buffer(0)]])
{
	constexpr sampler nearestSampler(filter::nearest, address::clamp_to_edge);
	constexpr sampler linearSampler(filter::linear, address::clamp_to_edge);
	float3 color = post.Linear != 0 ? source.sample(linearSampler, in.UV).rgb : source.sample(nearestSampler, in.UV).rgb;

	if (post.BloomEnabled != 0)
		color += bloom.sample(linearSampler, in.UV).rgb * post.BloomIntensity;

	if (post.CRTEnabled != 0)
	{
		float sourceY = in.UV.y * post.SourceHeight;
		float phase = sourceY - floor(sourceY);
		float beam = 0.5 - 0.5 * cos(2.0 * M_PI_F * phase);
		color *= 1.0 - post.ScanlineIntensity * (1.0 - beam);

		float3 mask = float3(1.0 - post.MaskIntensity);
		uint column = uint(in.Position.x) % 3;
		mask[column] = 1.0;
		color *= mask;

		float2 centered = in.UV - float2(0.5);
		color *= 1.0 - post.Vignette * dot(centered, centered) * 2.0;
	}
	return float4(saturate(color), 1.0);
}

struct BloomUniforms
{
	float Threshold;
	float2 Direction;
	int HalfSize;
	float Weights[33];
};

// Pass 1 (Direction = 0, 0): the bright part of the source. Passes 2 and 3: a separable
// Gaussian blur along Direction (in texels).
fragment float4 BloomFragment(FullscreenVaryings in [[stage_in]], texture2d<float> source [[texture(0)]], constant BloomUniforms& bloom [[buffer(0)]])
{
	uint2 size = uint2(source.get_width(), source.get_height());
	int2 texel = int2(clamp(in.UV * float2(size), float2(0.0), float2(size) - 1.0));
	if (bloom.Direction.x == 0.0 && bloom.Direction.y == 0.0)
	{
		float3 color = source.read(uint2(texel)).rgb;
		float luminance = dot(color, float3(0.2126, 0.7152, 0.0722));
		float excess = max(0.0, luminance - bloom.Threshold);
		return float4(luminance > 0.0 ? color * (excess / luminance) : float3(0.0), 1.0);
	}

	float3 sum = float3(0.0);
	for (int k = -bloom.HalfSize; k <= bloom.HalfSize; k++)
	{
		int2 at = clamp(texel + int2(bloom.Direction) * k, int2(0), int2(size) - 1);
		sum += source.read(uint2(at)).rgb * bloom.Weights[k + bloom.HalfSize];
	}
	return float4(sum, 1.0);
}
)METAL";

}
