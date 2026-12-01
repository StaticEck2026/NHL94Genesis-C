#include "AgentProtocol.h"

#include "Exporter.h"

#include "Slapshot/Core/Base64.h"
#include "Slapshot/Core/FileSystem.h"
#include "Slapshot/Core/Input.h"
#include "Slapshot/MegaDrive/EmulatedConsole.h"
#include "Slapshot/MegaDrive/M68000Disassembler.h"
#include "Slapshot/MegaDrive/ModuleInstance.h"
#include "Slapshot/Project/AssetManager.h"
#include "Slapshot/Project/Project.h"
#include "Slapshot/Scene/ComponentRegistry.h"
#include "Slapshot/Scene/SceneSerializer.h"
#include "Slapshot/Scripting/ScriptEngine.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace Slapshot {

	using Json = nlohmann::json;
	using CommandResult = AgentProtocol::CommandResult;
	using Params = AgentProtocol::Params;

	namespace {

		CommandResult Ok(Json value = Json::object())
		{
			return { true, std::move(value), {} };
		}

		CommandResult Fail(std::string message)
		{
			return { false, nullptr, std::move(message) };
		}

		std::string EntityId(Entity entity)
		{
			return std::to_string(static_cast<uint64_t>(entity.GetUUID()));
		}

		Json DescribeEntity(Entity entity)
		{
			Json components = Json::array();
			for (const ComponentInfo& info : ComponentRegistry::GetAll())
			{
				if (info.Has(entity))
					components.push_back(info.Name);
			}
			return { { "id", EntityId(entity) }, { "name", entity.GetName() }, { "components", std::move(components) } };
		}

		const char* StateName(SceneState state)
		{
			switch (state)
			{
				case SceneState::Edit:     return "edit";
				case SceneState::Play:     return "play";
				case SceneState::Simulate: return "simulate";
			}
			return "edit";
		}

		std::string Hex(std::span<const uint8_t> bytes)
		{
			static constexpr char digits[] = "0123456789ABCDEF";
			std::string text;
			text.reserve(bytes.size() * 2);
			for (uint8_t byte : bytes)
			{
				text += digits[byte >> 4];
				text += digits[byte & 15];
			}
			return text;
		}

		std::optional<std::vector<uint8_t>> ParseHex(const std::string& text)
		{
			auto nibble = [](char c) -> int
			{
				if (c >= '0' && c <= '9') return c - '0';
				if (c >= 'a' && c <= 'f') return c - 'a' + 10;
				if (c >= 'A' && c <= 'F') return c - 'A' + 10;
				return -1;
			};
			std::string digits;
			for (char c : text)
			{
				if (c != ' ')
					digits += c;
			}
			if (digits.size() % 2 != 0)
				return std::nullopt;
			std::vector<uint8_t> bytes;
			for (size_t i = 0; i < digits.size(); i += 2)
			{
				int high = nibble(digits[i]), low = nibble(digits[i + 1]);
				if (high < 0 || low < 0)
					return std::nullopt;
				bytes.push_back(static_cast<uint8_t>(high << 4 | low));
			}
			return bytes;
		}

		// "#RRGGBB" / "#RRGGBBAA" -> 0xAABBGGRR
		std::optional<uint32_t> ParseColor(const std::string& text)
		{
			auto bytes = text.starts_with("#") ? ParseHex(text.substr(1)) : std::nullopt;
			if (!bytes || (bytes->size() != 3 && bytes->size() != 4))
				return std::nullopt;
			return PackRGBA((*bytes)[0], (*bytes)[1], (*bytes)[2], bytes->size() == 4 ? (*bytes)[3] : 255);
		}

		std::optional<KeyCode> ParseKey(const Json& value)
		{
			if (value.is_number_integer())
			{
				int64_t code = value.get<int64_t>();
				if (code >= 0 && code <= Key::Last)
					return static_cast<KeyCode>(code);
				return std::nullopt;
			}
			if (!value.is_string())
				return std::nullopt;

			std::string name = value.get<std::string>();
			if (name.size() == 1 && name[0] >= 'A' && name[0] <= 'Z')
				return static_cast<KeyCode>(Key::A + (name[0] - 'A'));
			if (name.size() == 1 && name[0] >= '0' && name[0] <= '9')
				return static_cast<KeyCode>(Key::D0 + (name[0] - '0'));
			static const std::pair<const char*, KeyCode> named[] = {
				{ "Space", Key::Space }, { "Escape", Key::Escape }, { "Enter", Key::Enter }, { "Tab", Key::Tab },
				{ "Backspace", Key::Backspace }, { "Up", Key::Up }, { "Down", Key::Down }, { "Left", Key::Left }, { "Right", Key::Right },
				{ "LeftShift", Key::LeftShift }, { "LeftControl", Key::LeftControl }, { "LeftAlt", Key::LeftAlt },
				{ "RightShift", Key::RightShift }, { "RightControl", Key::RightControl }, { "RightAlt", Key::RightAlt },
				{ "F1", Key::F1 }, { "F2", Key::F2 }, { "F3", Key::F3 }, { "F4", Key::F4 }, { "F5", Key::F5 }, { "F6", Key::F6 },
				{ "F7", Key::F7 }, { "F8", Key::F8 }, { "F9", Key::F9 }, { "F10", Key::F10 }, { "F11", Key::F11 }, { "F12", Key::F12 }
			};
			for (const auto& [keyName, code] : named)
			{
				if (name == keyName)
					return code;
			}
			return std::nullopt;
		}

		std::optional<GamepadCode> ParseGamepadButton(const std::string& name)
		{
			static const std::pair<const char*, GamepadCode> buttons[] = {
				{ "A", Gamepad::A }, { "B", Gamepad::B }, { "X", Gamepad::X }, { "Y", Gamepad::Y },
				{ "LeftBumper", Gamepad::LeftBumper }, { "RightBumper", Gamepad::RightBumper }, { "Back", Gamepad::Back },
				{ "Start", Gamepad::Start }, { "Guide", Gamepad::Guide }, { "LeftThumb", Gamepad::LeftThumb },
				{ "RightThumb", Gamepad::RightThumb }, { "DPadUp", Gamepad::DPadUp }, { "DPadRight", Gamepad::DPadRight },
				{ "DPadDown", Gamepad::DPadDown }, { "DPadLeft", Gamepad::DPadLeft }
			};
			for (const auto& [buttonName, code] : buttons)
			{
				if (name == buttonName)
					return code;
			}
			return std::nullopt;
		}

		std::optional<Gamepad::Axis> ParseGamepadAxis(const std::string& name)
		{
			static const std::pair<const char*, Gamepad::Axis> axes[] = {
				{ "LeftX", Gamepad::LeftX }, { "LeftY", Gamepad::LeftY }, { "RightX", Gamepad::RightX }, { "RightY", Gamepad::RightY },
				{ "LeftTrigger", Gamepad::LeftTrigger }, { "RightTrigger", Gamepad::RightTrigger }
			};
			for (const auto& [axisName, axis] : axes)
			{
				if (name == axisName)
					return axis;
			}
			return std::nullopt;
		}

		// Writes an image to an asset path (or absolute path), or returns it as Base64.
		CommandResult DeliverImage(const Image& image, const std::string& path, bool inlineData)
		{
			Json result = { { "width", image.Width }, { "height", image.Height }, { "hash", std::format("{:016x}", image.Hash()) } };
			if (!path.empty())
			{
				auto resolved = AssetManager::ResolvePath(path);
				if (!resolved)
					return Fail(std::format("'{}' is outside the asset directory", path));
				if (!image.SavePNG(*resolved))
					return Fail(std::format("could not write '{}'", resolved->string()));
				result["path"] = resolved->string();
			}
			if (inlineData || path.empty())
				result["png"] = Base64::Encode(image.EncodePNG());
			return Ok(std::move(result));
		}

		Image ImageFromRGBA(const uint32_t* pixels, uint32_t width, uint32_t height, uint32_t stride)
		{
			Image image(width, height);
			for (uint32_t y = 0; y < height; y++)
				for (uint32_t x = 0; x < width; x++)
					image.SetPixel(x, y, pixels[y * stride + x]);
			return image;
		}

	}

	// --- Params --------------------------------------------------------------------------------

	AgentProtocol::Params::Params(const Json& json)
		: m_Json(json)
	{
		if (!json.is_object() && !json.is_null())
			m_Error = "\"params\" must be an object";
	}

	const Json* AgentProtocol::Params::Find(const char* key, bool required)
	{
		if (!m_Json.is_object() || !m_Json.contains(key))
		{
			if (required && m_Error.empty())
				m_Error = std::format("missing parameter \"{}\"", key);
			return nullptr;
		}
		return &m_Json[key];
	}

	bool AgentProtocol::Params::Has(const char* key) const
	{
		return m_Json.is_object() && m_Json.contains(key) && !m_Json[key].is_null();
	}

	const Json& AgentProtocol::Params::Value(const char* key) const
	{
		static const Json s_Null;
		return m_Json.is_object() && m_Json.contains(key) ? m_Json[key] : s_Null;
	}

	std::string AgentProtocol::Params::String(const char* key)
	{
		const Json* value = Find(key, true);
		if (!value)
			return {};
		if (!value->is_string())
		{
			if (m_Error.empty())
				m_Error = std::format("parameter \"{}\" must be a string", key);
			return {};
		}
		return value->get<std::string>();
	}

	std::string AgentProtocol::Params::String(const char* key, const std::string& fallback)
	{
		return Has(key) ? String(key) : fallback;
	}

	double AgentProtocol::Params::Number(const char* key)
	{
		const Json* value = Find(key, true);
		if (!value)
			return 0.0;
		if (!value->is_number() || !std::isfinite(value->get<double>()))
		{
			if (m_Error.empty())
				m_Error = std::format("parameter \"{}\" must be a finite number", key);
			return 0.0;
		}
		return value->get<double>();
	}

	double AgentProtocol::Params::Number(const char* key, double fallback)
	{
		return Has(key) ? Number(key) : fallback;
	}

	int64_t AgentProtocol::Params::Integer(const char* key)
	{
		const Json* value = Find(key, true);
		if (!value)
			return 0;
		if (value->is_number_unsigned() && value->get<uint64_t>() > static_cast<uint64_t>(std::numeric_limits<int64_t>::max()))
		{
			if (m_Error.empty())
				m_Error = std::format("parameter \"{}\" is too large", key);
			return 0;
		}
		if (value->is_number_integer())
			return value->get<int64_t>();
		// Addresses are often easier to give as "$FF0000" or "0xFF0000".
		if (value->is_string())
		{
			std::string text = value->get<std::string>();
			int base = 10;
			size_t start = 0;
			if (text.starts_with("0x") || text.starts_with("0X")) { base = 16; start = 2; }
			else if (text.starts_with("$")) { base = 16; start = 1; }
			int64_t parsed = 0;
			auto [end, error] = std::from_chars(text.data() + start, text.data() + text.size(), parsed, base);
			if (error == std::errc() && end == text.data() + text.size() && start < text.size())
				return parsed;
		}
		if (m_Error.empty())
			m_Error = std::format("parameter \"{}\" must be an integer (or \"$hex\" / \"0xhex\")", key);
		return 0;
	}

	int64_t AgentProtocol::Params::Integer(const char* key, int64_t fallback)
	{
		return Has(key) ? Integer(key) : fallback;
	}

	bool AgentProtocol::Params::Bool(const char* key, bool fallback)
	{
		const Json* value = Find(key, false);
		if (!value || value->is_null())
			return fallback;
		if (!value->is_boolean())
		{
			if (m_Error.empty())
				m_Error = std::format("parameter \"{}\" must be true or false", key);
			return fallback;
		}
		return value->get<bool>();
	}

	// --- Protocol --------------------------------------------------------------------------------

	AgentProtocol::AgentProtocol(EditorContext& context)
		: m_Context(context)
	{
		Register("help", "Lists every command with its parameters.", {}, [this](Params&) -> CommandResult
		{
			Json commands = Json::object();
			for (const auto& [name, info] : m_Commands)
			{
				Json parameters = Json::object();
				for (const auto& [parameter, description] : info.Parameters)
					parameters[parameter] = description;
				commands[name] = { { "description", info.Description }, { "params", std::move(parameters) } };
			}
			return Ok({ { "commands", std::move(commands) } });
		});

		Register("editor.quit", "Ends an agent session (the editor exits when it was started with --agent).", {}, [this](Params&) -> CommandResult
		{
			m_QuitRequested = true;
			return Ok();
		});

		Register("editor.status", "The editor's state: project, scene, play mode, selection, viewport.", {}, [this](Params&) -> CommandResult
		{
			Json status = {
				{ "state", StateName(m_Context.GetSceneState()) },
				{ "paused", m_Context.IsPaused() },
				{ "scene", m_Context.GetActiveScene()->GetName() },
				{ "scenePath", m_Context.GetScenePath() },
				{ "entityCount", m_Context.GetActiveScene()->GetAllEntities().size() },
				{ "viewport", { m_Context.GetViewportWidth(), m_Context.GetViewportHeight() } },
				{ "project", nullptr },
				{ "selected", nullptr }
			};
			if (Ref<Project> project = Project::GetActive())
				status["project"] = { { "name", project->GetConfig().Name }, { "file", project->GetFilePath().string() }, { "assets", Project::GetAssetDirectory().string() } };
			if (Entity selected = m_Context.GetSelectedEntity())
				status["selected"] = DescribeEntity(selected);
			return Ok(std::move(status));
		});

		RegisterProjectCommands();
		RegisterSceneCommands();
		RegisterRuntimeCommands();
		RegisterAssetCommands();
		RegisterMegaDriveCommands();

		Register("export.app", "Packages the project as a standalone macOS .app (saves nothing: save the project and scene first).",
			{ { "output", "directory to create the .app in" }, { "name?", "application name (default: the project's)" }, { "version?", "version string" } }, [](Params& p) -> CommandResult
		{
			ExportOptions options;
			options.OutputDirectory = p.String("output");
			options.AppName = p.String("name", "");
			options.Version = p.String("version", "1.0");
			if (p.Failed())
				return p.Error();
			ExportResult result = Exporter::ExportApp(options);
			if (!result.Success)
				return Fail(result.Error);
			return Ok({ { "app", result.AppPath.string() }, { "messages", result.Messages } });
		});
	}

	void AgentProtocol::Register(const std::string& name, const std::string& description,
		std::vector<std::pair<std::string, std::string>> parameters, Handler handler)
	{
		m_Commands[name] = { description, std::move(parameters), std::move(handler) };
	}

	Json AgentProtocol::Execute(const Json& request)
	{
		Json reply = Json::object();
		if (request.is_object() && request.contains("id"))
			reply["id"] = request["id"];

		if (!request.is_object() || !request.contains("command") || !request["command"].is_string())
		{
			reply["ok"] = false;
			reply["error"] = "a request is an object with a string \"command\" (send {\"command\": \"help\"} for the list)";
			return reply;
		}

		std::string name = request["command"].get<std::string>();
		auto it = m_Commands.find(name);
		if (it == m_Commands.end())
		{
			reply["ok"] = false;
			reply["error"] = std::format("unknown command \"{}\" (send {{\"command\": \"help\"}} for the list)", name);
			return reply;
		}

		static const Json s_NoParams = Json::object();
		Params params(request.contains("params") ? request["params"] : s_NoParams);
		CommandResult result = params.Failed() ? params.Error() : it->second.Run(params);
		if (result.Ok && params.Failed())
			result = params.Error();

		reply["ok"] = result.Ok;
		if (result.Ok)
			reply["result"] = std::move(result.Value);
		else
			reply["error"] = result.Error;
		return reply;
	}

	std::string AgentProtocol::ExecuteLine(const std::string& line)
	{
		Json request = Json::parse(line, nullptr, false);
		if (request.is_discarded())
			return Json{ { "ok", false }, { "error", "the request is not valid JSON" } }.dump();
		// Replies are always valid UTF-8 JSON; invalid bytes from the engine are replaced.
		return Execute(request).dump(-1, ' ', false, Json::error_handler_t::replace);
	}

	uint32_t AgentProtocol::Serve(std::istream& input, std::ostream& output)
	{
		uint32_t failures = 0;
		std::string line;
		while (!m_QuitRequested && std::getline(input, line))
		{
			if (line.find_first_not_of(" \t\r") == std::string::npos)
				continue;
			std::string reply = ExecuteLine(line);
			failures += reply.find("\"ok\":false") != std::string::npos;
			output << reply << '\n';
			output.flush();
		}
		return failures;
	}

	// --- Projects --------------------------------------------------------------------------------

	void AgentProtocol::RegisterProjectCommands()
	{
		Register("project.new", "Creates a project folder with an Assets directory and an empty main scene, and opens it.",
			{ { "directory", "folder to create the project in" }, { "name", "project name" } }, [this](Params& p) -> CommandResult
		{
			std::string directory = p.String("directory");
			std::string name = p.String("name");
			if (p.Failed())
				return p.Error();
			std::string error;
			if (!m_Context.NewProject(directory, name, error))
				return Fail(error);
			return Ok({ { "file", Project::GetActive()->GetFilePath().string() } });
		});

		Register("project.open", "Opens a .ssproj project and its start scene.", { { "path", "path of the .ssproj file" } }, [this](Params& p) -> CommandResult
		{
			std::string path = p.String("path");
			if (p.Failed())
				return p.Error();
			std::string error;
			if (!m_Context.OpenProject(path, error))
				return Fail(error);
			return Ok({ { "name", Project::GetActive()->GetConfig().Name }, { "scene", m_Context.GetScenePath() } });
		});

		Register("project.save", "Saves the project file.", {}, [this](Params&) -> CommandResult
		{
			std::string error;
			if (!m_Context.SaveProject(error))
				return Fail(error);
			return Ok();
		});

		Register("project.configure", "Changes project settings (all optional).",
			{ { "name?", "project name" }, { "startScene?", "asset path of the first scene" }, { "windowWidth?", "pixels" },
			  { "windowHeight?", "pixels" }, { "vsync?", "true/false" } }, [this](Params& p) -> CommandResult
		{
			Ref<Project> project = Project::GetActive();
			if (!project)
				return Fail("no project is open");
			ProjectConfig config = project->GetConfig();
			config.Name = p.String("name", config.Name);
			config.StartScene = p.String("startScene", config.StartScene.generic_string());
			config.WindowWidth = static_cast<uint32_t>(std::clamp<int64_t>(p.Integer("windowWidth", config.WindowWidth), 64, 16384));
			config.WindowHeight = static_cast<uint32_t>(std::clamp<int64_t>(p.Integer("windowHeight", config.WindowHeight), 64, 16384));
			config.VSync = p.Bool("vsync", config.VSync);
			if (p.Failed())
				return p.Error();
			project->GetConfig() = config;
			return Ok();
		});
	}

	// --- Scenes, entities, components -----------------------------------------------------------

	void AgentProtocol::RegisterSceneCommands()
	{
		auto findEntity = [this](Params& p, const char* key) -> Entity
		{
			std::string id = p.String(key);
			if (p.Failed())
				return {};
			return m_Context.FindEntity(id);
		};

		Register("scene.new", "Starts a new, empty scene (leaves play mode).", { { "name?", "scene name" } }, [this](Params& p) -> CommandResult
		{
			std::string name = p.String("name", "Untitled");
			if (p.Failed())
				return p.Error();
			m_Context.NewScene(name);
			return Ok();
		});

		Register("scene.open", "Opens a scene file.", { { "path", "asset path of the .sscene file" } }, [this](Params& p) -> CommandResult
		{
			std::string path = p.String("path");
			if (p.Failed())
				return p.Error();
			std::string error;
			if (!m_Context.OpenScene(path, error))
				return Fail(error);
			return Ok({ { "entityCount", m_Context.GetEditorScene()->GetAllEntities().size() } });
		});

		Register("scene.save", "Saves the edited scene (not the play copy).", { { "path?", "asset path; defaults to the scene's file" } }, [this](Params& p) -> CommandResult
		{
			std::string path = p.String("path", "");
			if (p.Failed())
				return p.Error();
			std::string error;
			if (!m_Context.SaveScene(path, error))
				return Fail(error);
			return Ok({ { "path", m_Context.GetScenePath() } });
		});

		Register("scene.get", "The active scene as stored in a scene file (every entity and component).", {}, [this](Params&) -> CommandResult
		{
			return Ok(SceneSerializer(m_Context.GetActiveScene()).SerializeToJson());
		});

		Register("scene.settings", "Reads the scene settings, after applying any given fields (ClearColor, Gravity, PixelPerfect, ReferenceWidth, ReferenceHeight, ScaleMode, PixelAspectRatio, PostProcess).",
			{ { "set?", "object of settings to change" } }, [this](Params& p) -> CommandResult
		{
			Ref<Scene> scene = m_Context.GetEditorScene();
			if (p.Has("set"))
			{
				Json document = SceneSerializer(scene).SerializeToJson();
				Json settings = document["Settings"];
				settings.merge_patch(p.Value("set"));
				Json patch = { { "Scene", scene->GetName() }, { "Settings", settings } };
				Ref<Scene> probe = CreateRef<Scene>();
				SceneSerializer validator(probe);
				if (!validator.DeserializeFromJson(patch))
					return Fail(validator.GetError());
				scene->GetSettings() = probe->GetSettings();
				if (m_Context.GetActiveScene() != scene)
					m_Context.GetActiveScene()->GetSettings() = probe->GetSettings();
			}
			return Ok(SceneSerializer(scene).SerializeToJson()["Settings"]);
		});

		Register("entity.create", "Creates an entity, optionally with components ({\"SpriteRenderer\": {\"Color\": [1,0,0,1]}}).",
			{ { "name?", "entity name" }, { "components?", "object: component name -> fields" } }, [this](Params& p) -> CommandResult
		{
			std::string name = p.String("name", "Entity");
			if (p.Failed())
				return p.Error();
			const Json& components = p.Value("components");
			if (!components.is_null() && !components.is_object())
				return Fail("\"components\" must be an object of component name -> fields");

			Ref<Scene> scene = m_Context.GetActiveScene();
			Json description = { { "Name", name }, { "Components", components.is_null() ? Json::object() : components } };
			std::string error;
			Entity entity = SceneSerializer::DeserializeEntity(*scene, description, false, error);
			if (!entity)
				return Fail(error);
			return Ok(DescribeEntity(entity));
		});

		Register("entity.destroy", "Destroys an entity.", { { "entity", "entity id or name" } }, [this, findEntity](Params& p) -> CommandResult
		{
			Entity entity = findEntity(p, "entity");
			if (p.Failed())
				return p.Error();
			if (!entity)
				return Fail("no such entity");
			m_Context.GetActiveScene()->DestroyEntity(entity);
			return Ok();
		});

		Register("entity.duplicate", "Copies an entity with all its components.", { { "entity", "entity id or name" } }, [this, findEntity](Params& p) -> CommandResult
		{
			Entity entity = findEntity(p, "entity");
			if (p.Failed())
				return p.Error();
			if (!entity)
				return Fail("no such entity");
			return Ok(DescribeEntity(m_Context.GetActiveScene()->DuplicateEntity(entity)));
		});

		Register("entity.rename", "Renames an entity.", { { "entity", "entity id or name" }, { "name", "new name" } }, [this, findEntity](Params& p) -> CommandResult
		{
			Entity entity = findEntity(p, "entity");
			std::string name = p.String("name");
			if (p.Failed())
				return p.Error();
			if (!entity)
				return Fail("no such entity");
			entity.GetComponent<TagComponent>().Tag = name;
			return Ok(DescribeEntity(entity));
		});

		Register("entity.list", "Every entity in the active scene with its components.", {}, [this](Params&) -> CommandResult
		{
			Json entities = Json::array();
			for (Entity entity : m_Context.GetActiveScene()->GetAllEntities())
				entities.push_back(DescribeEntity(entity));
			return Ok({ { "entities", std::move(entities) } });
		});

		Register("entity.get", "One entity with all component fields.", { { "entity", "entity id or name" } }, [this, findEntity](Params& p) -> CommandResult
		{
			Entity entity = findEntity(p, "entity");
			if (p.Failed())
				return p.Error();
			if (!entity)
				return Fail("no such entity");
			return Ok(SceneSerializer::SerializeEntity(entity));
		});

		Register("entity.select", "Selects an entity in the editor (or clears the selection without \"entity\").", { { "entity?", "entity id or name" } }, [this, findEntity](Params& p) -> CommandResult
		{
			if (!p.Has("entity"))
			{
				m_Context.SetSelectedEntity({});
				return Ok();
			}
			Entity entity = findEntity(p, "entity");
			if (p.Failed())
				return p.Error();
			if (!entity)
				return Fail("no such entity");
			m_Context.SetSelectedEntity(entity);
			return Ok(DescribeEntity(entity));
		});

		Register("entity.pick", "The entity drawn at a viewport pixel (as last rendered).", { { "x", "pixel column" }, { "y", "pixel row from the top" } }, [this](Params& p) -> CommandResult
		{
			int64_t x = p.Integer("x");
			int64_t y = p.Integer("y");
			if (p.Failed())
				return p.Error();
			Entity entity = m_Context.PickEntity(static_cast<int>(x), static_cast<int>(y));
			return Ok(entity ? DescribeEntity(entity) : Json(nullptr));
		});

		Register("component.list", "Every component type with its default fields.", {}, [this](Params&) -> CommandResult
		{
			Scene scratch;
			Entity probe = scratch.CreateEntity("probe");
			Json components = Json::object();
			for (const ComponentInfo& info : ComponentRegistry::GetAll())
			{
				info.Add(probe);
				components[info.Name] = info.Serialize(probe);
			}
			return Ok(std::move(components));
		});

		Register("component.add", "Adds a component (fields optional).",
			{ { "entity", "entity id or name" }, { "component", "component name" }, { "fields?", "object of fields" } }, [this, findEntity](Params& p) -> CommandResult
		{
			Entity entity = findEntity(p, "entity");
			std::string name = p.String("component");
			if (p.Failed())
				return p.Error();
			if (!entity)
				return Fail("no such entity");
			const ComponentInfo* info = ComponentRegistry::Find(name);
			if (!info)
				return Fail(std::format("unknown component \"{}\"", name));
			bool existed = info->Has(entity);
			info->Add(entity);
			if (p.Has("fields"))
			{
				std::string error;
				if (!info->Deserialize(entity, p.Value("fields"), error))
				{
					if (!existed)
						info->Remove(entity);
					return Fail(error);
				}
			}
			return Ok(info->Serialize(entity));
		});

		Register("component.set", "Changes some fields of a component; the others keep their values.",
			{ { "entity", "entity id or name" }, { "component", "component name" }, { "fields", "object of fields" } }, [this, findEntity](Params& p) -> CommandResult
		{
			Entity entity = findEntity(p, "entity");
			std::string name = p.String("component");
			if (p.Failed())
				return p.Error();
			if (!entity)
				return Fail("no such entity");
			const ComponentInfo* info = ComponentRegistry::Find(name);
			if (!info)
				return Fail(std::format("unknown component \"{}\"", name));
			if (!info->Has(entity))
				return Fail(std::format("the entity has no {} component (use component.add)", name));
			if (!p.Has("fields"))
				return Fail("missing parameter \"fields\"");
			std::string error;
			if (!info->Deserialize(entity, p.Value("fields"), error))
				return Fail(error);
			return Ok(info->Serialize(entity));
		});

		Register("component.remove", "Removes a component (not Transform).", { { "entity", "entity id or name" }, { "component", "component name" } }, [this, findEntity](Params& p) -> CommandResult
		{
			Entity entity = findEntity(p, "entity");
			std::string name = p.String("component");
			if (p.Failed())
				return p.Error();
			if (!entity)
				return Fail("no such entity");
			const ComponentInfo* info = ComponentRegistry::Find(name);
			if (!info)
				return Fail(std::format("unknown component \"{}\"", name));
			if (name == "Transform")
				return Fail("the Transform component cannot be removed");
			info->Remove(entity);
			return Ok();
		});

		Register("prefab.save", "Saves an entity as a prefab file.", { { "entity", "entity id or name" }, { "path", "asset path (.ssprefab)" } }, [this, findEntity](Params& p) -> CommandResult
		{
			Entity entity = findEntity(p, "entity");
			std::string path = p.String("path");
			if (p.Failed())
				return p.Error();
			if (!entity)
				return Fail("no such entity");
			auto resolved = AssetManager::ResolvePath(path);
			if (!resolved || !SceneSerializer::SavePrefab(entity, *resolved))
				return Fail(std::format("could not write the prefab '{}'", path));
			return Ok({ { "path", path } });
		});

		Register("prefab.instantiate", "Creates an entity from a prefab.", { { "path", "asset path" }, { "x?", "" }, { "y?", "" }, { "z?", "" } }, [this](Params& p) -> CommandResult
		{
			std::string path = p.String("path");
			glm::vec3 position(static_cast<float>(p.Number("x", 0.0)), static_cast<float>(p.Number("y", 0.0)), static_cast<float>(p.Number("z", 0.0)));
			if (p.Failed())
				return p.Error();
			Entity entity = m_Context.GetActiveScene()->InstantiatePrefab(path, position);
			if (!entity)
				return Fail(std::format("could not instantiate the prefab '{}'", path));
			return Ok(DescribeEntity(entity));
		});
	}

	// --- Play mode, viewport, input, scripts -------------------------------------------------

	void AgentProtocol::RegisterRuntimeCommands()
	{
		Register("runtime.play", "Starts play mode on a copy of the scene.", {}, [this](Params&) -> CommandResult
		{
			m_Context.Play();
			return Ok();
		});

		Register("runtime.simulate", "Runs physics only (no scripts) on a copy of the scene.", {}, [this](Params&) -> CommandResult
		{
			m_Context.Simulate();
			return Ok();
		});

		Register("runtime.stop", "Leaves play or simulation and returns to the edited scene.", {}, [this](Params&) -> CommandResult
		{
			m_Context.Stop();
			return Ok();
		});

		Register("runtime.pause", "Pauses or resumes the active scene.", { { "paused", "true/false" } }, [this](Params& p) -> CommandResult
		{
			bool paused = p.Bool("paused", true);
			if (p.Failed())
				return p.Error();
			m_Context.SetPaused(paused);
			return Ok();
		});

		Register("runtime.step", "Advances the scene by whole frames and renders the viewport.",
			{ { "frames?", "number of updates (default 1, at most 36000)" }, { "timestep?", "seconds per update (default 1/60)" } }, [this](Params& p) -> CommandResult
		{
			int64_t frames = p.Integer("frames", 1);
			double timestep = p.Number("timestep", 1.0 / 60.0);
			if (p.Failed())
				return p.Error();
			if (frames < 0 || frames > 36000)
				return Fail("\"frames\" must be between 0 and 36000");
			if (!(timestep > 0.0) || timestep > 1.0)
				return Fail("\"timestep\" must be in (0, 1] seconds");
			m_Context.Step(static_cast<uint32_t>(frames), static_cast<float>(timestep));
			const auto& scene = m_Context.GetActiveScene();
			Json result = { { "time", scene->GetTime() }, { "frame", scene->GetFrameCount() } };
			if (ScriptEngine* scripts = scene->GetScriptEngine())
				result["scriptErrors"] = scripts->GetErrors().size();
			return Ok(std::move(result));
		});

		Register("viewport.resize", "Sets the viewport size in pixels.", { { "width", "pixels" }, { "height", "pixels" } }, [this](Params& p) -> CommandResult
		{
			int64_t width = p.Integer("width");
			int64_t height = p.Integer("height");
			if (p.Failed())
				return p.Error();
			if (width < 1 || height < 1 || width > Framebuffer::MaxSize || height > Framebuffer::MaxSize)
				return Fail(std::format("the viewport size must be between 1 and {}", Framebuffer::MaxSize));
			m_Context.ResizeViewport(static_cast<uint32_t>(width), static_cast<uint32_t>(height));
			return Ok();
		});

		Register("viewport.camera", "Moves the editor camera (all optional); returns its position and zoom.",
			{ { "x?", "world x of the view centre" }, { "y?", "world y" }, { "zoom?", "world units visible vertically" } }, [this](Params& p) -> CommandResult
		{
			EditorCamera& camera = m_Context.GetEditorCamera();
			glm::vec2 position = camera.GetPosition();
			position.x = static_cast<float>(p.Number("x", position.x));
			position.y = static_cast<float>(p.Number("y", position.y));
			double zoom = p.Number("zoom", camera.GetZoom());
			if (p.Failed())
				return p.Error();
			camera.SetPosition(position);
			camera.SetZoom(static_cast<float>(zoom));
			return Ok({ { "x", camera.GetPosition().x }, { "y", camera.GetPosition().y }, { "zoom", camera.GetZoom() } });
		});

		Register("viewport.screenshot", "Renders the viewport and returns it as a PNG (to a file and/or Base64).",
			{ { "path?", "asset path (or absolute) to write the PNG to" }, { "inline?", "also return Base64 when writing a file" }, { "colliders?", "draw physics shapes (editor view)" } }, [this](Params& p) -> CommandResult
		{
			std::string path = p.String("path", "");
			bool inlineData = p.Bool("inline", false);
			m_Context.ShowColliders = p.Bool("colliders", m_Context.ShowColliders);
			if (p.Failed())
				return p.Error();
			m_Context.Render();
			return DeliverImage(m_Context.ReadViewport(), path, inlineData);
		});

		Register("input.key", "Presses or releases a key (name such as \"Space\", \"A\", \"Left\", or a key code). Held until released.",
			{ { "key", "key name or code" }, { "pressed", "true/false" } }, [](Params& p) -> CommandResult
		{
			auto key = ParseKey(p.Value("key"));
			bool pressed = p.Bool("pressed", true);
			if (p.Failed())
				return p.Error();
			if (!key)
				return Fail("unknown key (use a letter, a digit, Space, Enter, Escape, Tab, Backspace, arrows, F1-F12, modifiers or a code)");
			Input::SetKeyState(*key, pressed);
			return Ok();
		});

		Register("input.gamepad", "Connects a gamepad, sets a button or an axis.",
			{ { "index", "0-7" }, { "connected?", "true/false" }, { "button?", "A, B, X, Y, Start, Back, DPadUp, ..." }, { "pressed?", "true/false" },
			  { "axis?", "LeftX, LeftY, RightX, RightY, LeftTrigger, RightTrigger" }, { "value?", "-1..1" } }, [](Params& p) -> CommandResult
		{
			int64_t index = p.Integer("index");
			if (p.Failed())
				return p.Error();
			if (index < 0 || index >= Gamepad::MaxGamepads)
				return Fail("\"index\" must be 0-7");
			uint32_t gamepad = static_cast<uint32_t>(index);
			if (p.Has("connected"))
				Input::SetGamepadConnected(gamepad, p.Bool("connected", true));
			if (p.Has("button"))
			{
				auto button = ParseGamepadButton(p.String("button"));
				if (!button)
					return Fail("unknown gamepad button");
				Input::SetGamepadButtonState(gamepad, *button, p.Bool("pressed", true));
			}
			if (p.Has("axis"))
			{
				auto axis = ParseGamepadAxis(p.String("axis"));
				if (!axis)
					return Fail("unknown gamepad axis");
				Input::SetGamepadAxis(gamepad, *axis, static_cast<float>(std::clamp(p.Number("value"), -1.0, 1.0)));
			}
			if (p.Failed())
				return p.Error();
			return Ok();
		});

		Register("input.mouse", "Moves the mouse (viewport pixels) and sets a button.",
			{ { "x?", "" }, { "y?", "" }, { "button?", "0 left, 1 right, 2 middle" }, { "pressed?", "true/false" } }, [](Params& p) -> CommandResult
		{
			glm::vec2 position = Input::GetMousePosition();
			position.x = static_cast<float>(p.Number("x", position.x));
			position.y = static_cast<float>(p.Number("y", position.y));
			int64_t button = p.Integer("button", -1);
			bool pressed = p.Bool("pressed", true);
			if (p.Failed())
				return p.Error();
			Input::SetMousePosition(position);
			if (button >= 0 && button <= Mouse::Last)
				Input::SetMouseButtonState(static_cast<MouseCode>(button), pressed);
			return Ok();
		});

		Register("input.release", "Releases every key, button and axis.", {}, [](Params&) -> CommandResult
		{
			Input::Reset();
			return Ok();
		});

		Register("lua.execute", "Runs Lua in the playing scene and returns its results as text.", { { "code", "Lua source" } }, [this](Params& p) -> CommandResult
		{
			std::string code = p.String("code");
			if (p.Failed())
				return p.Error();
			ScriptEngine* scripts = m_Context.GetActiveScene()->GetScriptEngine();
			if (!scripts)
				return Fail("Lua runs only in play mode (runtime.play)");
			std::string output;
			if (!scripts->Execute(code, output))
				return Fail(output);
			return Ok({ { "output", output } });
		});

		Register("script.errors", "Script errors raised in the playing scene (and clears them when \"clear\" is true).",
			{ { "clear?", "true/false" } }, [this](Params& p) -> CommandResult
		{
			bool clear = p.Bool("clear", false);
			if (p.Failed())
				return p.Error();
			ScriptEngine* scripts = m_Context.GetActiveScene()->GetScriptEngine();
			Json errors = Json::array();
			if (scripts)
			{
				for (const ScriptError& error : scripts->GetErrors())
					errors.push_back({ { "entity", std::to_string(static_cast<uint64_t>(error.Entity)) }, { "script", error.Script }, { "message", error.Message } });
				if (clear)
					scripts->ClearErrors();
			}
			return Ok({ { "errors", std::move(errors) } });
		});
	}

	// --- Assets ------------------------------------------------------------------------------

	void AgentProtocol::RegisterAssetCommands()
	{
		Register("asset.write", "Writes a file in the asset directory (text, or binary as Base64). Cached copies are reloaded.",
			{ { "path", "asset path" }, { "text?", "file contents" }, { "base64?", "binary contents" } }, [](Params& p) -> CommandResult
		{
			std::string path = p.String("path");
			if (p.Failed())
				return p.Error();
			if (std::filesystem::path(path).is_absolute())
				return Fail("asset.write takes a path relative to the asset directory");
			auto resolved = AssetManager::ResolvePath(path);
			if (!resolved)
				return Fail(std::format("'{}' is outside the asset directory", path));

			bool written = false;
			if (p.Has("text"))
			{
				written = FileSystem::WriteText(*resolved, p.String("text"));
			}
			else if (p.Has("base64"))
			{
				auto bytes = Base64::Decode(p.String("base64"));
				if (!bytes)
					return Fail("\"base64\" is not valid Base64");
				written = FileSystem::WriteBinary(*resolved, *bytes);
			}
			else
			{
				return Fail("give \"text\" or \"base64\"");
			}
			if (p.Failed())
				return p.Error();
			if (!written)
				return Fail(std::format("could not write '{}'", resolved->string()));
			AssetManager::Invalidate(path);
			return Ok({ { "path", path } });
		});

		Register("asset.read", "Reads a file in the asset directory.", { { "path", "asset path" }, { "base64?", "return binary as Base64" } }, [](Params& p) -> CommandResult
		{
			std::string path = p.String("path");
			bool base64 = p.Bool("base64", false);
			if (p.Failed())
				return p.Error();
			auto resolved = AssetManager::ResolvePath(path);
			auto data = resolved ? FileSystem::ReadBinary(*resolved) : std::nullopt;
			if (!data)
				return Fail(std::format("could not read '{}'", path));
			if (base64)
				return Ok({ { "base64", Base64::Encode(*data) } });
			return Ok({ { "text", std::string(data->begin(), data->end()) } });
		});

		Register("asset.list", "Lists files under an asset directory.", { { "directory?", "asset path (default: the root)" } }, [](Params& p) -> CommandResult
		{
			std::string directory = p.String("directory", ".");
			if (p.Failed())
				return p.Error();
			auto resolved = AssetManager::ResolvePath(directory);
			if (!resolved || !FileSystem::IsDirectory(*resolved))
				return Fail(std::format("'{}' is not a directory in the assets", directory));

			Json files = Json::array();
			std::error_code error;
			for (auto it = std::filesystem::recursive_directory_iterator(*resolved, error); !error && it != std::filesystem::recursive_directory_iterator(); it.increment(error))
			{
				if (it->path().filename() == ".slapshot")
				{
					it.disable_recursion_pending();
					continue;
				}
				if (it->is_regular_file(error))
				{
					if (auto assetPath = AssetManager::MakeAssetPath(it->path()))
						files.push_back(*assetPath);
				}
				if (files.size() >= 10000)
					break;
			}
			std::sort(files.begin(), files.end());
			return Ok({ { "files", std::move(files) } });
		});

		Register("asset.image", "Creates a PNG from text: each row is a string of palette indices (0-9, a-z; '.' or ' ' is transparent).",
			{ { "path", "asset path (.png)" }, { "palette", "array of \"#RRGGBB\"/\"#RRGGBBAA\" colours" }, { "rows", "array of strings, all the same length" },
			  { "scale?", "whole-number magnification (default 1)" } }, [](Params& p) -> CommandResult
		{
			std::string path = p.String("path");
			int64_t scale = p.Integer("scale", 1);
			if (p.Failed())
				return p.Error();
			const Json& paletteJson = p.Value("palette");
			const Json& rowsJson = p.Value("rows");
			if (!paletteJson.is_array() || paletteJson.empty() || paletteJson.size() > 36)
				return Fail("\"palette\" must be an array of 1-36 colours");
			if (!rowsJson.is_array() || rowsJson.empty() || rowsJson.size() > 4096)
				return Fail("\"rows\" must be an array of 1-4096 strings");
			if (scale < 1 || scale > 64)
				return Fail("\"scale\" must be 1-64");

			std::vector<uint32_t> palette;
			for (const Json& color : paletteJson)
			{
				auto parsed = color.is_string() ? ParseColor(color.get<std::string>()) : std::nullopt;
				if (!parsed)
					return Fail("palette colours are \"#RRGGBB\" or \"#RRGGBBAA\"");
				palette.push_back(*parsed);
			}

			size_t width = rowsJson[0].is_string() ? rowsJson[0].get<std::string>().size() : 0;
			if (width == 0 || width > 4096)
				return Fail("rows must be non-empty strings of at most 4096 characters");
			Image image(static_cast<uint32_t>(width * static_cast<size_t>(scale)), static_cast<uint32_t>(rowsJson.size() * static_cast<size_t>(scale)), 0);
			for (size_t y = 0; y < rowsJson.size(); y++)
			{
				if (!rowsJson[y].is_string() || rowsJson[y].get<std::string>().size() != width)
					return Fail(std::format("row {} must be a string of {} characters", y, width));
				const std::string& row = rowsJson[y].get_ref<const std::string&>();
				for (size_t x = 0; x < width; x++)
				{
					char c = row[x];
					if (c == '.' || c == ' ')
						continue;
					int index = c >= '0' && c <= '9' ? c - '0' : (c >= 'a' && c <= 'z' ? c - 'a' + 10 : -1);
					if (index < 0 || static_cast<size_t>(index) >= palette.size())
						return Fail(std::format("row {} column {}: '{}' is not an index into the palette", y, x, c));
					for (int64_t sy = 0; sy < scale; sy++)
						for (int64_t sx = 0; sx < scale; sx++)
							image.SetPixel(static_cast<uint32_t>(x * static_cast<size_t>(scale) + static_cast<size_t>(sx)), static_cast<uint32_t>(y * static_cast<size_t>(scale) + static_cast<size_t>(sy)), palette[static_cast<size_t>(index)]);
				}
			}

			auto resolved = AssetManager::ResolvePath(path);
			if (!resolved || std::filesystem::path(path).is_absolute())
				return Fail(std::format("'{}' must be a path inside the asset directory", path));
			if (!image.SavePNG(*resolved))
				return Fail(std::format("could not write '{}'", resolved->string()));
			AssetManager::Invalidate(path);
			return Ok({ { "path", path }, { "width", image.Width }, { "height", image.Height } });
		});

		Register("asset.palette", "Creates a palette file (.sspal) from rows of up to 16 colours (colour 0 of a row is usually transparent).",
			{ { "path", "asset path" }, { "rows", "array of arrays of \"#RRGGBB\" colours" } }, [](Params& p) -> CommandResult
		{
			std::string path = p.String("path");
			if (p.Failed())
				return p.Error();
			const Json& rows = p.Value("rows");
			if (!rows.is_array() || rows.empty() || rows.size() > Palette::MaxRows)
				return Fail("\"rows\" must be an array of 1-256 rows");
			Palette palette(static_cast<uint32_t>(rows.size()));
			for (size_t row = 0; row < rows.size(); row++)
			{
				if (!rows[row].is_array() || rows[row].size() > Palette::ColorsPerRow)
					return Fail(std::format("row {} must be an array of at most 16 colours", row));
				for (size_t index = 0; index < rows[row].size(); index++)
				{
					auto color = rows[row][index].is_string() ? ParseColor(rows[row][index].get<std::string>()) : std::nullopt;
					if (!color)
						return Fail(std::format("row {} colour {} is not \"#RRGGBB\" or \"#RRGGBBAA\"", row, index));
					palette.SetColor(static_cast<uint32_t>(row), static_cast<uint32_t>(index), *color);
				}
			}
			auto resolved = AssetManager::ResolvePath(path);
			if (!resolved || std::filesystem::path(path).is_absolute() || !palette.SaveToFile(*resolved))
				return Fail(std::format("could not write '{}'", path));
			AssetManager::Invalidate(path);
			return Ok({ { "path", path } });
		});
	}

	// --- Mega Drive ----------------------------------------------------------------------------

	void AgentProtocol::RegisterMegaDriveCommands()
	{
		// The running module of an entity's MegaDrive component (play mode).
		auto findInstance = [this](Params& p, std::string& error) -> MegaDrive::ModuleInstance*
		{
			std::string id = p.String("entity");
			if (p.Failed())
				return nullptr;
			Entity entity = m_Context.FindEntity(id);
			if (!entity || !entity.HasComponent<MegaDriveComponent>())
			{
				error = "no entity with a MegaDrive component by that id or name";
				return nullptr;
			}
			auto& component = entity.GetComponent<MegaDriveComponent>();
			if (!component.Runtime && m_Context.GetSceneState() == SceneState::Play)
				m_Context.GetActiveScene()->StartMegaDrive(entity);
			if (!component.Runtime)
			{
				error = component.Error.empty() ? std::string("the module runs only in play mode (runtime.play)") : component.Error;
				return nullptr;
			}
			return component.Runtime.get();
		};

		auto emulated = [](MegaDrive::ModuleInstance& instance) -> MegaDrive::EmulatedConsole*
		{
			if (instance.GetConsole().GetKind() != MegaDrive::ConsoleKind::Emulated)
				return nullptr;
			return &static_cast<MegaDrive::EmulatedConsole&>(instance.GetConsole());
		};

		Register("md.build", "Builds a Mega Drive module (.ssmd, .asm, .c or ROM) and reports diagnostics, without running it.",
			{ { "module", "asset path of the module" } }, [](Params& p) -> CommandResult
		{
			std::string module = p.String("module");
			if (p.Failed())
				return p.Error();
			auto path = AssetManager::ResolvePath(module);
			if (!path)
				return Fail(std::format("'{}' is outside the asset directory", module));
			std::string error;
			auto definition = MegaDrive::ModuleDefinition::Load(*path, error);
			if (!definition)
				return Fail(error);
			std::filesystem::path buildDirectory = (Project::GetActive() ? Project::GetProjectDirectory() : std::filesystem::temp_directory_path()) / ".slapshot" / "agent-build";
			MegaDrive::ModuleBuildResult build = MegaDrive::ModuleBuilder::Build(*definition, buildDirectory);
			Json shared = Json::array();
			for (const MegaDrive::SharedValue& value : build.Shared)
				shared.push_back({ { "name", value.Name }, { "address", std::format("${:06X}", value.Address) }, { "type", MegaDrive::ToString(value.Type) } });
			return Ok({ { "success", build.Success }, { "type", MegaDrive::ToString(definition->Type) }, { "romSize", build.Rom.size() },
				{ "symbolCount", build.Symbols.size() }, { "shared", std::move(shared) }, { "errors", build.Errors }, { "messages", build.Messages } });
		});

		Register("md.symbols", "The running module's symbols (optionally filtered by a substring).", { { "entity", "entity id or name" }, { "filter?", "substring" } }, [findInstance](Params& p) -> CommandResult
		{
			std::string error;
			MegaDrive::ModuleInstance* instance = findInstance(p, error);
			std::string filter = p.String("filter", "");
			if (p.Failed())
				return p.Error();
			if (!instance)
				return Fail(error);
			Json symbols = Json::object();
			for (const MegaDrive::ModuleSymbol& symbol : instance->GetSymbols())
			{
				if (filter.empty() || symbol.Name.find(filter) != std::string::npos)
					symbols[symbol.Name] = std::format("${:06X}", symbol.Address);
				if (symbols.size() >= 5000)
					break;
			}
			return Ok(std::move(symbols));
		});

		Register("md.state", "The console's state: frame, error, CPU registers (emulated modules), shared values.", { { "entity", "entity id or name" } }, [findInstance, emulated](Params& p) -> CommandResult
		{
			std::string error;
			MegaDrive::ModuleInstance* instance = findInstance(p, error);
			if (!instance)
				return p.Failed() ? p.Error() : Fail(error);
			MegaDrive::Console& console = instance->GetConsole();
			Json shared = Json::object();
			for (const MegaDrive::SharedValue& value : instance->GetSharedValues())
				shared[value.Name] = instance->ReadShared(value);
			Json state = {
				{ "kind", console.GetKind() == MegaDrive::ConsoleKind::Emulated ? "emulated" : "hosted" },
				{ "frame", console.GetFrameCount() }, { "paused", instance->IsPaused() },
				{ "error", console.HasFailed() ? Json(console.GetError()) : Json(nullptr) },
				{ "display", { console.GetVdp().GetDisplayWidth(), console.GetVdp().GetDisplayHeight() } },
				{ "shared", std::move(shared) }
			};
			if (MegaDrive::EmulatedConsole* machine = emulated(*instance))
			{
				MegaDrive::M68000State cpu = machine->GetM68000State();
				Json data = Json::array(), address = Json::array();
				for (int i = 0; i < 8; i++)
				{
					data.push_back(std::format("${:08X}", cpu.D[i]));
					address.push_back(std::format("${:08X}", cpu.A[i]));
				}
				state["m68000"] = { { "pc", std::format("${:06X}", cpu.PC) }, { "sr", std::format("${:04X}", cpu.SR) }, { "d", std::move(data) },
					{ "a", std::move(address) }, { "usp", std::format("${:08X}", cpu.USP) }, { "ssp", std::format("${:08X}", cpu.SSP) },
					{ "stopped", cpu.Stopped }, { "cycles", cpu.TotalCycles } };
				const MegaDrive::Z80State& z80 = machine->GetZ80State();
				state["z80"] = { { "pc", std::format("${:04X}", z80.PC) }, { "sp", std::format("${:04X}", z80.SP) }, { "af", std::format("${:04X}", z80.AF) },
					{ "bc", std::format("${:04X}", z80.BC) }, { "de", std::format("${:04X}", z80.DE) }, { "hl", std::format("${:04X}", z80.HL) },
					{ "ix", std::format("${:04X}", z80.IX) }, { "iy", std::format("${:04X}", z80.IY) }, { "running", machine->IsZ80Running() } };
				state["frameTime"] = machine->GetFrameTime();
				state["lastStop"] = static_cast<int>(machine->GetLastStopReason());
			}
			return Ok(std::move(state));
		});

		Register("md.memory", "Reads 68000 memory as hex (work RAM in hosted modules; any address in emulated ones).",
			{ { "entity", "entity id or name" }, { "address", "start address (number, \"$FF0000\" or \"0xFF0000\")" }, { "length", "bytes, at most 65536" } }, [findInstance, emulated](Params& p) -> CommandResult
		{
			std::string error;
			MegaDrive::ModuleInstance* instance = findInstance(p, error);
			int64_t address = p.Integer("address");
			int64_t length = p.Integer("length");
			if (p.Failed())
				return p.Error();
			if (!instance)
				return Fail(error);
			if (address < 0 || address > 0xFFFFFF || length < 1 || length > 0x10000)
				return Fail("address must be $000000-$FFFFFF and length 1-65536");

			std::vector<uint8_t> bytes(static_cast<size_t>(length));
			MegaDrive::EmulatedConsole* machine = emulated(*instance);
			for (int64_t i = 0; i < length; i++)
			{
				uint32_t at = static_cast<uint32_t>((address + i) & 0xFFFFFF);
				if (machine)
					bytes[static_cast<size_t>(i)] = machine->Peek8(at);
				else if (MegaDrive::ModuleInstance::IsWorkRamAddress(at))
					bytes[static_cast<size_t>(i)] = instance->GetConsole().ReadWorkRam(at & 0xFFFF);
				else
					return Fail("hosted modules expose work RAM ($E00000-$FFFFFF) only");
			}
			return Ok({ { "address", std::format("${:06X}", address) }, { "hex", Hex(bytes) } });
		});

		Register("md.write", "Writes bytes (hex) to work RAM, or Z80 RAM in emulated modules.",
			{ { "entity", "entity id or name" }, { "address", "start address" }, { "hex", "bytes as hex, e.g. \"00FF12\"" } }, [findInstance, emulated](Params& p) -> CommandResult
		{
			std::string error;
			MegaDrive::ModuleInstance* instance = findInstance(p, error);
			int64_t address = p.Integer("address");
			std::string hex = p.String("hex");
			if (p.Failed())
				return p.Error();
			if (!instance)
				return Fail(error);
			auto bytes = ParseHex(hex);
			if (!bytes || bytes->empty() || bytes->size() > 0x10000)
				return Fail("\"hex\" must be 1-65536 bytes of hexadecimal");
			MegaDrive::EmulatedConsole* machine = emulated(*instance);
			for (size_t i = 0; i < bytes->size(); i++)
			{
				uint32_t at = static_cast<uint32_t>((address + static_cast<int64_t>(i)) & 0xFFFFFF);
				bool written = machine ? machine->Poke8(at, (*bytes)[i]) : MegaDrive::ModuleInstance::IsWorkRamAddress(at);
				if (!machine && written)
					instance->GetConsole().WriteWorkRam(at & 0xFFFF, (*bytes)[i]);
				if (!written)
					return Fail(std::format("${:06X} is not writable RAM", at));
			}
			return Ok({ { "written", bytes->size() } });
		});

		Register("md.disassemble", "Disassembles 68000 code (emulated modules).",
			{ { "entity", "entity id or name" }, { "address?", "start (default: the PC)" }, { "count?", "instructions (default 16, at most 1000)" } }, [findInstance, emulated](Params& p) -> CommandResult
		{
			std::string error;
			MegaDrive::ModuleInstance* instance = findInstance(p, error);
			if (!instance)
				return p.Failed() ? p.Error() : Fail(error);
			MegaDrive::EmulatedConsole* machine = emulated(*instance);
			if (!machine)
				return Fail("hosted modules run native code; there is no 68000 code to disassemble");
			int64_t address = p.Integer("address", machine->GetM68000State().PC);
			int64_t count = p.Integer("count", 16);
			if (p.Failed())
				return p.Error();
			if (count < 1 || count > 1000)
				return Fail("\"count\" must be 1-1000");

			std::map<uint32_t, std::string> symbolsByAddress;
			for (const MegaDrive::ModuleSymbol& symbol : instance->GetSymbols())
				symbolsByAddress.emplace(symbol.Address, symbol.Name);

			Json lines = Json::array();
			uint32_t at = static_cast<uint32_t>(address) & 0xFFFFFE;
			for (int64_t i = 0; i < count; i++)
			{
				MegaDrive::M68000Instruction instruction = MegaDrive::DisassembleM68000([machine](uint32_t a) { return machine->Peek16(a); }, at);
				Json line = { { "address", std::format("${:06X}", at) }, { "text", instruction.Text } };
				if (auto it = symbolsByAddress.find(at); it != symbolsByAddress.end())
					line["label"] = it->second;
				lines.push_back(std::move(line));
				at = (at + std::max<uint32_t>(instruction.Length, 2)) & 0xFFFFFF;
			}
			return Ok({ { "lines", std::move(lines) } });
		});

		Register("md.step", "Runs the console a number of frames, or single 68000 instructions (emulated), even when paused.",
			{ { "entity", "entity id or name" }, { "frames?", "frames (at most 3600)" }, { "instructions?", "68000 instructions (at most 100000)" } }, [findInstance, emulated](Params& p) -> CommandResult
		{
			std::string error;
			MegaDrive::ModuleInstance* instance = findInstance(p, error);
			int64_t frames = p.Integer("frames", 0);
			int64_t instructions = p.Integer("instructions", 0);
			if (p.Failed())
				return p.Error();
			if (!instance)
				return Fail(error);
			if (frames < 0 || frames > 3600 || instructions < 0 || instructions > 100000)
				return Fail("frames must be 0-3600 and instructions 0-100000");
			if (instructions > 0)
			{
				MegaDrive::EmulatedConsole* machine = emulated(*instance);
				if (!machine)
					return Fail("single instructions can only be stepped in emulated modules");
				for (int64_t i = 0; i < instructions && !machine->HasFailed(); i++)
					machine->StepInstruction();
			}
			instance->RunFrames(static_cast<uint32_t>(frames));
			Json result = { { "frame", instance->GetConsole().GetFrameCount() } };
			if (MegaDrive::EmulatedConsole* machine = emulated(*instance))
			{
				result["pc"] = std::format("${:06X}", machine->GetM68000State().PC);
				result["breakpointHit"] = machine->GetLastStopReason() == MegaDrive::StopReason::Breakpoint;
			}
			return Ok(std::move(result));
		});

		Register("md.breakpoint", "Adds (or removes) a 68000 breakpoint; returns the list.",
			{ { "entity", "entity id or name" }, { "address?", "address" }, { "remove?", "true to remove" }, { "clear?", "true to remove all" } }, [findInstance, emulated](Params& p) -> CommandResult
		{
			std::string error;
			MegaDrive::ModuleInstance* instance = findInstance(p, error);
			if (!instance)
				return p.Failed() ? p.Error() : Fail(error);
			MegaDrive::EmulatedConsole* machine = emulated(*instance);
			if (!machine)
				return Fail("breakpoints need an emulated module");
			if (p.Bool("clear", false))
				machine->ClearBreakpoints();
			if (p.Has("address"))
			{
				uint32_t address = static_cast<uint32_t>(p.Integer("address"));
				if (p.Bool("remove", false))
					machine->RemoveBreakpoint(address);
				else
					machine->AddBreakpoint(address);
			}
			if (p.Failed())
				return p.Error();
			Json list = Json::array();
			for (uint32_t address : machine->GetBreakpoints())
				list.push_back(std::format("${:06X}", address));
			return Ok({ { "breakpoints", std::move(list) } });
		});

		Register("md.pause", "Pauses or resumes the console (the scene keeps running).", { { "entity", "entity id or name" }, { "paused", "true/false" } }, [findInstance](Params& p) -> CommandResult
		{
			std::string error;
			MegaDrive::ModuleInstance* instance = findInstance(p, error);
			bool paused = p.Bool("paused", true);
			if (p.Failed())
				return p.Error();
			if (!instance)
				return Fail(error);
			instance->SetPaused(paused);
			return Ok();
		});

		Register("md.reset", "Power-cycles the console.", { { "entity", "entity id or name" } }, [findInstance](Params& p) -> CommandResult
		{
			std::string error;
			MegaDrive::ModuleInstance* instance = findInstance(p, error);
			if (!instance)
				return p.Failed() ? p.Error() : Fail(error);
			instance->GetConsole().Reset();
			return Ok();
		});

		Register("md.buttons", "Holds pad buttons for a player (the scene's input mapping overrides it while the component accepts input).",
			{ { "entity", "entity id or name" }, { "player", "1-4" }, { "buttons", "array of Up, Down, Left, Right, A, B, C, Start, X, Y, Z, Mode" } }, [findInstance](Params& p) -> CommandResult
		{
			std::string error;
			MegaDrive::ModuleInstance* instance = findInstance(p, error);
			int64_t player = p.Integer("player");
			if (p.Failed())
				return p.Error();
			if (!instance)
				return Fail(error);
			if (player < 1 || player > 4)
				return Fail("\"player\" must be 1-4");
			static const std::pair<const char*, uint16_t> names[] = {
				{ "Up", MegaDrive::PadButton::Up }, { "Down", MegaDrive::PadButton::Down }, { "Left", MegaDrive::PadButton::Left },
				{ "Right", MegaDrive::PadButton::Right }, { "A", MegaDrive::PadButton::A }, { "B", MegaDrive::PadButton::B },
				{ "C", MegaDrive::PadButton::C }, { "Start", MegaDrive::PadButton::Start }, { "X", MegaDrive::PadButton::X },
				{ "Y", MegaDrive::PadButton::Y }, { "Z", MegaDrive::PadButton::Z }, { "Mode", MegaDrive::PadButton::Mode }
			};
			uint16_t mask = 0;
			const Json& buttons = p.Value("buttons");
			if (!buttons.is_array())
				return Fail("\"buttons\" must be an array of button names");
			for (const Json& button : buttons)
			{
				bool found = false;
				for (const auto& [name, bit] : names)
				{
					if (button.is_string() && button.get<std::string>() == name)
					{
						mask |= bit;
						found = true;
					}
				}
				if (!found)
					return Fail("unknown button (Up, Down, Left, Right, A, B, C, Start, X, Y, Z, Mode)");
			}
			instance->GetConsole().GetControllers().SetButtons(static_cast<uint32_t>(player - 1), mask);
			return Ok({ { "mask", mask } });
		});

		Register("md.vdp", "VDP registers, colour RAM and vertical scroll RAM.", { { "entity", "entity id or name" } }, [findInstance](Params& p) -> CommandResult
		{
			std::string error;
			MegaDrive::ModuleInstance* instance = findInstance(p, error);
			if (!instance)
				return p.Failed() ? p.Error() : Fail(error);
			const MegaDrive::Vdp& vdp = instance->GetConsole().GetVdp();
			Json registers = Json::array(), cram = Json::array(), vsram = Json::array();
			for (uint32_t i = 0; i < MegaDrive::Vdp::RegisterCount; i++)
				registers.push_back(std::format("${:02X}", vdp.GetRegister(i)));
			for (uint16_t value : vdp.GetCRAM())
				cram.push_back(std::format("${:03X}", value));
			for (uint16_t value : vdp.GetVSRAM())
				vsram.push_back(value);
			return Ok({ { "registers", std::move(registers) }, { "cram", std::move(cram) }, { "vsram", std::move(vsram) } });
		});

		Register("md.sprites", "The VDP's sprite table in link order.", { { "entity", "entity id or name" } }, [findInstance](Params& p) -> CommandResult
		{
			std::string error;
			MegaDrive::ModuleInstance* instance = findInstance(p, error);
			if (!instance)
				return p.Failed() ? p.Error() : Fail(error);
			Json sprites = Json::array();
			for (const auto& sprite : instance->GetConsole().GetVdp().GetSprites())
				sprites.push_back({ { "index", sprite.Index }, { "x", sprite.X }, { "y", sprite.Y }, { "width", sprite.Width }, { "height", sprite.Height },
					{ "tile", sprite.Tile }, { "palette", sprite.Palette }, { "priority", sprite.Priority }, { "flipH", sprite.HFlip }, { "flipV", sprite.VFlip }, { "link", sprite.Link } });
			return Ok({ { "sprites", std::move(sprites) } });
		});

		Register("md.image", "Renders the screen, a plane, the tiles or the palettes as a PNG.",
			{ { "entity", "entity id or name" }, { "what", "screen, planeA, planeB, window, tiles or palette" }, { "path?", "asset path for the PNG" },
			  { "paletteLine?", "tiles: palette line 0-3" }, { "firstTile?", "tiles: first tile" }, { "count?", "tiles: number of tiles (default 2048)" } }, [findInstance](Params& p) -> CommandResult
		{
			std::string error;
			MegaDrive::ModuleInstance* instance = findInstance(p, error);
			std::string what = p.String("what");
			std::string path = p.String("path", "");
			int64_t paletteLine = p.Integer("paletteLine", 0);
			int64_t firstTile = p.Integer("firstTile", 0);
			int64_t count = p.Integer("count", 2048);
			if (p.Failed())
				return p.Error();
			if (!instance)
				return Fail(error);
			const MegaDrive::Vdp& vdp = instance->GetConsole().GetVdp();

			Image image;
			if (what == "screen")
			{
				image = ImageFromRGBA(vdp.GetFramebuffer(), vdp.GetDisplayWidth(), vdp.GetDisplayHeight(), MegaDrive::Vdp::MaxWidth);
			}
			else if (what == "planeA" || what == "planeB" || what == "window")
			{
				std::vector<uint32_t> pixels;
				uint32_t width = 0, height = 0;
				vdp.RenderPlane(what == "planeA" ? MegaDrive::Vdp::Plane::A : (what == "planeB" ? MegaDrive::Vdp::Plane::B : MegaDrive::Vdp::Plane::Window), pixels, width, height);
				image = ImageFromRGBA(pixels.data(), width, height, width);
			}
			else if (what == "tiles")
			{
				if (paletteLine < 0 || paletteLine > 3 || firstTile < 0 || firstTile >= 2048 || count < 1 || firstTile + count > 2048)
					return Fail("paletteLine 0-3, firstTile 0-2047, count with firstTile + count <= 2048");
				std::vector<uint32_t> pixels;
				uint32_t width = 0, height = 0;
				vdp.RenderTiles(static_cast<uint32_t>(paletteLine), static_cast<uint32_t>(firstTile), static_cast<uint32_t>(count), 32, pixels, width, height);
				image = ImageFromRGBA(pixels.data(), width, height, width);
			}
			else if (what == "palette")
			{
				uint32_t pixels[16 * 4];
				vdp.RenderPalettes(pixels);
				image = ImageFromRGBA(pixels, 16, 4, 16);
			}
			else
			{
				return Fail("\"what\" must be screen, planeA, planeB, window, tiles or palette");
			}
			return DeliverImage(image, path, false);
		});

		Register("md.savestate", "Saves or loads the console state (emulated modules) to or from an asset file.",
			{ { "entity", "entity id or name" }, { "path", "asset path" }, { "load?", "true to load instead of save" } }, [findInstance, emulated](Params& p) -> CommandResult
		{
			std::string error;
			MegaDrive::ModuleInstance* instance = findInstance(p, error);
			std::string path = p.String("path");
			bool load = p.Bool("load", false);
			if (p.Failed())
				return p.Error();
			if (!instance)
				return Fail(error);
			MegaDrive::EmulatedConsole* machine = emulated(*instance);
			if (!machine)
				return Fail("save states need an emulated module (hosted programs keep their state in native memory)");
			auto resolved = AssetManager::ResolvePath(path);
			if (!resolved)
				return Fail(std::format("'{}' is outside the asset directory", path));
			if (load)
			{
				auto data = FileSystem::ReadBinary(*resolved);
				if (!data || !machine->LoadState(*data))
					return Fail("the file is not a save state for this module");
				return Ok();
			}
			if (!FileSystem::WriteBinary(*resolved, machine->SaveState()))
				return Fail(std::format("could not write '{}'", resolved->string()));
			return Ok({ { "path", path } });
		});
	}

}
