#pragma once

#include "Slapshot/Core/Base.h"
#include "Slapshot/Core/UUID.h"
#include "Slapshot/Scene/Registry.h"

#include <string>
#include <string_view>
#include <vector>

struct lua_State;

namespace Slapshot {

	class Entity;
	class Scene;

	struct ScriptError
	{
		// Zero when the error did not come from an entity's script.
		UUID Entity = 0;
		std::string Script;
		std::string Message;
	};

	// The Lua runtime of one running scene.
	//
	// A script file returns a table of optional callbacks:
	//   OnCreate(self), OnUpdate(self, dt), OnDestroy(self),
	//   OnCollisionBegin(self, other), OnCollisionEnd(self, other)
	// Every entity with a ScriptComponent gets its own instance table whose `entity` field is the
	// entity. Scripts run sandboxed: no file, OS or dynamic-library access; `require` loads Lua
	// files from the project's asset directory only.
	//
	// A script that raises an error is reported (see GetErrors) and its instance is disabled; the
	// scene keeps running.
	class ScriptEngine
	{
	public:
		// Errors kept before the oldest are dropped.
		static constexpr size_t MaxStoredErrors = 256;
		// A script may run this many VM instructions per callback before it is aborted, so an
		// infinite loop in a script cannot hang the editor or the game.
		static constexpr int InstructionLimit = 50'000'000;

		explicit ScriptEngine(Scene* scene);
		~ScriptEngine();

		ScriptEngine(const ScriptEngine&) = delete;
		ScriptEngine& operator=(const ScriptEngine&) = delete;

		// Loads the entity's script, creates its instance and calls OnCreate. Returns false when
		// the script could not be loaded or OnCreate failed.
		bool InstantiateEntity(Entity entity);
		// Calls OnDestroy and releases the instance. No-op for entities without an instance.
		void DestroyEntity(Entity entity);
		bool HasInstance(EntityHandle entity) const;
		// True once an instantiation was attempted for the entity, successful or not.
		bool WasAttempted(EntityHandle entity) const;

		void UpdateEntity(Entity entity, float deltaSeconds);
		void OnCollision(Entity entity, Entity other, bool begin);

		// Runs a chunk of Lua in the scene's environment (used by the console and agent tools).
		// On success `output` holds the chunk's return values converted to text.
		bool Execute(std::string_view code, std::string& output);

		const std::vector<ScriptError>& GetErrors() const { return m_Errors; }
		void ClearErrors() { m_Errors.clear(); }

		Scene* GetScene() const { return m_Scene; }
		lua_State* GetState() const { return m_State; }
	private:
		bool LoadScriptClass(const std::string& scriptPath, std::string& error);
		bool CallMethod(Entity entity, const char* method, int argumentCount);
		void ReportError(Entity entity, const std::string& message);
		void DisableInstance(EntityHandle entity);
	private:
		Scene* m_Scene;
		lua_State* m_State = nullptr;
		std::vector<ScriptError> m_Errors;

		struct Impl;
		Scope<Impl> m_Impl;
	};

}
