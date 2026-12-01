#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Slapshot {

	// File helpers that report failure through their return value instead of throwing.
	class FileSystem
	{
	public:
		[[nodiscard]] static std::optional<std::vector<uint8_t>> ReadBinary(const std::filesystem::path& path);
		[[nodiscard]] static std::optional<std::string> ReadText(const std::filesystem::path& path);
		// Creates missing parent directories. The file is written to a temporary name and renamed
		// into place so a crash never leaves a half-written file behind.
		[[nodiscard]] static bool WriteBinary(const std::filesystem::path& path, std::span<const uint8_t> data);
		[[nodiscard]] static bool WriteText(const std::filesystem::path& path, std::string_view text);

		[[nodiscard]] static bool Exists(const std::filesystem::path& path);
		[[nodiscard]] static bool IsDirectory(const std::filesystem::path& path);
		[[nodiscard]] static bool CreateDirectories(const std::filesystem::path& path);
		// Recursive copy that overwrites existing files. Symlinks are copied as links.
		[[nodiscard]] static bool Copy(const std::filesystem::path& from, const std::filesystem::path& to);
		[[nodiscard]] static bool Remove(const std::filesystem::path& path);

		// True when `path`, once normalized, is `root` or lies inside it. Used to keep
		// project-relative paths coming from files and agent commands inside the project.
		[[nodiscard]] static bool IsInside(const std::filesystem::path& path, const std::filesystem::path& root);
	};

}
