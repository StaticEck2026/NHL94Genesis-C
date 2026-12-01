// Lua access to Mega Drive modules: entity:GetMegaDrive() returns a handle whose methods read and
// write the program's shared values and work RAM, look up its symbols, drive its pads and
// control it. Shared values are the bridge between Lua game logic and 68000 / C game logic.
#include "Slapshot/MegaDrive/EmulatedConsole.h"
#include "Slapshot/MegaDrive/ModuleInstance.h"
#include "Slapshot/Scripting/ScriptBindings.h"

namespace Slapshot::ScriptBindings {

	namespace {

		constexpr const char* c_MegaDriveMetatable = "Slapshot.MegaDrive";

		struct MegaDriveUserdata
		{
			uint64_t UUID;
		};

		MegaDriveComponent& CheckComponent(lua_State* L, int index)
		{
			auto* userdata = static_cast<MegaDriveUserdata*>(luaL_checkudata(L, index, c_MegaDriveMetatable));
			Entity entity = GetScene(L).GetEntityByUUID(userdata->UUID);
			if (!entity || !entity.HasComponent<MegaDriveComponent>())
				luaL_error(L, "the Mega Drive's entity or component no longer exists");
			return entity.GetComponent<MegaDriveComponent>();
		}

		MegaDrive::ModuleInstance& CheckInstance(lua_State* L, int index)
		{
			MegaDriveComponent& component = CheckComponent(L, index);
			if (!component.Runtime)
			{
				if (!component.Error.empty())
					luaL_error(L, "the Mega Drive module is not running: %s", component.Error.c_str());
				luaL_error(L, "the Mega Drive module is not running");
			}
			return *component.Runtime;
		}

		uint32_t CheckWorkRamAddress(lua_State* L, int index, uint32_t size)
		{
			lua_Integer address = luaL_checkinteger(L, index);
			if (address < 0 || address > 0xFFFFFF || !MegaDrive::ModuleInstance::IsWorkRamAddress(static_cast<uint32_t>(address))
				|| ((address & 0xFFFF) + size > 0x10000))
				luaL_argerror(L, index, "address must be in work RAM ($FF0000-$FFFFFF)");
			return static_cast<uint32_t>(address) & 0xFFFF;
		}

		int MegaDrive_IsRunning(lua_State* L)
		{
			MegaDriveComponent& component = CheckComponent(L, 1);
			lua_pushboolean(L, component.Runtime && !component.Runtime->GetConsole().HasFailed());
			return 1;
		}

		int MegaDrive_GetError(lua_State* L)
		{
			MegaDriveComponent& component = CheckComponent(L, 1);
			std::string error = component.Error;
			if (error.empty() && component.Runtime)
				error = component.Runtime->GetConsole().GetError();
			if (error.empty())
				lua_pushnil(L);
			else
				lua_pushstring(L, error.c_str());
			return 1;
		}

		int MegaDrive_Start(lua_State* L)
		{
			auto* userdata = static_cast<MegaDriveUserdata*>(luaL_checkudata(L, 1, c_MegaDriveMetatable));
			Entity entity = GetScene(L).GetEntityByUUID(userdata->UUID);
			if (!entity || !entity.HasComponent<MegaDriveComponent>())
				return luaL_error(L, "the Mega Drive's entity or component no longer exists");
			lua_pushboolean(L, GetScene(L).StartMegaDrive(entity));
			return 1;
		}

		int MegaDrive_GetFrameCount(lua_State* L)
		{
			lua_pushinteger(L, static_cast<lua_Integer>(CheckInstance(L, 1).GetConsole().GetFrameCount()));
			return 1;
		}

		int MegaDrive_Reset(lua_State* L)
		{
			CheckInstance(L, 1).GetConsole().Reset();
			return 0;
		}

		int MegaDrive_SetPaused(lua_State* L)
		{
			CheckInstance(L, 1).SetPaused(lua_toboolean(L, 2) != 0);
			return 0;
		}

		int MegaDrive_IsPaused(lua_State* L)
		{
			lua_pushboolean(L, CheckInstance(L, 1).IsPaused());
			return 1;
		}

		int MegaDrive_RunFrames(lua_State* L)
		{
			lua_Integer frames = luaL_optinteger(L, 2, 1);
			luaL_argcheck(L, frames >= 0 && frames <= 600, 2, "between 0 and 600 frames");
			CheckInstance(L, 1).RunFrames(static_cast<uint32_t>(frames));
			return 0;
		}

		int MegaDrive_Read(lua_State* L)
		{
			MegaDrive::ModuleInstance& instance = CheckInstance(L, 1);
			const char* name = luaL_checkstring(L, 2);
			const MegaDrive::SharedValue* value = instance.FindShared(name);
			if (!value)
				return luaL_error(L, "the module shares no value named '%s'", name);
			lua_pushinteger(L, static_cast<lua_Integer>(instance.ReadShared(*value)));
			return 1;
		}

		int MegaDrive_Write(lua_State* L)
		{
			MegaDrive::ModuleInstance& instance = CheckInstance(L, 1);
			const char* name = luaL_checkstring(L, 2);
			const MegaDrive::SharedValue* value = instance.FindShared(name);
			if (!value)
				return luaL_error(L, "the module shares no value named '%s'", name);
			instance.WriteShared(*value, static_cast<int64_t>(luaL_checkinteger(L, 3)));
			return 0;
		}

		int MegaDrive_GetSharedNames(lua_State* L)
		{
			MegaDrive::ModuleInstance& instance = CheckInstance(L, 1);
			lua_createtable(L, static_cast<int>(instance.GetSharedValues().size()), 0);
			lua_Integer index = 1;
			for (const MegaDrive::SharedValue& value : instance.GetSharedValues())
			{
				lua_pushstring(L, value.Name.c_str());
				lua_rawseti(L, -2, index++);
			}
			return 1;
		}

		int MegaDrive_GetSymbol(lua_State* L)
		{
			auto address = CheckInstance(L, 1).FindSymbol(luaL_checkstring(L, 2));
			if (address)
				lua_pushinteger(L, *address);
			else
				lua_pushnil(L);
			return 1;
		}

		int MegaDrive_ReadByte(lua_State* L)
		{
			MegaDrive::ModuleInstance& instance = CheckInstance(L, 1);
			lua_pushinteger(L, instance.GetConsole().ReadWorkRam(CheckWorkRamAddress(L, 2, 1)));
			return 1;
		}

		int MegaDrive_ReadWord(lua_State* L)
		{
			MegaDrive::ModuleInstance& instance = CheckInstance(L, 1);
			lua_pushinteger(L, instance.GetConsole().ReadWorkRam16(CheckWorkRamAddress(L, 2, 2)));
			return 1;
		}

		int MegaDrive_ReadLong(lua_State* L)
		{
			MegaDrive::ModuleInstance& instance = CheckInstance(L, 1);
			lua_pushinteger(L, instance.GetConsole().ReadWorkRam32(CheckWorkRamAddress(L, 2, 4)));
			return 1;
		}

		int MegaDrive_WriteByte(lua_State* L)
		{
			MegaDrive::ModuleInstance& instance = CheckInstance(L, 1);
			instance.GetConsole().WriteWorkRam(CheckWorkRamAddress(L, 2, 1), static_cast<uint8_t>(luaL_checkinteger(L, 3)));
			return 0;
		}

		int MegaDrive_WriteWord(lua_State* L)
		{
			MegaDrive::ModuleInstance& instance = CheckInstance(L, 1);
			instance.GetConsole().WriteWorkRam16(CheckWorkRamAddress(L, 2, 2), static_cast<uint16_t>(luaL_checkinteger(L, 3)));
			return 0;
		}

		int MegaDrive_WriteLong(lua_State* L)
		{
			MegaDrive::ModuleInstance& instance = CheckInstance(L, 1);
			instance.GetConsole().WriteWorkRam32(CheckWorkRamAddress(L, 2, 4), static_cast<uint32_t>(luaL_checkinteger(L, 3)));
			return 0;
		}

		int MegaDrive_SetButtons(lua_State* L)
		{
			MegaDrive::ModuleInstance& instance = CheckInstance(L, 1);
			lua_Integer player = luaL_checkinteger(L, 2);
			luaL_argcheck(L, player >= 1 && player <= 4, 2, "players are 1-4");
			lua_Integer buttons = luaL_checkinteger(L, 3);
			luaL_argcheck(L, buttons >= 0 && buttons <= 0xFFF, 3, "a mask of MegaDrive.Button values");
			instance.GetConsole().GetControllers().SetButtons(static_cast<uint32_t>(player - 1), static_cast<uint16_t>(buttons));
			return 0;
		}

		int MegaDrive_GetColor(lua_State* L)
		{
			MegaDrive::ModuleInstance& instance = CheckInstance(L, 1);
			lua_Integer index = luaL_checkinteger(L, 2);
			luaL_argcheck(L, index >= 0 && index < 64, 2, "colour RAM entries are 0-63");
			uint32_t rgba = MegaDrive::Vdp::ColorToRGBA(instance.GetConsole().GetVdp().GetCRAM()[static_cast<size_t>(index)]);
			for (int shift = 0; shift < 24; shift += 8)
				lua_pushnumber(L, static_cast<double>((rgba >> shift) & 0xFF) / 255.0);
			return 3;
		}

		int MegaDrive_GetRegister(lua_State* L)
		{
			MegaDrive::ModuleInstance& instance = CheckInstance(L, 1);
			lua_Integer index = luaL_checkinteger(L, 2);
			luaL_argcheck(L, index >= 0 && index < 24, 2, "VDP registers are 0-23");
			lua_pushinteger(L, instance.GetConsole().GetVdp().GetRegister(static_cast<uint32_t>(index)));
			return 1;
		}

		int MegaDrive_GetDisplaySize(lua_State* L)
		{
			MegaDrive::ModuleInstance& instance = CheckInstance(L, 1);
			lua_pushinteger(L, instance.GetConsole().GetVdp().GetDisplayWidth());
			lua_pushinteger(L, instance.GetConsole().GetVdp().GetDisplayHeight());
			return 2;
		}

		int MegaDrive_GetPC(lua_State* L)
		{
			MegaDrive::ModuleInstance& instance = CheckInstance(L, 1);
			if (instance.GetConsole().GetKind() != MegaDrive::ConsoleKind::Emulated)
			{
				lua_pushnil(L);
				return 1;
			}
			lua_pushinteger(L, static_cast<MegaDrive::EmulatedConsole&>(instance.GetConsole()).GetM68000State().PC);
			return 1;
		}

		int Entity_GetMegaDrive(lua_State* L)
		{
			Entity entity = CheckEntity(L, 1);
			if (!entity.HasComponent<MegaDriveComponent>())
			{
				lua_pushnil(L);
				return 1;
			}
			auto* userdata = static_cast<MegaDriveUserdata*>(lua_newuserdatauv(L, sizeof(MegaDriveUserdata), 0));
			userdata->UUID = entity.GetUUID();
			luaL_setmetatable(L, c_MegaDriveMetatable);
			return 1;
		}

	}

	void RegisterMegaDrive(lua_State* L)
	{
		static const luaL_Reg methods[] = {
			{ "IsRunning", MegaDrive_IsRunning }, { "GetError", MegaDrive_GetError }, { "Start", MegaDrive_Start },
			{ "GetFrameCount", MegaDrive_GetFrameCount }, { "Reset", MegaDrive_Reset }, { "SetPaused", MegaDrive_SetPaused },
			{ "IsPaused", MegaDrive_IsPaused }, { "RunFrames", MegaDrive_RunFrames }, { "Read", MegaDrive_Read },
			{ "Write", MegaDrive_Write }, { "GetSharedNames", MegaDrive_GetSharedNames }, { "GetSymbol", MegaDrive_GetSymbol },
			{ "ReadByte", MegaDrive_ReadByte }, { "ReadWord", MegaDrive_ReadWord }, { "ReadLong", MegaDrive_ReadLong },
			{ "WriteByte", MegaDrive_WriteByte }, { "WriteWord", MegaDrive_WriteWord }, { "WriteLong", MegaDrive_WriteLong },
			{ "SetButtons", MegaDrive_SetButtons }, { "GetColor", MegaDrive_GetColor }, { "GetRegister", MegaDrive_GetRegister },
			{ "GetDisplaySize", MegaDrive_GetDisplaySize }, { "GetPC", MegaDrive_GetPC }, { nullptr, nullptr }
		};
		luaL_newmetatable(L, c_MegaDriveMetatable);
		lua_newtable(L);
		luaL_setfuncs(L, methods, 0);
		lua_setfield(L, -2, "__index");
		lua_pushboolean(L, 0);
		lua_setfield(L, -2, "__metatable");
		lua_pop(L, 1);

		// entity:GetMegaDrive()
		luaL_getmetatable(L, "Slapshot.Entity");
		lua_getfield(L, -1, "__index");
		lua_pushcfunction(L, &Entity_GetMegaDrive);
		lua_setfield(L, -2, "GetMegaDrive");
		lua_pop(L, 2);

		// MegaDrive.Button.*
		lua_newtable(L);
		lua_newtable(L);
		static const std::pair<const char*, uint16_t> buttons[] = {
			{ "Up", MegaDrive::PadButton::Up }, { "Down", MegaDrive::PadButton::Down }, { "Left", MegaDrive::PadButton::Left },
			{ "Right", MegaDrive::PadButton::Right }, { "A", MegaDrive::PadButton::A }, { "B", MegaDrive::PadButton::B },
			{ "C", MegaDrive::PadButton::C }, { "Start", MegaDrive::PadButton::Start }, { "X", MegaDrive::PadButton::X },
			{ "Y", MegaDrive::PadButton::Y }, { "Z", MegaDrive::PadButton::Z }, { "Mode", MegaDrive::PadButton::Mode }
		};
		for (const auto& [name, value] : buttons)
		{
			lua_pushinteger(L, value);
			lua_setfield(L, -2, name);
		}
		lua_setfield(L, -2, "Button");
		lua_setglobal(L, "MegaDrive");
	}

}
