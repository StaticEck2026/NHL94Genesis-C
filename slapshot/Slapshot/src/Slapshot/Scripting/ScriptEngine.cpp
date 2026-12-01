#include "Slapshot/Scripting/ScriptEngine.h"

#include "Slapshot/Audio/AudioEngine.h"
#include "Slapshot/Core/Input.h"
#include "Slapshot/Physics/PhysicsWorld2D.h"
#include "Slapshot/Project/AssetManager.h"
#include "Slapshot/Scene/ComponentRegistry.h"
#include "Slapshot/Scripting/ScriptBindings.h"

#include <cmath>
#include <unordered_map>
#include <unordered_set>

namespace Slapshot {

	namespace {

		constexpr const char* c_EntityMetatable = "Slapshot.Entity";
		constexpr int c_HookInterval = 1000;
		constexpr int c_MaxJsonDepth = 32;

		struct EntityUserdata
		{
			uint64_t UUID;
		};

	}

	struct ScriptEngine::Impl
	{
		// Registry references
		std::unordered_map<EntityHandle, int> Instances;
		std::unordered_map<std::string, int> Classes;
		std::unordered_set<EntityHandle> Attempted;
		int InstructionsLeft = ScriptEngine::InstructionLimit;
	};

	namespace ScriptBindings {

		ScriptEngine& GetEngine(lua_State* L)
		{
			return **static_cast<ScriptEngine**>(lua_getextraspace(L));
		}

		Scene& GetScene(lua_State* L)
		{
			return *GetEngine(L).GetScene();
		}

		void PushEntity(lua_State* L, Entity entity)
		{
			if (!entity)
			{
				lua_pushnil(L);
				return;
			}

			auto* userdata = static_cast<EntityUserdata*>(lua_newuserdatauv(L, sizeof(EntityUserdata), 0));
			userdata->UUID = entity.GetUUID();
			luaL_setmetatable(L, c_EntityMetatable);
		}

		Entity CheckEntity(lua_State* L, int index)
		{
			auto* userdata = static_cast<EntityUserdata*>(luaL_checkudata(L, index, c_EntityMetatable));
			Entity entity = GetScene(L).GetEntityByUUID(userdata->UUID);
			if (!entity)
				luaL_error(L, "the entity no longer exists");
			return entity;
		}

		void PushJson(lua_State* L, const nlohmann::json& json)
		{
			luaL_checkstack(L, 4, "value is nested too deeply");
			switch (json.type())
			{
				case nlohmann::json::value_t::boolean:
					lua_pushboolean(L, json.get<bool>());
					break;
				case nlohmann::json::value_t::number_integer:
				case nlohmann::json::value_t::number_unsigned:
					lua_pushinteger(L, static_cast<lua_Integer>(json.get<int64_t>()));
					break;
				case nlohmann::json::value_t::number_float:
					lua_pushnumber(L, json.get<double>());
					break;
				case nlohmann::json::value_t::string:
				{
					const auto& text = json.get_ref<const std::string&>();
					lua_pushlstring(L, text.data(), text.size());
					break;
				}
				case nlohmann::json::value_t::array:
				{
					lua_createtable(L, static_cast<int>(json.size()), 0);
					lua_Integer index = 1;
					for (const auto& element : json)
					{
						PushJson(L, element);
						lua_rawseti(L, -2, index++);
					}
					break;
				}
				case nlohmann::json::value_t::object:
				{
					lua_createtable(L, 0, static_cast<int>(json.size()));
					for (auto it = json.begin(); it != json.end(); ++it)
					{
						PushJson(L, it.value());
						lua_setfield(L, -2, it.key().c_str());
					}
					break;
				}
				default:
					lua_pushnil(L);
					break;
			}
		}

		nlohmann::json ToJson(lua_State* L, int index, int depth)
		{
			if (depth > c_MaxJsonDepth)
				luaL_error(L, "table is nested too deeply");

			index = lua_absindex(L, index);
			switch (lua_type(L, index))
			{
				case LUA_TNIL:
					return nullptr;
				case LUA_TBOOLEAN:
					return lua_toboolean(L, index) != 0;
				case LUA_TNUMBER:
					if (lua_isinteger(L, index))
					{
						// Non-negative integers are stored unsigned so fields that require
						// unsigned values (tile ids, sizes) accept them.
						lua_Integer value = lua_tointeger(L, index);
						if (value >= 0)
							return static_cast<uint64_t>(value);
						return static_cast<int64_t>(value);
					}
					return static_cast<double>(lua_tonumber(L, index));
				case LUA_TSTRING:
				{
					size_t length = 0;
					const char* text = lua_tolstring(L, index, &length);
					return std::string(text, length);
				}
				case LUA_TTABLE:
				{
					luaL_checkstack(L, 4, "table is nested too deeply");
					lua_Unsigned length = lua_rawlen(L, index);
					if (length > 0)
					{
						nlohmann::json array = nlohmann::json::array();
						for (lua_Unsigned i = 1; i <= length; i++)
						{
							lua_rawgeti(L, index, static_cast<lua_Integer>(i));
							array.push_back(ToJson(L, -1, depth + 1));
							lua_pop(L, 1);
						}
						return array;
					}

					nlohmann::json object = nlohmann::json::object();
					lua_pushnil(L);
					while (lua_next(L, index) != 0)
					{
						if (lua_type(L, -2) != LUA_TSTRING)
							luaL_error(L, "table keys must be strings (or the table must be an array)");
						object[lua_tostring(L, -2)] = ToJson(L, -1, depth + 1);
						lua_pop(L, 1);
					}
					// An empty table is ambiguous; components treat it as "no fields".
					return object;
				}
				default:
					luaL_error(L, "a %s cannot be stored in a component", luaL_typename(L, index));
			}
			return nullptr;
		}

		void RegisterTable(lua_State* L, const char* name, const luaL_Reg* functions)
		{
			lua_getglobal(L, name);
			if (!lua_istable(L, -1))
			{
				lua_pop(L, 1);
				lua_newtable(L);
				lua_pushvalue(L, -1);
				lua_setglobal(L, name);
			}
			luaL_setfuncs(L, functions, 0);
			lua_pop(L, 1);
		}

	}

	namespace {

		using namespace ScriptBindings;

		float CheckFloat(lua_State* L, int index)
		{
			lua_Number value = luaL_checknumber(L, index);
			if (!std::isfinite(value))
				luaL_argerror(L, index, "number must be finite");
			return static_cast<float>(value);
		}

		float OptFloat(lua_State* L, int index, float fallback)
		{
			return lua_isnoneornil(L, index) ? fallback : CheckFloat(L, index);
		}

		PhysicsWorld2D& CheckPhysics(lua_State* L)
		{
			PhysicsWorld2D* world = GetScene(L).GetPhysicsWorld();
			if (!world)
				luaL_error(L, "physics is not running");
			return *world;
		}

		const ComponentInfo& CheckComponent(lua_State* L, int index)
		{
			const char* name = luaL_checkstring(L, index);
			const ComponentInfo* info = ComponentRegistry::Find(name);
			if (!info)
				luaL_error(L, "unknown component '%s'", name);
			return *info;
		}

		// --- Log -------------------------------------------------------------------------------

		std::string ConcatArguments(lua_State* L)
		{
			std::string text;
			int count = lua_gettop(L);
			for (int i = 1; i <= count; i++)
			{
				size_t length = 0;
				const char* part = luaL_tolstring(L, i, &length);
				if (i > 1)
					text += '\t';
				text.append(part, length);
				lua_pop(L, 1);
			}
			return text;
		}

		int Log_Info(lua_State* L) { SS_INFO("{}", ConcatArguments(L)); return 0; }
		int Log_Warn(lua_State* L) { SS_WARN("{}", ConcatArguments(L)); return 0; }
		int Log_Error(lua_State* L) { SS_ERROR("{}", ConcatArguments(L)); return 0; }

		// --- Input -----------------------------------------------------------------------------

		int Input_IsKeyPressed(lua_State* L) { lua_pushboolean(L, Input::IsKeyPressed(static_cast<KeyCode>(luaL_checkinteger(L, 1)))); return 1; }
		int Input_IsKeyJustPressed(lua_State* L) { lua_pushboolean(L, Input::IsKeyJustPressed(static_cast<KeyCode>(luaL_checkinteger(L, 1)))); return 1; }
		int Input_IsKeyJustReleased(lua_State* L) { lua_pushboolean(L, Input::IsKeyJustReleased(static_cast<KeyCode>(luaL_checkinteger(L, 1)))); return 1; }
		int Input_IsMouseButtonPressed(lua_State* L) { lua_pushboolean(L, Input::IsMouseButtonPressed(static_cast<MouseCode>(luaL_checkinteger(L, 1)))); return 1; }

		int Input_GetMousePosition(lua_State* L)
		{
			glm::vec2 position = Input::GetMousePosition();
			lua_pushnumber(L, position.x);
			lua_pushnumber(L, position.y);
			return 2;
		}

		int Input_IsGamepadConnected(lua_State* L) { lua_pushboolean(L, Input::IsGamepadConnected(static_cast<uint32_t>(luaL_checkinteger(L, 1)))); return 1; }

		int Input_IsGamepadButtonPressed(lua_State* L)
		{
			lua_pushboolean(L, Input::IsGamepadButtonPressed(static_cast<uint32_t>(luaL_checkinteger(L, 1)), static_cast<GamepadCode>(luaL_checkinteger(L, 2))));
			return 1;
		}

		int Input_GetGamepadAxis(lua_State* L)
		{
			lua_Integer axis = luaL_checkinteger(L, 2);
			luaL_argcheck(L, axis >= 0 && axis <= Gamepad::AxisLast, 2, "unknown axis");
			lua_pushnumber(L, Input::GetGamepadAxis(static_cast<uint32_t>(luaL_checkinteger(L, 1)), static_cast<Gamepad::Axis>(axis)));
			return 1;
		}

		// --- Scene -----------------------------------------------------------------------------

		int Scene_CreateEntity(lua_State* L)
		{
			PushEntity(L, GetScene(L).CreateEntity(luaL_optstring(L, 1, "Entity")));
			return 1;
		}

		int Scene_DestroyEntity(lua_State* L)
		{
			GetScene(L).DestroyEntity(CheckEntity(L, 1));
			return 0;
		}

		int Scene_FindEntityByName(lua_State* L)
		{
			PushEntity(L, GetScene(L).FindEntityByName(luaL_checkstring(L, 1)));
			return 1;
		}

		int Scene_GetEntities(lua_State* L)
		{
			std::vector<Entity> entities = GetScene(L).GetAllEntities();
			lua_createtable(L, static_cast<int>(entities.size()), 0);
			lua_Integer index = 1;
			for (Entity entity : entities)
			{
				PushEntity(L, entity);
				lua_rawseti(L, -2, index++);
			}
			return 1;
		}

		int Scene_Instantiate(lua_State* L)
		{
			const char* path = luaL_checkstring(L, 1);
			glm::vec3 translation(OptFloat(L, 2, 0.0f), OptFloat(L, 3, 0.0f), OptFloat(L, 4, 0.0f));
			PushEntity(L, GetScene(L).InstantiatePrefab(path, translation));
			return 1;
		}

		int Scene_GetTime(lua_State* L) { lua_pushnumber(L, GetScene(L).GetTime()); return 1; }
		int Scene_GetFrameCount(lua_State* L) { lua_pushinteger(L, static_cast<lua_Integer>(GetScene(L).GetFrameCount())); return 1; }

		int Scene_SetClearColor(lua_State* L)
		{
			GetScene(L).GetSettings().ClearColor = { CheckFloat(L, 1), CheckFloat(L, 2), CheckFloat(L, 3), OptFloat(L, 4, 1.0f) };
			return 0;
		}

		// --- Physics ---------------------------------------------------------------------------

		int Physics_Raycast(lua_State* L)
		{
			RaycastHit2D hit = CheckPhysics(L).Raycast({ CheckFloat(L, 1), CheckFloat(L, 2) }, { CheckFloat(L, 3), CheckFloat(L, 4) });
			if (!hit.Hit)
			{
				lua_pushnil(L);
				return 1;
			}

			lua_createtable(L, 0, 6);
			PushEntity(L, Entity{ hit.Entity, &GetScene(L) });
			lua_setfield(L, -2, "entity");
			lua_pushnumber(L, hit.Point.x); lua_setfield(L, -2, "x");
			lua_pushnumber(L, hit.Point.y); lua_setfield(L, -2, "y");
			lua_pushnumber(L, hit.Normal.x); lua_setfield(L, -2, "normalX");
			lua_pushnumber(L, hit.Normal.y); lua_setfield(L, -2, "normalY");
			lua_pushnumber(L, hit.Fraction); lua_setfield(L, -2, "fraction");
			return 1;
		}

		int Physics_GetGravity(lua_State* L)
		{
			glm::vec2 gravity = CheckPhysics(L).GetGravity();
			lua_pushnumber(L, gravity.x);
			lua_pushnumber(L, gravity.y);
			return 2;
		}

		int Physics_SetGravity(lua_State* L)
		{
			glm::vec2 gravity(CheckFloat(L, 1), CheckFloat(L, 2));
			CheckPhysics(L).SetGravity(gravity);
			GetScene(L).GetSettings().Gravity = gravity;
			return 0;
		}

		// --- Audio -----------------------------------------------------------------------------

		int Audio_Play(lua_State* L)
		{
			Ref<AudioClip> clip = AssetManager::GetAudioClip(luaL_checkstring(L, 1));
			uint32_t voice = AudioEngine::Play(clip, OptFloat(L, 2, 1.0f), OptFloat(L, 3, 0.0f), lua_toboolean(L, 4) != 0);
			lua_pushinteger(L, voice);
			return 1;
		}

		int Audio_Stop(lua_State* L) { AudioEngine::Stop(static_cast<uint32_t>(luaL_checkinteger(L, 1))); return 0; }
		int Audio_IsPlaying(lua_State* L) { lua_pushboolean(L, AudioEngine::IsPlaying(static_cast<uint32_t>(luaL_checkinteger(L, 1)))); return 1; }
		int Audio_SetVolume(lua_State* L) { AudioEngine::SetVoiceVolume(static_cast<uint32_t>(luaL_checkinteger(L, 1)), CheckFloat(L, 2)); return 0; }
		int Audio_SetMasterVolume(lua_State* L) { AudioEngine::SetMasterVolume(CheckFloat(L, 1)); return 0; }
		int Audio_GetMasterVolume(lua_State* L) { lua_pushnumber(L, AudioEngine::GetMasterVolume()); return 1; }

		// --- Entity methods --------------------------------------------------------------------

		int Entity_IsValid(lua_State* L)
		{
			auto* userdata = static_cast<EntityUserdata*>(luaL_checkudata(L, 1, c_EntityMetatable));
			lua_pushboolean(L, static_cast<bool>(GetScene(L).GetEntityByUUID(userdata->UUID)));
			return 1;
		}

		int Entity_GetName(lua_State* L) { lua_pushstring(L, CheckEntity(L, 1).GetName().c_str()); return 1; }

		int Entity_SetName(lua_State* L)
		{
			CheckEntity(L, 1).GetComponent<TagComponent>().Tag = luaL_checkstring(L, 2);
			return 0;
		}

		int Entity_GetUUID(lua_State* L)
		{
			// As a string: Lua integers are signed 64-bit and would show large ids as negative.
			lua_pushstring(L, std::to_string(static_cast<uint64_t>(CheckEntity(L, 1).GetUUID())).c_str());
			return 1;
		}

		int Entity_Destroy(lua_State* L)
		{
			GetScene(L).DestroyEntity(CheckEntity(L, 1));
			return 0;
		}

		int Entity_HasComponent(lua_State* L)
		{
			Entity entity = CheckEntity(L, 1);
			lua_pushboolean(L, CheckComponent(L, 2).Has(entity));
			return 1;
		}

		int Entity_AddComponent(lua_State* L)
		{
			Entity entity = CheckEntity(L, 1);
			const ComponentInfo& info = CheckComponent(L, 2);
			info.Add(entity);
			if (!lua_isnoneornil(L, 3))
			{
				std::string error;
				if (!info.Deserialize(entity, ToJson(L, 3), error))
					luaL_error(L, "%s", error.c_str());
			}
			return 0;
		}

		int Entity_RemoveComponent(lua_State* L)
		{
			Entity entity = CheckEntity(L, 1);
			const ComponentInfo& info = CheckComponent(L, 2);
			luaL_argcheck(L, std::string_view(info.Name) != "Transform", 2, "the Transform component cannot be removed");
			info.Remove(entity);
			return 0;
		}

		int Entity_GetComponent(lua_State* L)
		{
			Entity entity = CheckEntity(L, 1);
			const ComponentInfo& info = CheckComponent(L, 2);
			if (!info.Has(entity))
			{
				lua_pushnil(L);
				return 1;
			}
			PushJson(L, info.Serialize(entity));
			return 1;
		}

		int Entity_SetComponent(lua_State* L)
		{
			Entity entity = CheckEntity(L, 1);
			const ComponentInfo& info = CheckComponent(L, 2);
			luaL_checktype(L, 3, LUA_TTABLE);
			if (!info.Has(entity))
				luaL_error(L, "the entity has no %s component", info.Name);

			std::string error;
			if (!info.Deserialize(entity, ToJson(L, 3), error))
				luaL_error(L, "%s", error.c_str());
			return 0;
		}

		int Entity_GetPosition(lua_State* L)
		{
			const glm::vec3& translation = CheckEntity(L, 1).GetComponent<TransformComponent>().Translation;
			lua_pushnumber(L, translation.x);
			lua_pushnumber(L, translation.y);
			lua_pushnumber(L, translation.z);
			return 3;
		}

		int Entity_SetPosition(lua_State* L)
		{
			Entity entity = CheckEntity(L, 1);
			auto& transform = entity.GetComponent<TransformComponent>();
			transform.Translation.x = CheckFloat(L, 2);
			transform.Translation.y = CheckFloat(L, 3);
			transform.Translation.z = OptFloat(L, 4, transform.Translation.z);

			// Keep the physics body where the script put the entity.
			if (PhysicsWorld2D* world = GetScene(L).GetPhysicsWorld(); world && world->HasBody(entity))
				world->SetTransform(entity, { transform.Translation.x, transform.Translation.y }, transform.Rotation.z);
			return 0;
		}

		int Entity_GetRotation(lua_State* L)
		{
			lua_pushnumber(L, CheckEntity(L, 1).GetComponent<TransformComponent>().Rotation.z);
			return 1;
		}

		int Entity_SetRotation(lua_State* L)
		{
			Entity entity = CheckEntity(L, 1);
			auto& transform = entity.GetComponent<TransformComponent>();
			transform.Rotation.z = CheckFloat(L, 2);
			if (PhysicsWorld2D* world = GetScene(L).GetPhysicsWorld(); world && world->HasBody(entity))
				world->SetTransform(entity, { transform.Translation.x, transform.Translation.y }, transform.Rotation.z);
			return 0;
		}

		int Entity_GetScale(lua_State* L)
		{
			const glm::vec3& scale = CheckEntity(L, 1).GetComponent<TransformComponent>().Scale;
			lua_pushnumber(L, scale.x);
			lua_pushnumber(L, scale.y);
			return 2;
		}

		int Entity_SetScale(lua_State* L)
		{
			Entity entity = CheckEntity(L, 1);
			auto& transform = entity.GetComponent<TransformComponent>();
			transform.Scale.x = CheckFloat(L, 2);
			transform.Scale.y = CheckFloat(L, 3);
			// Collider shapes depend on the scale.
			GetScene(L).MarkPhysicsDirty(entity);
			return 0;
		}

		int Entity_ApplyLinearImpulse(lua_State* L)
		{
			CheckPhysics(L).ApplyLinearImpulse(CheckEntity(L, 1), { CheckFloat(L, 2), CheckFloat(L, 3) });
			return 0;
		}

		int Entity_ApplyForce(lua_State* L)
		{
			CheckPhysics(L).ApplyForce(CheckEntity(L, 1), { CheckFloat(L, 2), CheckFloat(L, 3) });
			return 0;
		}

		int Entity_ApplyTorque(lua_State* L)
		{
			CheckPhysics(L).ApplyTorque(CheckEntity(L, 1), CheckFloat(L, 2));
			return 0;
		}

		int Entity_GetLinearVelocity(lua_State* L)
		{
			glm::vec2 velocity = CheckPhysics(L).GetLinearVelocity(CheckEntity(L, 1));
			lua_pushnumber(L, velocity.x);
			lua_pushnumber(L, velocity.y);
			return 2;
		}

		int Entity_SetLinearVelocity(lua_State* L)
		{
			CheckPhysics(L).SetLinearVelocity(CheckEntity(L, 1), { CheckFloat(L, 2), CheckFloat(L, 3) });
			return 0;
		}

		int Entity_GetAngularVelocity(lua_State* L)
		{
			lua_pushnumber(L, CheckPhysics(L).GetAngularVelocity(CheckEntity(L, 1)));
			return 1;
		}

		int Entity_SetAngularVelocity(lua_State* L)
		{
			CheckPhysics(L).SetAngularVelocity(CheckEntity(L, 1), CheckFloat(L, 2));
			return 0;
		}

		int Entity_GetMass(lua_State* L)
		{
			lua_pushnumber(L, CheckPhysics(L).GetMass(CheckEntity(L, 1)));
			return 1;
		}

		int Entity_PlayAnimation(lua_State* L)
		{
			Entity entity = CheckEntity(L, 1);
			auto* animator = entity.TryGetComponent<SpriteAnimatorComponent>();
			if (!animator)
				luaL_error(L, "the entity has no SpriteAnimator component");
			lua_pushboolean(L, animator->Play(luaL_checkstring(L, 2)));
			return 1;
		}

		int Entity_IsAnimationFinished(lua_State* L)
		{
			auto* animator = CheckEntity(L, 1).TryGetComponent<SpriteAnimatorComponent>();
			lua_pushboolean(L, animator && animator->Finished);
			return 1;
		}

		int Entity_GetTile(lua_State* L)
		{
			auto* tilemap = CheckEntity(L, 1).TryGetComponent<TilemapComponent>();
			if (!tilemap)
				luaL_error(L, "the entity has no Tilemap component");
			lua_Integer layer = luaL_checkinteger(L, 2);
			luaL_argcheck(L, layer >= 0 && static_cast<size_t>(layer) < tilemap->Layers.size(), 2, "no such layer");
			uint32_t tile = tilemap->Layers[static_cast<size_t>(layer)].GetTile(static_cast<uint32_t>(luaL_checkinteger(L, 3)), static_cast<uint32_t>(luaL_checkinteger(L, 4)));
			if ((tile & Tile::IndexMask) == 0)
			{
				lua_pushnil(L);
				return 1;
			}
			lua_pushinteger(L, (tile & Tile::IndexMask) - 1);
			return 1;
		}

		int Entity_SetTile(lua_State* L)
		{
			auto* tilemap = CheckEntity(L, 1).TryGetComponent<TilemapComponent>();
			if (!tilemap)
				luaL_error(L, "the entity has no Tilemap component");
			lua_Integer layer = luaL_checkinteger(L, 2);
			luaL_argcheck(L, layer >= 0 && static_cast<size_t>(layer) < tilemap->Layers.size(), 2, "no such layer");

			// A nil tile index clears the cell.
			uint32_t tile = Tile::Empty;
			if (!lua_isnoneornil(L, 5))
			{
				lua_Integer index = luaL_checkinteger(L, 5);
				luaL_argcheck(L, index >= 0 && index < static_cast<lua_Integer>(Tile::IndexMask), 5, "tile index out of range");
				lua_Integer paletteRow = luaL_optinteger(L, 9, 0);
				luaL_argcheck(L, paletteRow >= 0 && paletteRow < 256, 9, "palette row out of range");
				tile = Tile::Make(static_cast<uint32_t>(index), lua_toboolean(L, 6) != 0, lua_toboolean(L, 7) != 0, lua_toboolean(L, 8) != 0, static_cast<uint32_t>(paletteRow));
			}
			tilemap->Layers[static_cast<size_t>(layer)].SetTile(static_cast<uint32_t>(luaL_checkinteger(L, 3)), static_cast<uint32_t>(luaL_checkinteger(L, 4)), tile);
			return 0;
		}

		int Entity_SetLayerScroll(lua_State* L)
		{
			auto* tilemap = CheckEntity(L, 1).TryGetComponent<TilemapComponent>();
			if (!tilemap)
				luaL_error(L, "the entity has no Tilemap component");
			lua_Integer layer = luaL_checkinteger(L, 2);
			luaL_argcheck(L, layer >= 0 && static_cast<size_t>(layer) < tilemap->Layers.size(), 2, "no such layer");
			tilemap->Layers[static_cast<size_t>(layer)].Scroll = { CheckFloat(L, 3), CheckFloat(L, 4) };
			return 0;
		}

		// The palette of the entity's sprite or tilemap, loaded on demand.
		Ref<Palette> CheckPalette(lua_State* L, Entity entity)
		{
			GetScene(L).ResolveAssets(entity);
			if (auto* sprite = entity.TryGetComponent<SpriteRendererComponent>(); sprite && sprite->PaletteAsset)
				return sprite->PaletteAsset;
			if (auto* tilemap = entity.TryGetComponent<TilemapComponent>(); tilemap && tilemap->PaletteAsset)
				return tilemap->PaletteAsset;
			luaL_error(L, "the entity has no palette");
			return nullptr;
		}

		int Entity_SetPaletteColor(lua_State* L)
		{
			Ref<Palette> palette = CheckPalette(L, CheckEntity(L, 1));
			auto toByte = [](float value) { return static_cast<uint8_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f); };
			palette->SetColor(static_cast<uint32_t>(luaL_checkinteger(L, 2)), static_cast<uint32_t>(luaL_checkinteger(L, 3)),
				PackRGBA(toByte(CheckFloat(L, 4)), toByte(CheckFloat(L, 5)), toByte(CheckFloat(L, 6)), toByte(OptFloat(L, 7, 1.0f))));
			return 0;
		}

		int Entity_GetPaletteColor(lua_State* L)
		{
			Ref<Palette> palette = CheckPalette(L, CheckEntity(L, 1));
			uint32_t color = palette->GetColor(static_cast<uint32_t>(luaL_checkinteger(L, 2)), static_cast<uint32_t>(luaL_checkinteger(L, 3)));
			for (int shift = 0; shift < 32; shift += 8)
				lua_pushnumber(L, static_cast<double>((color >> shift) & 0xFF) / 255.0);
			return 4;
		}

		int Entity_RotatePalette(lua_State* L)
		{
			Ref<Palette> palette = CheckPalette(L, CheckEntity(L, 1));
			palette->RotateRow(static_cast<uint32_t>(luaL_checkinteger(L, 2)), static_cast<uint32_t>(luaL_checkinteger(L, 3)),
				static_cast<uint32_t>(luaL_checkinteger(L, 4)), static_cast<int32_t>(luaL_optinteger(L, 5, 1)));
			return 0;
		}

		int Entity_Equals(lua_State* L)
		{
			auto* a = static_cast<EntityUserdata*>(luaL_testudata(L, 1, c_EntityMetatable));
			auto* b = static_cast<EntityUserdata*>(luaL_testudata(L, 2, c_EntityMetatable));
			lua_pushboolean(L, a && b && a->UUID == b->UUID);
			return 1;
		}

		int Entity_ToString(lua_State* L)
		{
			auto* userdata = static_cast<EntityUserdata*>(luaL_checkudata(L, 1, c_EntityMetatable));
			Entity entity = GetScene(L).GetEntityByUUID(userdata->UUID);
			lua_pushstring(L, entity ? std::format("Entity({})", entity.GetName()).c_str() : "Entity(destroyed)");
			return 1;
		}

		// --- require ---------------------------------------------------------------------------

		int Require(lua_State* L)
		{
			std::string name = luaL_checkstring(L, 1);

			lua_getfield(L, LUA_REGISTRYINDEX, "Slapshot.Modules");
			lua_getfield(L, -1, name.c_str());
			if (!lua_isnil(L, -1))
				return 1;
			lua_pop(L, 1);

			std::string path = name;
			std::replace(path.begin(), path.end(), '.', '/');
			path += ".lua";

			auto source = AssetManager::ReadText(path);
			if (!source)
				return luaL_error(L, "module '%s' not found (looked for '%s' in the asset directory)", name.c_str(), path.c_str());

			// "t": text chunks only, never precompiled bytecode.
			if (luaL_loadbufferx(L, source->data(), source->size(), ("@" + path).c_str(), "t") != LUA_OK)
				return lua_error(L);
			lua_call(L, 0, 1);
			if (lua_isnil(L, -1))
			{
				lua_pop(L, 1);
				lua_pushboolean(L, 1);
			}
			lua_pushvalue(L, -1);
			lua_setfield(L, -3, name.c_str());
			return 1;
		}

		int Traceback(lua_State* L)
		{
			const char* message = lua_tostring(L, 1);
			luaL_traceback(L, L, message ? message : "(error object is not a string)", 1);
			return 1;
		}

		void SetIntegerConstants(lua_State* L, const char* table, std::initializer_list<std::pair<const char*, lua_Integer>> values)
		{
			lua_newtable(L);
			for (const auto& [name, value] : values)
			{
				lua_pushinteger(L, value);
				lua_setfield(L, -2, name);
			}
			lua_setglobal(L, table);
		}

		void RegisterConstants(lua_State* L)
		{
			lua_newtable(L);
			for (char letter = 'A'; letter <= 'Z'; letter++)
			{
				const char name[2] = { letter, '\0' };
				lua_pushinteger(L, Key::A + (letter - 'A'));
				lua_setfield(L, -2, name);
			}
			for (int digit = 0; digit <= 9; digit++)
			{
				lua_pushinteger(L, Key::D0 + digit);
				lua_setfield(L, -2, std::format("D{}", digit).c_str());
			}
			for (int function = 1; function <= 12; function++)
			{
				lua_pushinteger(L, Key::F1 + function - 1);
				lua_setfield(L, -2, std::format("F{}", function).c_str());
			}
			for (const auto& [name, value] : std::initializer_list<std::pair<const char*, lua_Integer>>{
				{ "Space", Key::Space }, { "Escape", Key::Escape }, { "Enter", Key::Enter }, { "Tab", Key::Tab },
				{ "Backspace", Key::Backspace }, { "Right", Key::Right }, { "Left", Key::Left }, { "Down", Key::Down }, { "Up", Key::Up },
				{ "LeftShift", Key::LeftShift }, { "LeftControl", Key::LeftControl }, { "LeftAlt", Key::LeftAlt },
				{ "RightShift", Key::RightShift }, { "RightControl", Key::RightControl }, { "RightAlt", Key::RightAlt },
				{ "Comma", Key::Comma }, { "Period", Key::Period }, { "Slash", Key::Slash }, { "Minus", Key::Minus }, { "Equal", Key::Equal } })
			{
				lua_pushinteger(L, value);
				lua_setfield(L, -2, name);
			}
			lua_setglobal(L, "Key");

			SetIntegerConstants(L, "Mouse", { { "Left", Mouse::ButtonLeft }, { "Right", Mouse::ButtonRight }, { "Middle", Mouse::ButtonMiddle } });
			SetIntegerConstants(L, "Gamepad", {
				{ "A", Gamepad::A }, { "B", Gamepad::B }, { "X", Gamepad::X }, { "Y", Gamepad::Y },
				{ "LeftBumper", Gamepad::LeftBumper }, { "RightBumper", Gamepad::RightBumper }, { "Back", Gamepad::Back },
				{ "Start", Gamepad::Start }, { "Guide", Gamepad::Guide }, { "LeftThumb", Gamepad::LeftThumb }, { "RightThumb", Gamepad::RightThumb },
				{ "DPadUp", Gamepad::DPadUp }, { "DPadRight", Gamepad::DPadRight }, { "DPadDown", Gamepad::DPadDown }, { "DPadLeft", Gamepad::DPadLeft } });
			SetIntegerConstants(L, "GamepadAxis", {
				{ "LeftX", Gamepad::LeftX }, { "LeftY", Gamepad::LeftY }, { "RightX", Gamepad::RightX }, { "RightY", Gamepad::RightY },
				{ "LeftTrigger", Gamepad::LeftTrigger }, { "RightTrigger", Gamepad::RightTrigger } });
		}

		void InstructionHook(lua_State* L, lua_Debug* debug)
		{
			(void)debug;
			// Reaching here means c_HookInterval more instructions ran.
			lua_getfield(L, LUA_REGISTRYINDEX, "Slapshot.Budget");
			int* budget = static_cast<int*>(lua_touserdata(L, -1));
			lua_pop(L, 1);
			*budget -= c_HookInterval;
			if (*budget <= 0)
				luaL_error(L, "script ran for too long (more than %d instructions in one callback); is there an infinite loop?", ScriptEngine::InstructionLimit);
		}

	}

	ScriptEngine::ScriptEngine(Scene* scene)
		: m_Scene(scene), m_Impl(CreateScope<Impl>())
	{
		m_State = luaL_newstate();
		SS_CORE_VERIFY(m_State);
		lua_State* L = m_State;
		*static_cast<ScriptEngine**>(lua_getextraspace(L)) = this;

		// The sandbox: only libraries that cannot reach outside the game.
		static const luaL_Reg libraries[] = {
			{ LUA_GNAME, luaopen_base }, { LUA_TABLIBNAME, luaopen_table }, { LUA_STRLIBNAME, luaopen_string },
			{ LUA_MATHLIBNAME, luaopen_math }, { LUA_UTF8LIBNAME, luaopen_utf8 }, { LUA_COLIBNAME, luaopen_coroutine }
		};
		for (const luaL_Reg& library : libraries)
		{
			luaL_requiref(L, library.name, library.func, 1);
			lua_pop(L, 1);
		}
		for (const char* removed : { "dofile", "loadfile", "load" })
		{
			lua_pushnil(L);
			lua_setglobal(L, removed);
		}

		lua_newtable(L);
		lua_setfield(L, LUA_REGISTRYINDEX, "Slapshot.Modules");
		lua_pushlightuserdata(L, &m_Impl->InstructionsLeft);
		lua_setfield(L, LUA_REGISTRYINDEX, "Slapshot.Budget");
		lua_sethook(L, &InstructionHook, LUA_MASKCOUNT, c_HookInterval);

		lua_pushcfunction(L, &Require);
		lua_setglobal(L, "require");
		lua_pushcfunction(L, &Log_Info);
		lua_setglobal(L, "print");

		static const luaL_Reg logFunctions[] = { { "Info", Log_Info }, { "Warn", Log_Warn }, { "Error", Log_Error }, { nullptr, nullptr } };
		RegisterTable(L, "Log", logFunctions);

		static const luaL_Reg inputFunctions[] = {
			{ "IsKeyPressed", Input_IsKeyPressed }, { "IsKeyJustPressed", Input_IsKeyJustPressed }, { "IsKeyJustReleased", Input_IsKeyJustReleased },
			{ "IsMouseButtonPressed", Input_IsMouseButtonPressed }, { "GetMousePosition", Input_GetMousePosition },
			{ "IsGamepadConnected", Input_IsGamepadConnected }, { "IsGamepadButtonPressed", Input_IsGamepadButtonPressed },
			{ "GetGamepadAxis", Input_GetGamepadAxis }, { nullptr, nullptr }
		};
		RegisterTable(L, "Input", inputFunctions);

		static const luaL_Reg sceneFunctions[] = {
			{ "CreateEntity", Scene_CreateEntity }, { "DestroyEntity", Scene_DestroyEntity }, { "FindEntityByName", Scene_FindEntityByName },
			{ "GetEntities", Scene_GetEntities }, { "Instantiate", Scene_Instantiate }, { "GetTime", Scene_GetTime },
			{ "GetFrameCount", Scene_GetFrameCount }, { "SetClearColor", Scene_SetClearColor }, { nullptr, nullptr }
		};
		RegisterTable(L, "Scene", sceneFunctions);

		static const luaL_Reg physicsFunctions[] = {
			{ "Raycast", Physics_Raycast }, { "GetGravity", Physics_GetGravity }, { "SetGravity", Physics_SetGravity }, { nullptr, nullptr }
		};
		RegisterTable(L, "Physics", physicsFunctions);

		static const luaL_Reg audioFunctions[] = {
			{ "Play", Audio_Play }, { "Stop", Audio_Stop }, { "IsPlaying", Audio_IsPlaying }, { "SetVolume", Audio_SetVolume },
			{ "SetMasterVolume", Audio_SetMasterVolume }, { "GetMasterVolume", Audio_GetMasterVolume }, { nullptr, nullptr }
		};
		RegisterTable(L, "Audio", audioFunctions);

		static const luaL_Reg entityMethods[] = {
			{ "IsValid", Entity_IsValid }, { "GetName", Entity_GetName }, { "SetName", Entity_SetName }, { "GetUUID", Entity_GetUUID },
			{ "Destroy", Entity_Destroy }, { "HasComponent", Entity_HasComponent }, { "AddComponent", Entity_AddComponent },
			{ "RemoveComponent", Entity_RemoveComponent }, { "GetComponent", Entity_GetComponent }, { "SetComponent", Entity_SetComponent },
			{ "GetPosition", Entity_GetPosition }, { "SetPosition", Entity_SetPosition }, { "GetRotation", Entity_GetRotation },
			{ "SetRotation", Entity_SetRotation }, { "GetScale", Entity_GetScale }, { "SetScale", Entity_SetScale },
			{ "ApplyLinearImpulse", Entity_ApplyLinearImpulse }, { "ApplyForce", Entity_ApplyForce }, { "ApplyTorque", Entity_ApplyTorque },
			{ "GetLinearVelocity", Entity_GetLinearVelocity }, { "SetLinearVelocity", Entity_SetLinearVelocity },
			{ "GetAngularVelocity", Entity_GetAngularVelocity }, { "SetAngularVelocity", Entity_SetAngularVelocity }, { "GetMass", Entity_GetMass },
			{ "PlayAnimation", Entity_PlayAnimation }, { "IsAnimationFinished", Entity_IsAnimationFinished },
			{ "GetTile", Entity_GetTile }, { "SetTile", Entity_SetTile }, { "SetLayerScroll", Entity_SetLayerScroll },
			{ "SetPaletteColor", Entity_SetPaletteColor }, { "GetPaletteColor", Entity_GetPaletteColor }, { "RotatePalette", Entity_RotatePalette },
			{ nullptr, nullptr }
		};
		luaL_newmetatable(L, c_EntityMetatable);
		lua_newtable(L);
		luaL_setfuncs(L, entityMethods, 0);
		lua_setfield(L, -2, "__index");
		lua_pushcfunction(L, &Entity_Equals);
		lua_setfield(L, -2, "__eq");
		lua_pushcfunction(L, &Entity_ToString);
		lua_setfield(L, -2, "__tostring");
		// Scripts cannot fetch or replace the metatable.
		lua_pushboolean(L, 0);
		lua_setfield(L, -2, "__metatable");
		lua_pop(L, 1);

		RegisterConstants(L);
		RegisterMegaDrive(L);

		// State shared by every script in the scene.
		lua_newtable(L);
		lua_setglobal(L, "Shared");
	}

	ScriptEngine::~ScriptEngine()
	{
		if (m_State)
			lua_close(m_State);
	}

	void ScriptEngine::ReportError(Entity entity, const std::string& message)
	{
		ScriptError error;
		if (entity)
		{
			error.Entity = entity.GetUUID();
			if (auto* script = entity.TryGetComponent<ScriptComponent>())
				error.Script = script->ScriptPath;
		}
		error.Message = message;

		SS_ERROR("Script error{}: {}", error.Script.empty() ? std::string() : " in " + error.Script, message);

		if (m_Errors.size() >= MaxStoredErrors)
			m_Errors.erase(m_Errors.begin());
		m_Errors.push_back(std::move(error));
	}

	bool ScriptEngine::LoadScriptClass(const std::string& scriptPath, std::string& error)
	{
		// Leaves the class table on the stack on success.
		lua_State* L = m_State;
		if (auto it = m_Impl->Classes.find(scriptPath); it != m_Impl->Classes.end())
		{
			lua_rawgeti(L, LUA_REGISTRYINDEX, it->second);
			return true;
		}

		auto source = AssetManager::ReadText(scriptPath);
		if (!source)
		{
			error = std::format("could not read script '{}'", scriptPath);
			return false;
		}

		lua_pushcfunction(L, &Traceback);
		if (luaL_loadbufferx(L, source->data(), source->size(), ("@" + scriptPath).c_str(), "t") != LUA_OK)
		{
			error = lua_tostring(L, -1);
			lua_pop(L, 2);
			return false;
		}

		m_Impl->InstructionsLeft = InstructionLimit;
		if (lua_pcall(L, 0, 1, -2) != LUA_OK)
		{
			error = lua_tostring(L, -1);
			lua_pop(L, 2);
			return false;
		}
		lua_remove(L, -2);

		if (!lua_istable(L, -1))
		{
			error = std::format("script '{}' must return a table of callbacks", scriptPath);
			lua_pop(L, 1);
			return false;
		}

		lua_pushvalue(L, -1);
		m_Impl->Classes[scriptPath] = luaL_ref(L, LUA_REGISTRYINDEX);
		return true;
	}

	bool ScriptEngine::InstantiateEntity(Entity entity)
	{
		if (!entity || !entity.HasComponent<ScriptComponent>())
			return false;

		EntityHandle handle = entity;
		m_Impl->Attempted.insert(handle);
		if (m_Impl->Instances.contains(handle))
			return true;

		const std::string scriptPath = entity.GetComponent<ScriptComponent>().ScriptPath;
		if (scriptPath.empty())
			return false;

		lua_State* L = m_State;
		std::string error;
		if (!LoadScriptClass(scriptPath, error))
		{
			ReportError(entity, error);
			return false;
		}

		// instance = setmetatable({ entity = <entity> }, { __index = class })
		lua_newtable(L);
		PushEntity(L, entity);
		lua_setfield(L, -2, "entity");
		lua_newtable(L);
		lua_pushvalue(L, -3);
		lua_setfield(L, -2, "__index");
		lua_setmetatable(L, -2);
		m_Impl->Instances[handle] = luaL_ref(L, LUA_REGISTRYINDEX);
		lua_pop(L, 1);

		return CallMethod(entity, "OnCreate", 0);
	}

	void ScriptEngine::DisableInstance(EntityHandle entity)
	{
		auto it = m_Impl->Instances.find(entity);
		if (it == m_Impl->Instances.end())
			return;
		luaL_unref(m_State, LUA_REGISTRYINDEX, it->second);
		m_Impl->Instances.erase(it);
	}

	void ScriptEngine::DestroyEntity(Entity entity)
	{
		if (!entity)
			return;

		EntityHandle handle = entity;
		if (m_Impl->Instances.contains(handle))
		{
			CallMethod(entity, "OnDestroy", 0);
			DisableInstance(handle);
		}
		m_Impl->Attempted.erase(handle);
	}

	bool ScriptEngine::HasInstance(EntityHandle entity) const
	{
		return m_Impl->Instances.contains(entity);
	}

	bool ScriptEngine::WasAttempted(EntityHandle entity) const
	{
		return m_Impl->Attempted.contains(entity);
	}

	bool ScriptEngine::CallMethod(Entity entity, const char* method, int argumentCount)
	{
		// The caller has pushed `argumentCount` arguments; they are consumed.
		lua_State* L = m_State;
		EntityHandle handle = entity;
		auto it = m_Impl->Instances.find(handle);
		if (it == m_Impl->Instances.end())
		{
			lua_pop(L, argumentCount);
			return false;
		}

		lua_rawgeti(L, LUA_REGISTRYINDEX, it->second);
		lua_getfield(L, -1, method);
		if (!lua_isfunction(L, -1))
		{
			lua_pop(L, 2 + argumentCount);
			return true;
		}

		// Stack: args..., instance, function  ->  traceback, function, instance, args...
		lua_pushcfunction(L, &Traceback);
		int base = lua_gettop(L) - argumentCount - 2;
		lua_insert(L, base);
		lua_insert(L, base + 1);
		lua_insert(L, base + 2);

		m_Impl->InstructionsLeft = InstructionLimit;
		if (lua_pcall(L, argumentCount + 1, 0, base) != LUA_OK)
		{
			std::string message = lua_tostring(L, -1) ? lua_tostring(L, -1) : "unknown error";
			lua_pop(L, 2);
			ReportError(entity, message);
			// A broken script would fail every frame: switch it off.
			DisableInstance(handle);
			return false;
		}
		lua_pop(L, 1);
		return true;
	}

	void ScriptEngine::UpdateEntity(Entity entity, float deltaSeconds)
	{
		lua_pushnumber(m_State, deltaSeconds);
		CallMethod(entity, "OnUpdate", 1);
	}

	void ScriptEngine::OnCollision(Entity entity, Entity other, bool begin)
	{
		PushEntity(m_State, other);
		CallMethod(entity, begin ? "OnCollisionBegin" : "OnCollisionEnd", 1);
	}

	bool ScriptEngine::Execute(std::string_view code, std::string& output)
	{
		lua_State* L = m_State;
		int top = lua_gettop(L);

		lua_pushcfunction(L, &Traceback);
		if (luaL_loadbufferx(L, code.data(), code.size(), "=console", "t") != LUA_OK)
		{
			output = lua_tostring(L, -1);
			lua_settop(L, top);
			return false;
		}

		m_Impl->InstructionsLeft = InstructionLimit;
		if (lua_pcall(L, 0, LUA_MULTRET, top + 1) != LUA_OK)
		{
			output = lua_tostring(L, -1) ? lua_tostring(L, -1) : "unknown error";
			lua_settop(L, top);
			ReportError({}, output);
			return false;
		}

		output.clear();
		for (int index = top + 2; index <= lua_gettop(L); index++)
		{
			size_t length = 0;
			const char* text = luaL_tolstring(L, index, &length);
			if (!output.empty())
				output += '\t';
			output.append(text, length);
			lua_pop(L, 1);
		}
		lua_settop(L, top);
		return true;
	}

}
