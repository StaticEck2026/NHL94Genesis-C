#include "Slapshot/MegaDrive/ModuleInstance.h"

#include "Slapshot/Audio/AudioEngine.h"
#include "Slapshot/Core/Input.h"
#include "Slapshot/Core/Paths.h"

#include <algorithm>

namespace Slapshot::MegaDrive {

	Ref<ModuleInstance> ModuleInstance::Create(const std::filesystem::path& modulePath, const std::filesystem::path& buildDirectory,
		std::string& error, ModuleBuildResult* build)
	{
		auto definition = ModuleDefinition::Load(modulePath, error);
		if (!definition)
			return nullptr;

		ModuleBuildResult result;
		Ref<Console> console = ModuleBuilder::CreateConsole(*definition, buildDirectory, result, error);
		if (build)
			*build = result;
		if (!console)
			return nullptr;

		Ref<ModuleInstance> instance(new ModuleInstance());
		instance->m_Definition = std::move(*definition);
		instance->m_Console = console;
		instance->m_Symbols = std::move(result.Symbols);
		instance->m_Shared = std::move(result.Shared);

		// Half a second of audio: enough to ride out an uneven frame, short enough to stay in sync.
		instance->m_Audio = CreateRef<AudioStreamBuffer>(AudioEngine::SampleRate / 2);
		console->GetSound().SetOutput(instance->m_Audio);
		AudioEngine::AddStream(instance->m_Audio);

		if (!instance->m_Definition.SaveRamPath.empty() && !instance->m_Definition.SaveRamPath.is_absolute())
		{
			instance->m_SaveRamFile = Paths::GetUserDataDirectory() / "SaveRam" / instance->m_Definition.SaveRamPath;
			if (!console->GetSaveRam().LoadFromFile(instance->m_SaveRamFile))
				SS_CORE_INFO("No save RAM yet at '{}'", instance->m_SaveRamFile.string());
		}
		return instance;
	}

	ModuleInstance::~ModuleInstance()
	{
		FlushSaveRam();
		AudioEngine::RemoveStream(m_Audio);
	}

	const SharedValue* ModuleInstance::FindShared(std::string_view name) const
	{
		for (const SharedValue& value : m_Shared)
		{
			if (value.Name == name)
				return &value;
		}
		return nullptr;
	}

	std::optional<uint32_t> ModuleInstance::FindSymbol(std::string_view name) const
	{
		for (const ModuleSymbol& symbol : m_Symbols)
		{
			if (symbol.Name == name)
				return symbol.Address;
		}
		return std::nullopt;
	}

	int64_t ModuleInstance::ReadShared(const SharedValue& value) const
	{
		uint32_t offset = value.Address & 0xFFFF;
		switch (value.Type)
		{
			case SharedValueType::U8:  return m_Console->ReadWorkRam(offset);
			case SharedValueType::S8:  return static_cast<int8_t>(m_Console->ReadWorkRam(offset));
			case SharedValueType::U16: return m_Console->ReadWorkRam16(offset);
			case SharedValueType::S16: return static_cast<int16_t>(m_Console->ReadWorkRam16(offset));
			case SharedValueType::U32: return m_Console->ReadWorkRam32(offset);
			case SharedValueType::S32: return static_cast<int32_t>(m_Console->ReadWorkRam32(offset));
		}
		return 0;
	}

	void ModuleInstance::WriteShared(const SharedValue& value, int64_t data)
	{
		uint32_t offset = value.Address & 0xFFFF;
		switch (GetSize(value.Type))
		{
			case 1: m_Console->WriteWorkRam(offset, static_cast<uint8_t>(data)); break;
			case 2: m_Console->WriteWorkRam16(offset, static_cast<uint16_t>(data)); break;
			default: m_Console->WriteWorkRam32(offset, static_cast<uint32_t>(data)); break;
		}
	}

	uint32_t ModuleInstance::Update(float seconds)
	{
		if (m_Console->HasFailed())
			return 0;

		uint32_t frames = 0;
		if (m_Paused)
		{
			frames = std::min(m_StepFrames, MaxFramesPerUpdate);
			m_StepFrames -= frames;
			m_Accumulator = 0.0;
		}
		else
		{
			double period = 1.0 / m_Console->GetTiming().FramesPerSecond;
			m_Accumulator += std::max(static_cast<double>(seconds), 0.0);
			frames = static_cast<uint32_t>(m_Accumulator / period);
			m_Accumulator -= frames * period;
			if (frames > MaxFramesPerUpdate)
			{
				frames = MaxFramesPerUpdate;
				m_Accumulator = 0.0;
			}
		}

		RunFrames(frames);
		return frames;
	}

	void ModuleInstance::RunFrames(uint32_t frames)
	{
		for (uint32_t i = 0; i < frames && !m_Console->HasFailed(); i++)
			m_Console->RunFrame();
	}

	void ModuleInstance::SetVolume(float volume)
	{
		AudioEngine::SetStreamVolume(m_Audio, volume);
	}

	void ModuleInstance::FlushSaveRam()
	{
		if (m_SaveRamFile.empty() || !m_Console)
			return;
		if (!m_Console->GetSaveRam().SaveToFile(m_SaveRamFile))
			SS_CORE_ERROR("Could not write save RAM to '{}'", m_SaveRamFile.string());
	}

	uint16_t ReadMappedPad(uint32_t player)
	{
		uint16_t buttons = 0;
		if (player == 0)
		{
			static const std::pair<KeyCode, uint16_t> keys[] = {
				{ Key::Up, PadButton::Up }, { Key::Down, PadButton::Down }, { Key::Left, PadButton::Left }, { Key::Right, PadButton::Right },
				{ Key::Z, PadButton::A }, { Key::X, PadButton::B }, { Key::C, PadButton::C }, { Key::Enter, PadButton::Start },
				{ Key::A, PadButton::X }, { Key::S, PadButton::Y }, { Key::D, PadButton::Z }, { Key::Q, PadButton::Mode }
			};
			for (const auto& [key, button] : keys)
			{
				if (Input::IsKeyPressed(key))
					buttons |= button;
			}
		}

		if (Input::IsGamepadConnected(player))
		{
			static const std::pair<GamepadCode, uint16_t> pad[] = {
				{ Gamepad::DPadUp, PadButton::Up }, { Gamepad::DPadDown, PadButton::Down }, { Gamepad::DPadLeft, PadButton::Left },
				{ Gamepad::DPadRight, PadButton::Right }, { Gamepad::X, PadButton::A }, { Gamepad::A, PadButton::B },
				{ Gamepad::B, PadButton::C }, { Gamepad::Start, PadButton::Start }, { Gamepad::LeftBumper, PadButton::X },
				{ Gamepad::Y, PadButton::Y }, { Gamepad::RightBumper, PadButton::Z }, { Gamepad::Back, PadButton::Mode }
			};
			for (const auto& [code, button] : pad)
			{
				if (Input::IsGamepadButtonPressed(player, code))
					buttons |= button;
			}

			constexpr float deadZone = 0.5f;
			float x = Input::GetGamepadAxis(player, Gamepad::LeftX);
			float y = Input::GetGamepadAxis(player, Gamepad::LeftY);
			if (x < -deadZone) buttons |= PadButton::Left;
			if (x > deadZone) buttons |= PadButton::Right;
			// Gamepad y axes point down.
			if (y < -deadZone) buttons |= PadButton::Up;
			if (y > deadZone) buttons |= PadButton::Down;
		}
		return buttons;
	}

}
