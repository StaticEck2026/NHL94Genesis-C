#include "Slapshot/Core/FileSystem.h"

#include <fstream>
#include <system_error>

namespace Slapshot {

	std::optional<std::vector<uint8_t>> FileSystem::ReadBinary(const std::filesystem::path& path)
	{
		std::error_code error;
		if (!std::filesystem::is_regular_file(path, error))
			return std::nullopt;

		std::ifstream stream(path, std::ios::binary | std::ios::ate);
		if (!stream)
			return std::nullopt;

		std::streamoff size = stream.tellg();
		if (size < 0)
			return std::nullopt;

		std::vector<uint8_t> data(static_cast<size_t>(size));
		stream.seekg(0, std::ios::beg);
		if (size > 0 && !stream.read(reinterpret_cast<char*>(data.data()), size))
			return std::nullopt;
		return data;
	}

	std::optional<std::string> FileSystem::ReadText(const std::filesystem::path& path)
	{
		auto data = ReadBinary(path);
		if (!data)
			return std::nullopt;
		return std::string(data->begin(), data->end());
	}

	bool FileSystem::WriteBinary(const std::filesystem::path& path, std::span<const uint8_t> data)
	{
		std::error_code error;
		if (path.has_parent_path())
		{
			std::filesystem::create_directories(path.parent_path(), error);
			if (error)
				return false;
		}

		std::filesystem::path temporary = path;
		temporary += ".tmp";
		{
			std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
			if (!stream)
				return false;
			if (!data.empty())
				stream.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
			stream.flush();
			if (!stream)
			{
				stream.close();
				std::filesystem::remove(temporary, error);
				return false;
			}
		}

		std::filesystem::rename(temporary, path, error);
		if (error)
		{
			std::filesystem::remove(temporary, error);
			return false;
		}
		return true;
	}

	bool FileSystem::WriteText(const std::filesystem::path& path, std::string_view text)
	{
		return WriteBinary(path, std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(text.data()), text.size()));
	}

	bool FileSystem::Exists(const std::filesystem::path& path)
	{
		std::error_code error;
		return std::filesystem::exists(path, error);
	}

	bool FileSystem::IsDirectory(const std::filesystem::path& path)
	{
		std::error_code error;
		return std::filesystem::is_directory(path, error);
	}

	bool FileSystem::CreateDirectories(const std::filesystem::path& path)
	{
		std::error_code error;
		std::filesystem::create_directories(path, error);
		return !error;
	}

	bool FileSystem::Copy(const std::filesystem::path& from, const std::filesystem::path& to)
	{
		std::error_code error;
		if (to.has_parent_path())
		{
			std::filesystem::create_directories(to.parent_path(), error);
			if (error)
				return false;
		}
		std::filesystem::copy(from, to,
			std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing | std::filesystem::copy_options::copy_symlinks,
			error);
		return !error;
	}

	bool FileSystem::Remove(const std::filesystem::path& path)
	{
		std::error_code error;
		std::filesystem::remove_all(path, error);
		return !error;
	}

	bool FileSystem::IsInside(const std::filesystem::path& path, const std::filesystem::path& root)
	{
		std::error_code error;
		std::filesystem::path normalizedRoot = std::filesystem::weakly_canonical(root, error);
		if (error)
			return false;
		std::filesystem::path normalizedPath = std::filesystem::weakly_canonical(path, error);
		if (error)
			return false;

		auto rootIt = normalizedRoot.begin();
		auto pathIt = normalizedPath.begin();
		for (; rootIt != normalizedRoot.end(); ++rootIt, ++pathIt)
		{
			// A trailing separator on the root yields an empty final element.
			if (rootIt->empty())
				break;
			if (pathIt == normalizedPath.end() || *pathIt != *rootIt)
				return false;
		}
		return true;
	}

}
