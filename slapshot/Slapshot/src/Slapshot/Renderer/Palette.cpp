#include "Slapshot/Renderer/Palette.h"

#include "Slapshot/Core/FileSystem.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <cstring>

namespace Slapshot {

	Palette::Palette(uint32_t rows)
		: m_Rows(std::clamp(rows, 1u, MaxRows)), m_Colors(static_cast<size_t>(m_Rows) * ColorsPerRow, PackRGBA(0, 0, 0, 255))
	{
		for (uint32_t row = 0; row < m_Rows; row++)
			m_Colors[static_cast<size_t>(row) * ColorsPerRow] = 0;
	}

	uint32_t Palette::GetColor(uint32_t row, uint32_t index) const
	{
		if (row >= m_Rows || index >= ColorsPerRow)
			return 0;
		return m_Colors[static_cast<size_t>(row) * ColorsPerRow + index];
	}

	void Palette::SetColor(uint32_t row, uint32_t index, uint32_t rgba)
	{
		if (row >= m_Rows || index >= ColorsPerRow)
			return;
		uint32_t& color = m_Colors[static_cast<size_t>(row) * ColorsPerRow + index];
		if (color != rgba)
		{
			color = rgba;
			m_Dirty = true;
		}
	}

	void Palette::SetRow(uint32_t row, std::span<const uint32_t> colors)
	{
		for (uint32_t index = 0; index < ColorsPerRow && index < colors.size(); index++)
			SetColor(row, index, colors[index]);
	}

	void Palette::CopyRow(uint32_t sourceRow, uint32_t destinationRow)
	{
		if (sourceRow >= m_Rows || destinationRow >= m_Rows || sourceRow == destinationRow)
			return;
		for (uint32_t index = 0; index < ColorsPerRow; index++)
			SetColor(destinationRow, index, GetColor(sourceRow, index));
	}

	void Palette::RotateRow(uint32_t row, uint32_t first, uint32_t last, int32_t steps)
	{
		if (row >= m_Rows || first >= last || last >= ColorsPerRow)
			return;

		auto begin = m_Colors.begin() + static_cast<ptrdiff_t>(static_cast<size_t>(row) * ColorsPerRow + first);
		int32_t count = static_cast<int32_t>(last - first + 1);
		int32_t shift = ((steps % count) + count) % count;
		if (shift == 0)
			return;
		// A positive step moves every colour toward a higher index.
		std::rotate(begin, begin + (count - shift), begin + count);
		m_Dirty = true;
	}

	uint32_t Palette::ColorFromCRAM(uint16_t value)
	{
		// The VDP's 3-bit channels map to these 8-bit levels (normal intensity).
		static constexpr uint8_t s_Levels[8] = { 0, 52, 87, 116, 144, 172, 206, 255 };
		return PackRGBA(s_Levels[(value >> 1) & 7], s_Levels[(value >> 5) & 7], s_Levels[(value >> 9) & 7], 255);
	}

	void Palette::SetFromCRAM(std::span<const uint16_t> cram)
	{
		for (uint32_t entry = 0; entry < cram.size() && entry < 64; entry++)
		{
			uint32_t index = entry % ColorsPerRow;
			uint32_t color = ColorFromCRAM(cram[entry]);
			// Colour 0 of each line is the transparent pixel value.
			SetColor(entry / ColorsPerRow, index, index == 0 ? (color & 0x00FFFFFFu) : color);
		}
	}

	const Ref<Texture2D>& Palette::GetTexture()
	{
		if (!m_Texture)
		{
			TextureSpecification specification;
			specification.Width = ColorsPerRow;
			specification.Height = m_Rows;
			specification.Format = ImageFormat::RGBA8;
			specification.Filter = TextureFilter::Nearest;
			m_Texture = Texture2D::Create(specification);
			m_Dirty = true;
		}

		if (m_Dirty && m_Texture)
		{
			m_Texture->SetData(std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(m_Colors.data()), m_Colors.size() * sizeof(uint32_t)));
			m_Dirty = false;
		}
		return m_Texture;
	}

	std::vector<uint8_t> Palette::IndexImage(const Image& image, uint32_t row) const
	{
		std::vector<uint8_t> indices;
		if (!image.IsValid() || row >= m_Rows)
			return indices;

		indices.resize(static_cast<size_t>(image.Width) * image.Height);
		const uint32_t* colors = &m_Colors[static_cast<size_t>(row) * ColorsPerRow];

		for (size_t i = 0; i < indices.size(); i++)
		{
			const uint8_t* pixel = &image.Pixels[i * 4];
			if (pixel[3] < 128)
			{
				indices[i] = 0;
				continue;
			}

			uint32_t best = 1;
			int32_t bestDistance = INT32_MAX;
			// Index 0 is transparent, so opaque pixels only match colours 1-15.
			for (uint32_t index = 1; index < ColorsPerRow; index++)
			{
				int32_t dr = static_cast<int32_t>(pixel[0]) - static_cast<int32_t>(colors[index] & 0xFF);
				int32_t dg = static_cast<int32_t>(pixel[1]) - static_cast<int32_t>((colors[index] >> 8) & 0xFF);
				int32_t db = static_cast<int32_t>(pixel[2]) - static_cast<int32_t>((colors[index] >> 16) & 0xFF);
				int32_t distance = dr * dr + dg * dg + db * db;
				if (distance < bestDistance)
				{
					bestDistance = distance;
					best = index;
				}
			}
			indices[i] = static_cast<uint8_t>(best);
		}
		return indices;
	}

	namespace {

		std::optional<uint32_t> ParseHexColor(const std::string& text)
		{
			if ((text.size() != 7 && text.size() != 9) || text[0] != '#')
				return std::nullopt;
			uint32_t value = 0;
			auto [end, error] = std::from_chars(text.data() + 1, text.data() + text.size(), value, 16);
			if (error != std::errc() || end != text.data() + text.size())
				return std::nullopt;
			if (text.size() == 7)
				return PackRGBA(static_cast<uint8_t>(value >> 16), static_cast<uint8_t>(value >> 8), static_cast<uint8_t>(value), 255);
			return PackRGBA(static_cast<uint8_t>(value >> 24), static_cast<uint8_t>(value >> 16), static_cast<uint8_t>(value >> 8), static_cast<uint8_t>(value));
		}

		std::string FormatHexColor(uint32_t rgba)
		{
			return std::format("#{:02X}{:02X}{:02X}{:02X}", rgba & 0xFF, (rgba >> 8) & 0xFF, (rgba >> 16) & 0xFF, (rgba >> 24) & 0xFF);
		}

	}

	Ref<Palette> Palette::LoadFromFile(const std::filesystem::path& path)
	{
		auto text = FileSystem::ReadText(path);
		if (!text)
		{
			SS_CORE_ERROR("Could not read palette '{}'", path.string());
			return nullptr;
		}

		nlohmann::json json = nlohmann::json::parse(*text, nullptr, false);
		if (json.is_discarded() || !json.is_object() || !json.contains("Rows") || !json["Rows"].is_array() || json["Rows"].empty())
		{
			SS_CORE_ERROR("Palette '{}' is not valid: expected an object with a non-empty \"Rows\" array", path.string());
			return nullptr;
		}

		const nlohmann::json& rows = json["Rows"];
		if (rows.size() > MaxRows)
		{
			SS_CORE_ERROR("Palette '{}' has {} rows; the maximum is {}", path.string(), rows.size(), MaxRows);
			return nullptr;
		}

		Ref<Palette> palette = CreateRef<Palette>(static_cast<uint32_t>(rows.size()));
		for (uint32_t row = 0; row < rows.size(); row++)
		{
			if (!rows[row].is_array() || rows[row].size() > ColorsPerRow)
			{
				SS_CORE_ERROR("Palette '{}': row {} must be an array of at most {} colours", path.string(), row, ColorsPerRow);
				return nullptr;
			}
			for (uint32_t index = 0; index < rows[row].size(); index++)
			{
				std::optional<uint32_t> color;
				if (rows[row][index].is_string())
					color = ParseHexColor(rows[row][index].get<std::string>());
				if (!color)
				{
					SS_CORE_ERROR("Palette '{}': row {} colour {} is not \"#RRGGBB\" or \"#RRGGBBAA\"", path.string(), row, index);
					return nullptr;
				}
				palette->SetColor(row, index, *color);
			}
		}
		return palette;
	}

	bool Palette::SaveToFile(const std::filesystem::path& path) const
	{
		nlohmann::json rows = nlohmann::json::array();
		for (uint32_t row = 0; row < m_Rows; row++)
		{
			nlohmann::json colors = nlohmann::json::array();
			for (uint32_t index = 0; index < ColorsPerRow; index++)
				colors.push_back(FormatHexColor(GetColor(row, index)));
			rows.push_back(std::move(colors));
		}

		nlohmann::json json;
		json["Rows"] = std::move(rows);
		return FileSystem::WriteText(path, json.dump(1, '\t'));
	}

}
