#pragma once

#include "SubtitleCue.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>

class DvbSubtitleDecoder final
{
public:
	DvbSubtitleDecoder();
	~DvbSubtitleDecoder();
	DvbSubtitleDecoder(const DvbSubtitleDecoder&) = delete;
	DvbSubtitleDecoder& operator=(const DvbSubtitleDecoder&) = delete;

	[[nodiscard]] bool reset(int compositionPageId, int ancillaryPageId);
	[[nodiscard]] std::optional<SubtitleCue> decode(
		std::span<const std::byte> payload,
		std::int64_t presentationTimestampMicroseconds);
	void clear();

private:
	class Impl;
	std::unique_ptr<Impl> _impl;
};
