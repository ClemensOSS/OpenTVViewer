#pragma once

#include "SubtitleCue.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

class TeletextSubtitleDecoder final
{
public:
	TeletextSubtitleDecoder();
	~TeletextSubtitleDecoder();
	TeletextSubtitleDecoder(const TeletextSubtitleDecoder&) = delete;
	TeletextSubtitleDecoder& operator=(const TeletextSubtitleDecoder&) = delete;

	[[nodiscard]] bool reset(int page);
	[[nodiscard]] std::vector<SubtitleCue> decode(
		std::span<const std::byte> payload,
		std::int64_t presentationTimestampMicroseconds);
	void clear();

private:
	class Impl;
	std::unique_ptr<Impl> _impl;
};
