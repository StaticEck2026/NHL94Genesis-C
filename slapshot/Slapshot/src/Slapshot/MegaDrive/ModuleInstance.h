#pragma once

#include "Slapshot/Audio/AudioStreamBuffer.h"
#include "Slapshot/MegaDrive/Console.h"
#include "Slapshot/MegaDrive/Module.h"

#include <filesystem>
#include <optional>
#include <string>

namespace Slapshot::MegaDrive {

	// A module running inside the engine: its console, what its build produced, its sound
	// stream in the mixer and its save RAM file. Frames are paced by real time.
	class ModuleInstance
	{
	public:
		// At most this many console frames run per engine update (after a stall the console
		// slows down instead of trying to catch up all at once).
		static constexpr uint32_t MaxFramesPerUpdate = 4;

		// Builds and starts a module. Returns nullptr with `error` set on failure; `build`
		// (optional) receives the build messages either way.
		static Ref<ModuleInstance> Create(const std::filesystem::path& modulePath, const std::filesystem::path& buildDirectory,
			std::string& error, ModuleBuildResult* build = nullptr);
		~ModuleInstance();

		ModuleInstance(const ModuleInstance&) = delete;
		ModuleInstance& operator=(const ModuleInstance&) = delete;

		Console& GetConsole() { return *m_Console; }
		const Console& GetConsole() const { return *m_Console; }
		const ModuleDefinition& GetDefinition() const { return m_Definition; }
		const std::vector<ModuleSymbol>& GetSymbols() const { return m_Symbols; }
		const std::vector<SharedValue>& GetSharedValues() const { return m_Shared; }

		const SharedValue* FindShared(std::string_view name) const;
		std::optional<uint32_t> FindSymbol(std::string_view name) const;

		// Shared values and work RAM addresses ($FF0000-$FFFFFF, or $E00000 mirrors).
		int64_t ReadShared(const SharedValue& value) const;
		void WriteShared(const SharedValue& value, int64_t data);
		static bool IsWorkRamAddress(uint32_t address) { return (address & 0xFFFFFF) >= 0xE00000; }

		// Runs as many frames as `seconds` of real time covers (see MaxFramesPerUpdate).
		// Returns the number of frames run.
		uint32_t Update(float seconds);
		// Runs exactly `frames` frames now, ignoring pausing and pacing.
		void RunFrames(uint32_t frames);

		bool IsPaused() const { return m_Paused; }
		void SetPaused(bool paused) { m_Paused = paused; }
		// While paused, the next updates run these many frames.
		void Step(uint32_t frames) { m_StepFrames += frames; }

		void SetVolume(float volume);
		const Ref<AudioStreamBuffer>& GetAudioStream() const { return m_Audio; }

		// Writes save RAM to disk when it changed (also done on destruction).
		void FlushSaveRam();
		const std::filesystem::path& GetSaveRamFile() const { return m_SaveRamFile; }
	private:
		ModuleInstance() = default;
	private:
		ModuleDefinition m_Definition;
		Ref<Console> m_Console;
		std::vector<ModuleSymbol> m_Symbols;
		std::vector<SharedValue> m_Shared;
		Ref<AudioStreamBuffer> m_Audio;
		std::filesystem::path m_SaveRamFile;
		double m_Accumulator = 0.0;
		bool m_Paused = false;
		uint32_t m_StepFrames = 0;
	};

	// The default mapping from the keyboard and gamepads to Mega Drive pads.
	//   Keyboard (player 1): arrows, Z/X/C = A/B/C, Enter = Start, A/S/D = X/Y/Z, Q = Mode.
	//   Gamepads (player n uses gamepad n-1, and player 1 also the keyboard): X/A/B = A/B/C,
	//   Start = Start, LB/Y/RB = X/Y/Z, Back = Mode, d-pad or left stick = directions.
	uint16_t ReadMappedPad(uint32_t player);

}
