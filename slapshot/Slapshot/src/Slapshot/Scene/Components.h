#pragma once

#include "Slapshot/Core/UUID.h"
#include "Slapshot/Renderer/Palette.h"
#include "Slapshot/Renderer/Texture.h"
#include "Slapshot/Scene/SceneCamera.h"

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/quaternion.hpp>

#include <string>
#include <vector>

namespace Slapshot {

	namespace MegaDrive {
		class ModuleInstance;
	}
	class AudioClip;

	// Asset references are stored as paths relative to the project's asset directory. The
	// matching Ref<> members are a cache filled in by the scene; they are never serialized.

	struct IDComponent
	{
		UUID ID;

		IDComponent() = default;
		IDComponent(const IDComponent&) = default;
		IDComponent(UUID id)
			: ID(id)
		{
		}
	};

	struct TagComponent
	{
		std::string Tag;

		TagComponent() = default;
		TagComponent(const TagComponent&) = default;
		TagComponent(const std::string& tag)
			: Tag(tag)
		{
		}
	};

	struct TransformComponent
	{
		glm::vec3 Translation = { 0.0f, 0.0f, 0.0f };
		// Euler angles in radians. 2D scenes rotate about z.
		glm::vec3 Rotation = { 0.0f, 0.0f, 0.0f };
		glm::vec3 Scale = { 1.0f, 1.0f, 1.0f };

		TransformComponent() = default;
		TransformComponent(const TransformComponent&) = default;
		TransformComponent(const glm::vec3& translation)
			: Translation(translation)
		{
		}

		glm::mat4 GetTransform() const
		{
			glm::mat4 rotation = glm::toMat4(glm::quat(Rotation));

			return glm::translate(glm::mat4(1.0f), Translation)
				* rotation
				* glm::scale(glm::mat4(1.0f), Scale);
		}
	};

	struct SpriteRendererComponent
	{
		glm::vec4 Color{ 1.0f, 1.0f, 1.0f, 1.0f };
		std::string TexturePath;
		float TilingFactor = 1.0f;
		// Part of the texture to draw, in pixels (x, y of the top-left corner, width, height).
		// A zero size means the whole texture.
		glm::vec4 SourceRect{ 0.0f };
		bool FlipX = false;
		bool FlipY = false;
		// Higher layers draw on top. Within a layer, larger z draws on top.
		int32_t SortingLayer = 0;
		TextureFilter Filter = TextureFilter::Nearest;

		// Palette-indexed drawing: the texture's pixels are matched to `PaletteRow` of the palette
		// once at load time, and coloured from the palette's current colours every frame.
		std::string PalettePath;
		int32_t PaletteRow = 0;

		Ref<Texture2D> Texture;
		Ref<Palette> PaletteAsset;

		SpriteRendererComponent() = default;
		SpriteRendererComponent(const SpriteRendererComponent&) = default;
		SpriteRendererComponent(const glm::vec4& color)
			: Color(color)
		{
		}
	};

	struct SpriteAnimationFrame
	{
		// Pixels: x, y of the top-left corner, width, height.
		glm::vec4 SourceRect{ 0.0f };
		// Seconds this frame stays on screen.
		float Duration = 0.1f;
	};

	struct SpriteAnimation
	{
		std::string Name;
		std::vector<SpriteAnimationFrame> Frames;
		bool Loop = true;
	};

	// Frame-based animation: drives the SourceRect of the entity's SpriteRendererComponent.
	struct SpriteAnimatorComponent
	{
		std::vector<SpriteAnimation> Animations;
		// Index into Animations; -1 plays nothing.
		int32_t CurrentAnimation = 0;
		bool Playing = true;
		float Speed = 1.0f;

		// Runtime state
		uint32_t CurrentFrame = 0;
		float FrameTime = 0.0f;
		bool Finished = false;

		SpriteAnimatorComponent() = default;
		SpriteAnimatorComponent(const SpriteAnimatorComponent&) = default;

		// Starts the named animation from its first frame. Returns false when there is none.
		bool Play(const std::string& name);
		// Builds an animation from a row of equally sized cells in a sprite sheet.
		void AddFromGrid(const std::string& name, uint32_t firstColumn, uint32_t row, uint32_t frameCount, glm::vec2 cellSize, float frameDuration, bool loop = true);
	};

	struct CircleRendererComponent
	{
		glm::vec4 Color{ 1.0f, 1.0f, 1.0f, 1.0f };
		float Thickness = 1.0f;
		float Fade = 0.005f;
		int32_t SortingLayer = 0;

		CircleRendererComponent() = default;
		CircleRendererComponent(const CircleRendererComponent&) = default;
	};

	struct TextComponent
	{
		std::string Text;
		glm::vec4 Color{ 1.0f };
		int32_t SortingLayer = 0;

		TextComponent() = default;
		TextComponent(const TextComponent&) = default;
		TextComponent(const std::string& text)
			: Text(text)
		{
		}
	};

	struct CameraComponent
	{
		SceneCamera Camera;
		bool Primary = true;
		bool FixedAspectRatio = false;

		CameraComponent() = default;
		CameraComponent(const CameraComponent&) = default;
	};

	// One cell of a tilemap layer, packed into 32 bits.
	namespace Tile {

		constexpr uint32_t Empty = 0;
		// Tile number in the tileset plus one (so zero means empty).
		constexpr uint32_t IndexMask = 0x0000FFFF;
		constexpr uint32_t PaletteShift = 16;
		constexpr uint32_t PaletteMask = 0x00FF0000;
		// Drawn on the layer's HighPrioritySortingLayer instead of its SortingLayer.
		constexpr uint32_t Priority = 0x10000000;
		constexpr uint32_t FlipX = 0x20000000;
		constexpr uint32_t FlipY = 0x40000000;

		constexpr uint32_t Make(uint32_t tileIndex, bool flipX = false, bool flipY = false, bool priority = false, uint32_t paletteRow = 0)
		{
			return ((tileIndex + 1) & IndexMask) | ((paletteRow << PaletteShift) & PaletteMask)
				| (flipX ? FlipX : 0) | (flipY ? FlipY : 0) | (priority ? Priority : 0);
		}

	}

	struct TilemapLayer
	{
		std::string Name = "Layer";
		uint32_t Width = 0;
		uint32_t Height = 0;
		// Row-major, Width * Height cells, row 0 at the top.
		std::vector<uint32_t> Tiles;
		// Scroll position in pixels: the layer is shifted left/up by this amount.
		glm::vec2 Scroll{ 0.0f };
		// Repeat the layer endlessly when scrolled, as Mega Drive planes do.
		bool Wrap = false;
		bool Visible = true;
		int32_t SortingLayer = 0;
		// Where tiles with the priority bit draw (above sprites on lower layers).
		int32_t HighPrioritySortingLayer = 0;

		uint32_t GetTile(uint32_t x, uint32_t y) const
		{
			return x < Width && y < Height ? Tiles[static_cast<size_t>(y) * Width + x] : Tile::Empty;
		}

		void SetTile(uint32_t x, uint32_t y, uint32_t tile)
		{
			if (x < Width && y < Height)
				Tiles[static_cast<size_t>(y) * Width + x] = tile;
		}

		void Resize(uint32_t width, uint32_t height);
	};

	// A multi-layer tile map. The entity's translation is the map's top-left corner; tiles extend
	// right and down. One tile is TileWidth / PixelsPerUnit world units wide.
	struct TilemapComponent
	{
		static constexpr uint32_t MaxLayerSize = 4096;

		std::string TilesetPath;
		uint32_t TileWidth = 8;
		uint32_t TileHeight = 8;
		float PixelsPerUnit = 8.0f;
		std::vector<TilemapLayer> Layers;
		// Optional palette for indexed tilesets.
		std::string PalettePath;

		Ref<Texture2D> Tileset;
		Ref<Palette> PaletteAsset;

		TilemapComponent() = default;
		TilemapComponent(const TilemapComponent&) = default;
	};

	// Physics

	struct Rigidbody2DComponent
	{
		enum class BodyType { Static = 0, Dynamic, Kinematic };
		BodyType Type = BodyType::Static;
		bool FixedRotation = false;
		float GravityScale = 1.0f;
		float LinearDamping = 0.0f;
		float AngularDamping = 0.0f;
		// Continuous collision detection for fast-moving bodies.
		bool Bullet = false;

		Rigidbody2DComponent() = default;
		Rigidbody2DComponent(const Rigidbody2DComponent&) = default;
	};

	struct BoxCollider2DComponent
	{
		glm::vec2 Offset = { 0.0f, 0.0f };
		// Half extents, relative to the entity's scale.
		glm::vec2 Size = { 0.5f, 0.5f };

		float Density = 1.0f;
		float Friction = 0.5f;
		float Restitution = 0.0f;
		float RestitutionThreshold = 0.5f;
		// Sensors report contacts but do not collide.
		bool IsSensor = false;

		BoxCollider2DComponent() = default;
		BoxCollider2DComponent(const BoxCollider2DComponent&) = default;
	};

	struct CircleCollider2DComponent
	{
		glm::vec2 Offset = { 0.0f, 0.0f };
		// Relative to the entity's x scale.
		float Radius = 0.5f;

		float Density = 1.0f;
		float Friction = 0.5f;
		float Restitution = 0.0f;
		float RestitutionThreshold = 0.5f;
		bool IsSensor = false;

		CircleCollider2DComponent() = default;
		CircleCollider2DComponent(const CircleCollider2DComponent&) = default;
	};

	struct ScriptComponent
	{
		// Lua file, relative to the project's asset directory.
		std::string ScriptPath;

		ScriptComponent() = default;
		ScriptComponent(const ScriptComponent&) = default;
		ScriptComponent(const std::string& scriptPath)
			: ScriptPath(scriptPath)
		{
		}
	};

	struct AudioSourceComponent
	{
		std::string ClipPath;
		float Volume = 1.0f;
		// -1 = left, 0 = centre, 1 = right.
		float Pan = 0.0f;
		bool Loop = false;
		bool PlayOnStart = true;

		Ref<AudioClip> Clip;
		// Handle of the playing voice, 0 when not playing.
		uint32_t Voice = 0;

		AudioSourceComponent() = default;
		AudioSourceComponent(const AudioSourceComponent&) = default;
	};

	// Runs a Mega Drive module (a ROM, an assembly or C project) and shows its video output on a
	// quad the size of the entity's scale.
	struct MegaDriveComponent
	{
		// Module definition (.ssmd), ROM, or source file, relative to the project's asset directory.
		std::string ModulePath;
		bool PAL = false;
		bool Running = true;
		// Keyboard and gamepads drive the console's controller ports.
		bool AcceptInput = true;
		float Volume = 1.0f;
		int32_t SortingLayer = 0;
		// Optional palette asset that is overwritten with the console's colour RAM every frame, so
		// native sprites drawn with it follow the Mega Drive program's colours.
		std::string MirrorPalettePath;

		Ref<MegaDrive::ModuleInstance> Runtime;
		Ref<Texture2D> Display;
		Ref<Palette> MirrorPalette;
		// Why the module could not start; it is not retried until the component changes.
		std::string Error;

		MegaDriveComponent() = default;
		MegaDriveComponent(const MegaDriveComponent&) = default;
	};

	template<typename... Component>
	struct ComponentGroup
	{
	};

	// Every component that can be added to, copied with and serialized for an entity
	// (IDComponent and TagComponent are always present and handled separately).
	using AllComponents =
		ComponentGroup<TransformComponent, SpriteRendererComponent, SpriteAnimatorComponent,
			CircleRendererComponent, TextComponent, CameraComponent, TilemapComponent,
			Rigidbody2DComponent, BoxCollider2DComponent, CircleCollider2DComponent,
			ScriptComponent, AudioSourceComponent, MegaDriveComponent>;

}
