#include "Slapshot/Core/JsonUtils.h"
#include "Slapshot/Scene/ComponentRegistry.h"

#include <cmath>
#include <limits>

namespace Slapshot {

	namespace {

		using Json = nlohmann::json;

		// Reads optional fields from a JSON object, recording the first error.
		class FieldReader
		{
		public:
			FieldReader(const Json& json, std::string& error, const char* component)
				: m_Json(json), m_Error(error), m_Component(component)
			{
				if (!json.is_object())
					Fail("", "expected an object");
			}

			bool IsOk() const { return m_Ok; }
			bool Has(const char* key) const { return m_Ok && m_Json.contains(key); }
			const Json& Get(const char* key) const { return m_Json[key]; }

			void Fail(const char* key, const std::string& message)
			{
				if (!m_Ok)
					return;
				m_Ok = false;
				m_Error = key[0] ? std::format("{}.{}: {}", m_Component, key, message) : std::format("{}: {}", m_Component, message);
			}

			void Field(const char* key, bool& value)
			{
				if (!Has(key))
					return;
				if (!Get(key).is_boolean())
					return Fail(key, "expected true or false");
				value = Get(key).get<bool>();
			}

			void Field(const char* key, float& value)
			{
				if (!Has(key))
					return;
				float parsed;
				if (!ParseFloat(Get(key), parsed))
					return Fail(key, "expected a finite number");
				value = parsed;
			}

			void Field(const char* key, int32_t& value)
			{
				if (!Has(key))
					return;
				const Json& node = Get(key);
				if (!IsInt64(node) || node.get<int64_t>() < std::numeric_limits<int32_t>::min() || node.get<int64_t>() > std::numeric_limits<int32_t>::max())
					return Fail(key, "expected an integer");
				value = node.get<int32_t>();
			}

			void Field(const char* key, uint32_t& value, uint32_t min = 0, uint32_t max = std::numeric_limits<uint32_t>::max())
			{
				if (!Has(key))
					return;
				const Json& node = Get(key);
				if (!IsInt64(node) || node.get<int64_t>() < static_cast<int64_t>(min) || node.get<int64_t>() > static_cast<int64_t>(max))
					return Fail(key, std::format("expected an integer between {} and {}", min, max));
				value = node.get<uint32_t>();
			}

			void Field(const char* key, std::string& value)
			{
				if (!Has(key))
					return;
				if (!Get(key).is_string())
					return Fail(key, "expected a string");
				value = Get(key).get<std::string>();
			}

			template<glm::length_t N>
			void Field(const char* key, glm::vec<N, float>& value)
			{
				if (!Has(key))
					return;
				glm::vec<N, float> parsed;
				if (!ParseVector(Get(key), parsed))
					return Fail(key, std::format("expected an array of {} finite numbers", N));
				value = parsed;
			}

			template<glm::length_t N>
			static bool ParseVector(const Json& node, glm::vec<N, float>& value)
			{
				if (!node.is_array() || node.size() != static_cast<size_t>(N))
					return false;
				for (glm::length_t i = 0; i < N; i++)
				{
					if (!ParseFloat(node[static_cast<size_t>(i)], value[i]))
						return false;
				}
				return true;
			}

			// Integers beyond int64 would wrap when read as signed; reject them outright.
			static bool IsInt64(const Json& node)
			{
				if (!node.is_number_integer())
					return false;
				return !node.is_number_unsigned() || node.get<uint64_t>() <= static_cast<uint64_t>(std::numeric_limits<int64_t>::max());
			}

			static bool ParseFloat(const Json& node, float& value)
			{
				if (!node.is_number())
					return false;
				double parsed = node.get<double>();
				if (!std::isfinite(parsed) || std::abs(parsed) > static_cast<double>(std::numeric_limits<float>::max()))
					return false;
				value = static_cast<float>(parsed);
				return true;
			}
		private:
			const Json& m_Json;
			std::string& m_Error;
			const char* m_Component;
			bool m_Ok = true;
		};

		template<glm::length_t N>
		Json ToJson(const glm::vec<N, float>& value)
		{
			Json array = Json::array();
			for (glm::length_t i = 0; i < N; i++)
				array.push_back(value[i]);
			return array;
		}

		template<typename T>
		bool HasComponent(Entity entity)
		{
			return entity.HasComponent<T>();
		}

		template<typename T>
		void AddComponent(Entity entity)
		{
			if (!entity.HasComponent<T>())
				entity.AddComponent<T>();
		}

		template<typename T>
		void RemoveComponent(Entity entity)
		{
			if (entity.HasComponent<T>())
				entity.RemoveComponent<T>();
		}

		template<typename T>
		void CopyComponent(Entity source, Entity destination)
		{
			if (source.HasComponent<T>())
				destination.AddOrReplaceComponent<T>(source.GetComponent<T>());
		}

		// --- Transform -------------------------------------------------------------------------

		Json SerializeTransform(Entity entity)
		{
			auto& component = entity.GetComponent<TransformComponent>();
			return { { "Translation", ToJson(component.Translation) }, { "Rotation", ToJson(component.Rotation) }, { "Scale", ToJson(component.Scale) } };
		}

		bool DeserializeTransform(Entity entity, const Json& json, std::string& error)
		{
			TransformComponent component = entity.GetComponent<TransformComponent>();
			FieldReader reader(json, error, "Transform");
			reader.Field("Translation", component.Translation);
			reader.Field("Rotation", component.Rotation);
			reader.Field("Scale", component.Scale);
			if (!reader.IsOk())
				return false;
			entity.GetComponent<TransformComponent>() = component;
			// A moved body must be teleported, a rescaled one rebuilt.
			entity.GetScene()->MarkPhysicsDirty(entity);
			return true;
		}

		// --- SpriteRenderer --------------------------------------------------------------------

		const char* FilterToString(TextureFilter filter)
		{
			return filter == TextureFilter::Linear ? "Linear" : "Nearest";
		}

		Json SerializeSpriteRenderer(Entity entity)
		{
			auto& component = entity.GetComponent<SpriteRendererComponent>();
			return {
				{ "Color", ToJson(component.Color) }, { "TexturePath", component.TexturePath }, { "TilingFactor", component.TilingFactor },
				{ "SourceRect", ToJson(component.SourceRect) }, { "FlipX", component.FlipX }, { "FlipY", component.FlipY },
				{ "SortingLayer", component.SortingLayer }, { "Filter", FilterToString(component.Filter) },
				{ "PalettePath", component.PalettePath }, { "PaletteRow", component.PaletteRow }
			};
		}

		bool DeserializeSpriteRenderer(Entity entity, const Json& json, std::string& error)
		{
			SpriteRendererComponent component = entity.GetComponent<SpriteRendererComponent>();
			FieldReader reader(json, error, "SpriteRenderer");
			reader.Field("Color", component.Color);
			reader.Field("TexturePath", component.TexturePath);
			reader.Field("TilingFactor", component.TilingFactor);
			reader.Field("SourceRect", component.SourceRect);
			reader.Field("FlipX", component.FlipX);
			reader.Field("FlipY", component.FlipY);
			reader.Field("SortingLayer", component.SortingLayer);
			reader.Field("PalettePath", component.PalettePath);
			reader.Field("PaletteRow", component.PaletteRow);
			if (reader.Has("Filter"))
			{
				std::string filter;
				reader.Field("Filter", filter);
				if (filter == "Nearest")
					component.Filter = TextureFilter::Nearest;
				else if (filter == "Linear")
					component.Filter = TextureFilter::Linear;
				else
					reader.Fail("Filter", "expected \"Nearest\" or \"Linear\"");
			}
			if (reader.IsOk() && (component.PaletteRow < 0 || component.PaletteRow >= static_cast<int32_t>(Palette::MaxRows)))
				reader.Fail("PaletteRow", std::format("expected an integer between 0 and {}", Palette::MaxRows - 1));
			if (!reader.IsOk())
				return false;

			// Paths may have changed: drop the cached assets so they are resolved again.
			component.Texture.reset();
			component.PaletteAsset.reset();
			entity.GetComponent<SpriteRendererComponent>() = component;
			return true;
		}

		// --- SpriteAnimator --------------------------------------------------------------------

		Json SerializeSpriteAnimator(Entity entity)
		{
			auto& component = entity.GetComponent<SpriteAnimatorComponent>();
			Json animations = Json::array();
			for (const SpriteAnimation& animation : component.Animations)
			{
				Json frames = Json::array();
				for (const SpriteAnimationFrame& frame : animation.Frames)
					frames.push_back({ { "SourceRect", ToJson(frame.SourceRect) }, { "Duration", frame.Duration } });
				animations.push_back({ { "Name", animation.Name }, { "Loop", animation.Loop }, { "Frames", std::move(frames) } });
			}
			return {
				{ "Animations", std::move(animations) }, { "CurrentAnimation", component.CurrentAnimation },
				{ "Playing", component.Playing }, { "Speed", component.Speed }
			};
		}

		bool DeserializeSpriteAnimator(Entity entity, const Json& json, std::string& error)
		{
			SpriteAnimatorComponent component = entity.GetComponent<SpriteAnimatorComponent>();
			FieldReader reader(json, error, "SpriteAnimator");
			reader.Field("CurrentAnimation", component.CurrentAnimation);
			reader.Field("Playing", component.Playing);
			reader.Field("Speed", component.Speed);

			if (reader.Has("Animations"))
			{
				const Json& animations = reader.Get("Animations");
				if (!animations.is_array() || animations.size() > 1024)
					reader.Fail("Animations", "expected an array of at most 1024 animations");

				component.Animations.clear();
				for (size_t i = 0; reader.IsOk() && i < animations.size(); i++)
				{
					SpriteAnimation animation;
					std::string animationError;
					FieldReader animationReader(animations[i], animationError, "Animations[]");
					animationReader.Field("Name", animation.Name);
					animationReader.Field("Loop", animation.Loop);
					if (animationReader.Has("Frames"))
					{
						const Json& frames = animationReader.Get("Frames");
						if (!frames.is_array() || frames.size() > 4096)
							animationReader.Fail("Frames", "expected an array of at most 4096 frames");
						for (size_t f = 0; animationReader.IsOk() && f < frames.size(); f++)
						{
							SpriteAnimationFrame frame;
							FieldReader frameReader(frames[f], animationError, "Frames[]");
							frameReader.Field("SourceRect", frame.SourceRect);
							frameReader.Field("Duration", frame.Duration);
							if (frameReader.IsOk() && !(frame.Duration > 0.0f))
								frameReader.Fail("Duration", "must be greater than zero");
							if (!frameReader.IsOk())
								animationReader.Fail("Frames", animationError);
							animation.Frames.push_back(frame);
						}
					}
					if (!animationReader.IsOk())
						reader.Fail("Animations", animationError);
					component.Animations.push_back(std::move(animation));
				}
			}

			if (!reader.IsOk())
				return false;

			component.CurrentFrame = 0;
			component.FrameTime = 0.0f;
			component.Finished = false;
			entity.GetComponent<SpriteAnimatorComponent>() = std::move(component);
			return true;
		}

		// --- CircleRenderer --------------------------------------------------------------------

		Json SerializeCircleRenderer(Entity entity)
		{
			auto& component = entity.GetComponent<CircleRendererComponent>();
			return {
				{ "Color", ToJson(component.Color) }, { "Thickness", component.Thickness },
				{ "Fade", component.Fade }, { "SortingLayer", component.SortingLayer }
			};
		}

		bool DeserializeCircleRenderer(Entity entity, const Json& json, std::string& error)
		{
			CircleRendererComponent component = entity.GetComponent<CircleRendererComponent>();
			FieldReader reader(json, error, "CircleRenderer");
			reader.Field("Color", component.Color);
			reader.Field("Thickness", component.Thickness);
			reader.Field("Fade", component.Fade);
			reader.Field("SortingLayer", component.SortingLayer);
			if (!reader.IsOk())
				return false;
			entity.GetComponent<CircleRendererComponent>() = component;
			return true;
		}

		// --- Text ------------------------------------------------------------------------------

		Json SerializeText(Entity entity)
		{
			auto& component = entity.GetComponent<TextComponent>();
			return { { "Text", component.Text }, { "Color", ToJson(component.Color) }, { "SortingLayer", component.SortingLayer } };
		}

		bool DeserializeText(Entity entity, const Json& json, std::string& error)
		{
			TextComponent component = entity.GetComponent<TextComponent>();
			FieldReader reader(json, error, "Text");
			reader.Field("Text", component.Text);
			reader.Field("Color", component.Color);
			reader.Field("SortingLayer", component.SortingLayer);
			if (reader.IsOk() && component.Text.size() > 65536)
				reader.Fail("Text", "is longer than 65536 bytes");
			if (!reader.IsOk())
				return false;
			entity.GetComponent<TextComponent>() = std::move(component);
			return true;
		}

		// --- Camera ----------------------------------------------------------------------------

		Json SerializeCamera(Entity entity)
		{
			auto& component = entity.GetComponent<CameraComponent>();
			return {
				{ "OrthographicSize", component.Camera.GetOrthographicSize() }, { "OrthographicNear", component.Camera.GetOrthographicNearClip() },
				{ "OrthographicFar", component.Camera.GetOrthographicFarClip() }, { "Primary", component.Primary },
				{ "FixedAspectRatio", component.FixedAspectRatio }
			};
		}

		bool DeserializeCamera(Entity entity, const Json& json, std::string& error)
		{
			CameraComponent component = entity.GetComponent<CameraComponent>();
			float size = component.Camera.GetOrthographicSize();
			float nearClip = component.Camera.GetOrthographicNearClip();
			float farClip = component.Camera.GetOrthographicFarClip();

			FieldReader reader(json, error, "Camera");
			reader.Field("OrthographicSize", size);
			reader.Field("OrthographicNear", nearClip);
			reader.Field("OrthographicFar", farClip);
			reader.Field("Primary", component.Primary);
			reader.Field("FixedAspectRatio", component.FixedAspectRatio);
			if (reader.IsOk() && !(size > 0.0f))
				reader.Fail("OrthographicSize", "must be greater than zero");
			if (reader.IsOk() && nearClip == farClip)
				reader.Fail("OrthographicFar", "must differ from OrthographicNear");
			if (!reader.IsOk())
				return false;

			component.Camera.SetOrthographic(size, nearClip, farClip);
			entity.GetComponent<CameraComponent>() = component;
			return true;
		}

		// --- Tilemap ---------------------------------------------------------------------------

		Json SerializeTilemap(Entity entity)
		{
			auto& component = entity.GetComponent<TilemapComponent>();
			Json layers = Json::array();
			for (const TilemapLayer& layer : component.Layers)
			{
				layers.push_back({
					{ "Name", layer.Name }, { "Width", layer.Width }, { "Height", layer.Height }, { "Tiles", layer.Tiles },
					{ "Scroll", ToJson(layer.Scroll) }, { "Wrap", layer.Wrap }, { "Visible", layer.Visible },
					{ "SortingLayer", layer.SortingLayer }, { "HighPrioritySortingLayer", layer.HighPrioritySortingLayer }
				});
			}
			return {
				{ "TilesetPath", component.TilesetPath }, { "TileWidth", component.TileWidth }, { "TileHeight", component.TileHeight },
				{ "PixelsPerUnit", component.PixelsPerUnit }, { "PalettePath", component.PalettePath }, { "Layers", std::move(layers) }
			};
		}

		bool DeserializeTilemap(Entity entity, const Json& json, std::string& error)
		{
			TilemapComponent component = entity.GetComponent<TilemapComponent>();
			FieldReader reader(json, error, "Tilemap");
			reader.Field("TilesetPath", component.TilesetPath);
			reader.Field("TileWidth", component.TileWidth, 1, 1024);
			reader.Field("TileHeight", component.TileHeight, 1, 1024);
			reader.Field("PixelsPerUnit", component.PixelsPerUnit);
			reader.Field("PalettePath", component.PalettePath);
			if (reader.IsOk() && !(component.PixelsPerUnit > 0.0f))
				reader.Fail("PixelsPerUnit", "must be greater than zero");

			if (reader.Has("Layers"))
			{
				const Json& layers = reader.Get("Layers");
				if (!layers.is_array() || layers.size() > 64)
					reader.Fail("Layers", "expected an array of at most 64 layers");

				component.Layers.clear();
				for (size_t i = 0; reader.IsOk() && i < layers.size(); i++)
				{
					TilemapLayer layer;
					std::string layerError;
					FieldReader layerReader(layers[i], layerError, "Layers[]");
					layerReader.Field("Name", layer.Name);
					layerReader.Field("Width", layer.Width, 0, TilemapComponent::MaxLayerSize);
					layerReader.Field("Height", layer.Height, 0, TilemapComponent::MaxLayerSize);
					layerReader.Field("Scroll", layer.Scroll);
					layerReader.Field("Wrap", layer.Wrap);
					layerReader.Field("Visible", layer.Visible);
					layerReader.Field("SortingLayer", layer.SortingLayer);
					layerReader.Field("HighPrioritySortingLayer", layer.HighPrioritySortingLayer);

					size_t cellCount = static_cast<size_t>(layer.Width) * layer.Height;
					layer.Tiles.assign(cellCount, Tile::Empty);
					if (layerReader.Has("Tiles"))
					{
						const Json& tiles = layerReader.Get("Tiles");
						if (!tiles.is_array() || tiles.size() != cellCount)
						{
							layerReader.Fail("Tiles", std::format("expected an array of Width x Height = {} tile values", cellCount));
						}
						else
						{
							for (size_t t = 0; t < cellCount; t++)
							{
								auto tile = GetNonNegativeInteger(tiles[t]);
								if (!tile || *tile > std::numeric_limits<uint32_t>::max())
								{
									layerReader.Fail("Tiles", "tile values must be unsigned 32-bit integers");
									break;
								}
								layer.Tiles[t] = static_cast<uint32_t>(*tile);
							}
						}
					}

					if (!layerReader.IsOk())
						reader.Fail("Layers", layerError);
					component.Layers.push_back(std::move(layer));
				}
			}

			if (!reader.IsOk())
				return false;

			component.Tileset.reset();
			component.PaletteAsset.reset();
			entity.GetComponent<TilemapComponent>() = std::move(component);
			return true;
		}

		// --- Physics ---------------------------------------------------------------------------

		const char* BodyTypeToString(Rigidbody2DComponent::BodyType type)
		{
			switch (type)
			{
				case Rigidbody2DComponent::BodyType::Static:    return "Static";
				case Rigidbody2DComponent::BodyType::Dynamic:   return "Dynamic";
				case Rigidbody2DComponent::BodyType::Kinematic: return "Kinematic";
			}
			return "Static";
		}

		Json SerializeRigidbody2D(Entity entity)
		{
			auto& component = entity.GetComponent<Rigidbody2DComponent>();
			return {
				{ "BodyType", BodyTypeToString(component.Type) }, { "FixedRotation", component.FixedRotation },
				{ "GravityScale", component.GravityScale }, { "LinearDamping", component.LinearDamping },
				{ "AngularDamping", component.AngularDamping }, { "Bullet", component.Bullet }
			};
		}

		bool DeserializeRigidbody2D(Entity entity, const Json& json, std::string& error)
		{
			Rigidbody2DComponent component = entity.GetComponent<Rigidbody2DComponent>();
			FieldReader reader(json, error, "Rigidbody2D");
			reader.Field("FixedRotation", component.FixedRotation);
			reader.Field("GravityScale", component.GravityScale);
			reader.Field("LinearDamping", component.LinearDamping);
			reader.Field("AngularDamping", component.AngularDamping);
			reader.Field("Bullet", component.Bullet);
			if (reader.Has("BodyType"))
			{
				std::string type;
				reader.Field("BodyType", type);
				if (type == "Static")
					component.Type = Rigidbody2DComponent::BodyType::Static;
				else if (type == "Dynamic")
					component.Type = Rigidbody2DComponent::BodyType::Dynamic;
				else if (type == "Kinematic")
					component.Type = Rigidbody2DComponent::BodyType::Kinematic;
				else
					reader.Fail("BodyType", "expected \"Static\", \"Dynamic\" or \"Kinematic\"");
			}
			if (!reader.IsOk())
				return false;
			entity.GetComponent<Rigidbody2DComponent>() = component;
			entity.GetScene()->MarkPhysicsDirty(entity);
			return true;
		}

		template<typename Collider>
		void ReadColliderMaterial(FieldReader& reader, Collider& component)
		{
			reader.Field("Offset", component.Offset);
			reader.Field("Density", component.Density);
			reader.Field("Friction", component.Friction);
			reader.Field("Restitution", component.Restitution);
			reader.Field("RestitutionThreshold", component.RestitutionThreshold);
			reader.Field("IsSensor", component.IsSensor);
			if (reader.IsOk() && (component.Density < 0.0f || component.Friction < 0.0f || component.Restitution < 0.0f))
				reader.Fail("Density", "Density, Friction and Restitution must not be negative");
		}

		Json SerializeBoxCollider2D(Entity entity)
		{
			auto& component = entity.GetComponent<BoxCollider2DComponent>();
			return {
				{ "Offset", ToJson(component.Offset) }, { "Size", ToJson(component.Size) }, { "Density", component.Density },
				{ "Friction", component.Friction }, { "Restitution", component.Restitution },
				{ "RestitutionThreshold", component.RestitutionThreshold }, { "IsSensor", component.IsSensor }
			};
		}

		bool DeserializeBoxCollider2D(Entity entity, const Json& json, std::string& error)
		{
			BoxCollider2DComponent component = entity.GetComponent<BoxCollider2DComponent>();
			FieldReader reader(json, error, "BoxCollider2D");
			reader.Field("Size", component.Size);
			ReadColliderMaterial(reader, component);
			if (!reader.IsOk())
				return false;
			entity.GetComponent<BoxCollider2DComponent>() = component;
			entity.GetScene()->MarkPhysicsDirty(entity);
			return true;
		}

		Json SerializeCircleCollider2D(Entity entity)
		{
			auto& component = entity.GetComponent<CircleCollider2DComponent>();
			return {
				{ "Offset", ToJson(component.Offset) }, { "Radius", component.Radius }, { "Density", component.Density },
				{ "Friction", component.Friction }, { "Restitution", component.Restitution },
				{ "RestitutionThreshold", component.RestitutionThreshold }, { "IsSensor", component.IsSensor }
			};
		}

		bool DeserializeCircleCollider2D(Entity entity, const Json& json, std::string& error)
		{
			CircleCollider2DComponent component = entity.GetComponent<CircleCollider2DComponent>();
			FieldReader reader(json, error, "CircleCollider2D");
			reader.Field("Radius", component.Radius);
			ReadColliderMaterial(reader, component);
			if (!reader.IsOk())
				return false;
			entity.GetComponent<CircleCollider2DComponent>() = component;
			entity.GetScene()->MarkPhysicsDirty(entity);
			return true;
		}

		// --- Script ----------------------------------------------------------------------------

		Json SerializeScript(Entity entity)
		{
			return { { "ScriptPath", entity.GetComponent<ScriptComponent>().ScriptPath } };
		}

		bool DeserializeScript(Entity entity, const Json& json, std::string& error)
		{
			ScriptComponent component = entity.GetComponent<ScriptComponent>();
			FieldReader reader(json, error, "Script");
			reader.Field("ScriptPath", component.ScriptPath);
			if (!reader.IsOk())
				return false;
			entity.GetComponent<ScriptComponent>() = std::move(component);
			return true;
		}

		// --- AudioSource -----------------------------------------------------------------------

		Json SerializeAudioSource(Entity entity)
		{
			auto& component = entity.GetComponent<AudioSourceComponent>();
			return {
				{ "ClipPath", component.ClipPath }, { "Volume", component.Volume }, { "Pan", component.Pan },
				{ "Loop", component.Loop }, { "PlayOnStart", component.PlayOnStart }
			};
		}

		bool DeserializeAudioSource(Entity entity, const Json& json, std::string& error)
		{
			AudioSourceComponent component = entity.GetComponent<AudioSourceComponent>();
			FieldReader reader(json, error, "AudioSource");
			reader.Field("ClipPath", component.ClipPath);
			reader.Field("Volume", component.Volume);
			reader.Field("Pan", component.Pan);
			reader.Field("Loop", component.Loop);
			reader.Field("PlayOnStart", component.PlayOnStart);
			if (!reader.IsOk())
				return false;
			component.Clip.reset();
			entity.GetComponent<AudioSourceComponent>() = std::move(component);
			return true;
		}

		// --- MegaDrive -------------------------------------------------------------------------

		Json SerializeMegaDrive(Entity entity)
		{
			auto& component = entity.GetComponent<MegaDriveComponent>();
			return {
				{ "ModulePath", component.ModulePath }, { "PAL", component.PAL }, { "Running", component.Running },
				{ "AcceptInput", component.AcceptInput }, { "Volume", component.Volume },
				{ "SortingLayer", component.SortingLayer }, { "MirrorPalettePath", component.MirrorPalettePath }
			};
		}

		bool DeserializeMegaDrive(Entity entity, const Json& json, std::string& error)
		{
			MegaDriveComponent component = entity.GetComponent<MegaDriveComponent>();
			std::string previousModule = component.ModulePath;
			bool previousPAL = component.PAL;

			FieldReader reader(json, error, "MegaDrive");
			reader.Field("ModulePath", component.ModulePath);
			reader.Field("PAL", component.PAL);
			reader.Field("Running", component.Running);
			reader.Field("AcceptInput", component.AcceptInput);
			reader.Field("Volume", component.Volume);
			reader.Field("SortingLayer", component.SortingLayer);
			reader.Field("MirrorPalettePath", component.MirrorPalettePath);
			if (!reader.IsOk())
				return false;

			// A different program or video standard needs a fresh machine.
			if (component.ModulePath != previousModule || component.PAL != previousPAL)
			{
				component.Runtime.reset();
				component.Display.reset();
				component.Error.clear();
			}
			component.MirrorPalette.reset();
			entity.GetComponent<MegaDriveComponent>() = std::move(component);
			return true;
		}

		template<typename T>
		ComponentInfo MakeInfo(const char* name, Json (*serialize)(Entity), bool (*deserialize)(Entity, const Json&, std::string&))
		{
			return { name, &HasComponent<T>, &AddComponent<T>, &RemoveComponent<T>, serialize, deserialize, &CopyComponent<T> };
		}

	}

	const std::vector<ComponentInfo>& ComponentRegistry::GetAll()
	{
		static const std::vector<ComponentInfo> s_Components = {
			MakeInfo<TransformComponent>("Transform", &SerializeTransform, &DeserializeTransform),
			MakeInfo<SpriteRendererComponent>("SpriteRenderer", &SerializeSpriteRenderer, &DeserializeSpriteRenderer),
			MakeInfo<SpriteAnimatorComponent>("SpriteAnimator", &SerializeSpriteAnimator, &DeserializeSpriteAnimator),
			MakeInfo<CircleRendererComponent>("CircleRenderer", &SerializeCircleRenderer, &DeserializeCircleRenderer),
			MakeInfo<TextComponent>("Text", &SerializeText, &DeserializeText),
			MakeInfo<CameraComponent>("Camera", &SerializeCamera, &DeserializeCamera),
			MakeInfo<TilemapComponent>("Tilemap", &SerializeTilemap, &DeserializeTilemap),
			MakeInfo<Rigidbody2DComponent>("Rigidbody2D", &SerializeRigidbody2D, &DeserializeRigidbody2D),
			MakeInfo<BoxCollider2DComponent>("BoxCollider2D", &SerializeBoxCollider2D, &DeserializeBoxCollider2D),
			MakeInfo<CircleCollider2DComponent>("CircleCollider2D", &SerializeCircleCollider2D, &DeserializeCircleCollider2D),
			MakeInfo<ScriptComponent>("Script", &SerializeScript, &DeserializeScript),
			MakeInfo<AudioSourceComponent>("AudioSource", &SerializeAudioSource, &DeserializeAudioSource),
			MakeInfo<MegaDriveComponent>("MegaDrive", &SerializeMegaDrive, &DeserializeMegaDrive),
		};
		return s_Components;
	}

	const ComponentInfo* ComponentRegistry::Find(std::string_view name)
	{
		for (const ComponentInfo& info : GetAll())
		{
			if (name == info.Name)
				return &info;
		}
		return nullptr;
	}

}
