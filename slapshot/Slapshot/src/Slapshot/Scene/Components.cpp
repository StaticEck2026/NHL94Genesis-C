#include "Slapshot/Scene/Components.h"

namespace Slapshot {

	bool SpriteAnimatorComponent::Play(const std::string& name)
	{
		for (size_t index = 0; index < Animations.size(); index++)
		{
			if (Animations[index].Name != name)
				continue;

			CurrentAnimation = static_cast<int32_t>(index);
			CurrentFrame = 0;
			FrameTime = 0.0f;
			Finished = false;
			Playing = true;
			return true;
		}
		return false;
	}

	void SpriteAnimatorComponent::AddFromGrid(const std::string& name, uint32_t firstColumn, uint32_t row, uint32_t frameCount, glm::vec2 cellSize, float frameDuration, bool loop)
	{
		SpriteAnimation animation;
		animation.Name = name;
		animation.Loop = loop;
		animation.Frames.reserve(frameCount);
		for (uint32_t frame = 0; frame < frameCount; frame++)
		{
			SpriteAnimationFrame animationFrame;
			animationFrame.SourceRect = { static_cast<float>(firstColumn + frame) * cellSize.x, static_cast<float>(row) * cellSize.y, cellSize.x, cellSize.y };
			animationFrame.Duration = frameDuration;
			animation.Frames.push_back(animationFrame);
		}
		Animations.push_back(std::move(animation));
	}

	void TilemapLayer::Resize(uint32_t width, uint32_t height)
	{
		width = std::min(width, TilemapComponent::MaxLayerSize);
		height = std::min(height, TilemapComponent::MaxLayerSize);

		std::vector<uint32_t> tiles(static_cast<size_t>(width) * height, Tile::Empty);
		for (uint32_t y = 0; y < std::min(height, Height); y++)
		{
			for (uint32_t x = 0; x < std::min(width, Width); x++)
				tiles[static_cast<size_t>(y) * width + x] = Tiles[static_cast<size_t>(y) * Width + x];
		}

		Tiles = std::move(tiles);
		Width = width;
		Height = height;
	}

}
