#pragma once

#include <memory>
#include <span>

struct AVFrame;
struct pl_frame;

struct OpenGlVideoTexture final
{
	unsigned int texture {};
	int width {};
	int height {};
	int internalFormat {};
};

class PlaceboRenderer final
{
public:
	PlaceboRenderer();
	~PlaceboRenderer();
	using GlFunction = void (*)();
	using GlResolver = GlFunction (*)(void *, const char *);
	bool initialize(bool allowSoftware = false, GlResolver resolver = nullptr,
		void *resolverContext = nullptr);
	bool render(const AVFrame& frame, unsigned int framebuffer,
		int width, int height, double displayAspectRatio, bool toneMappingEnabled = true);
	bool renderTextures(std::span<const OpenGlVideoTexture> inputTextures,
		const OpenGlVideoTexture& outputTexture, const AVFrame& metadata, bool toneMappingEnabled);

private:
	bool renderMappedFrame(const pl_frame& source, pl_frame& target,
		bool toneMappingEnabled);
	class Impl;
	std::unique_ptr<Impl> _impl;
};
