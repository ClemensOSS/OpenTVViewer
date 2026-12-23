#pragma once

#include <memory>
#include <optional>

struct PlaybackResourceUsage
{
	std::optional<double> processCpu;
	std::optional<unsigned int> gpu;
	std::optional<unsigned int> videoDecoder;
};

class PlaybackResourceMonitor final
{
public:
	PlaybackResourceMonitor();
	~PlaybackResourceMonitor();

	[[nodiscard]] PlaybackResourceUsage sample();

private:
	class Impl;
	std::unique_ptr<Impl> _impl;
};
