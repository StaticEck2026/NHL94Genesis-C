#pragma once

#include "Slapshot/Scene/Entity.h"
#include "Slapshot/Scripting/ScriptEngine.h"

#include <nlohmann/json.hpp>

// Lua is compiled as C++ (see cmake/SlapshotDependencies.cmake), so its headers are included
// without extern "C" and its errors unwind through these bindings as exceptions.
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>

// Helpers shared by the files that register Lua functions.
namespace Slapshot::ScriptBindings {

	ScriptEngine& GetEngine(lua_State* L);
	Scene& GetScene(lua_State* L);

	// Pushes an entity object (or nil for an invalid entity).
	void PushEntity(lua_State* L, Entity entity);
	// Raises a Lua error when the argument is not an entity or the entity no longer exists.
	Entity CheckEntity(lua_State* L, int index);

	void PushJson(lua_State* L, const nlohmann::json& json);
	// Tables with keys 1..n become arrays, other tables objects with string keys.
	// Raises a Lua error for values JSON cannot represent.
	nlohmann::json ToJson(lua_State* L, int index, int depth = 0);

	// Adds the functions in `functions` to the global table `name`, creating it when missing.
	void RegisterTable(lua_State* L, const char* name, const luaL_Reg* functions);

	// Defined in ScriptMegaDriveBindings.cpp.
	void RegisterMegaDrive(lua_State* L);

}
