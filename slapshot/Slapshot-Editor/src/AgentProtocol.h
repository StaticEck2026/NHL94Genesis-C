#pragma once

#include "EditorContext.h"

#include <nlohmann/json.hpp>

#include <functional>
#include <vector>
#include <istream>
#include <map>
#include <ostream>
#include <string>

namespace Slapshot {

	// The editor's command interface for AI agents and automation.
	//
	// A request is one JSON object: { "id": <any>, "command": "entity.create", "params": { ... } }.
	// The reply is { "id": <same>, "ok": true, "result": { ... } } or
	// { "id": <same>, "ok": false, "error": "message" }. Over stdio each request and each reply is
	// a single line. "help" lists every command with its parameters.
	//
	// Commands never crash the editor: bad parameters, missing entities and failed builds come
	// back as errors.
	class AgentProtocol
	{
	public:
		explicit AgentProtocol(EditorContext& context);

		nlohmann::json Execute(const nlohmann::json& request);
		// Parses one line of JSON and executes it; malformed input gives an error reply.
		std::string ExecuteLine(const std::string& line);

		// Reads requests line by line until end of input or the "editor.quit" command, writing
		// a reply line for each. Returns the number of failed commands.
		uint32_t Serve(std::istream& input, std::ostream& output);

		bool IsQuitRequested() const { return m_QuitRequested; }

		struct CommandResult
		{
			bool Ok = true;
			nlohmann::json Value;
			std::string Error;
		};

		// Reads typed parameters, remembering the first problem instead of throwing.
		class Params
		{
		public:
			explicit Params(const nlohmann::json& json);

			std::string String(const char* key);
			std::string String(const char* key, const std::string& fallback);
			double Number(const char* key);
			double Number(const char* key, double fallback);
			int64_t Integer(const char* key);
			int64_t Integer(const char* key, int64_t fallback);
			bool Bool(const char* key, bool fallback);
			// The raw value (null when absent).
			const nlohmann::json& Value(const char* key) const;
			bool Has(const char* key) const;

			bool Failed() const { return !m_Error.empty(); }
			CommandResult Error() const { return { false, nullptr, m_Error }; }
		private:
			const nlohmann::json* Find(const char* key, bool required);
		private:
			const nlohmann::json& m_Json;
			std::string m_Error;
		};

		using Handler = std::function<CommandResult(Params& params)>;

		struct CommandInfo
		{
			std::string Description;
			// Parameter name -> description (names ending in '?' are optional).
			std::vector<std::pair<std::string, std::string>> Parameters;
			Handler Run;
		};
		const std::map<std::string, CommandInfo>& GetCommands() const { return m_Commands; }

		// Adds a command (or replaces one): for applications that embed the protocol and have
		// more to offer, such as the editor's window.
		void RegisterCommand(const std::string& name, const std::string& description,
			std::vector<std::pair<std::string, std::string>> parameters, Handler handler)
		{
			Register(name, description, std::move(parameters), std::move(handler));
		}
	private:
		void Register(const std::string& name, const std::string& description,
			std::vector<std::pair<std::string, std::string>> parameters, Handler handler);
		void RegisterProjectCommands();
		void RegisterSceneCommands();
		void RegisterRuntimeCommands();
		void RegisterAssetCommands();
		void RegisterMegaDriveCommands();
	private:
		EditorContext& m_Context;
		std::map<std::string, CommandInfo> m_Commands;
		bool m_QuitRequested = false;
	};

}
