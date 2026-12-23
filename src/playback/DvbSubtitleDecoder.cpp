#include "DvbSubtitleDecoder.hpp"

#ifdef OPENTV_HAS_FFMPEG
#include <QPainter>

extern "C"
{
#include <libavcodec/avcodec.h>
#include <libavutil/avutil.h>
#include <libavutil/mem.h>
}

#include <algorithm>
#include <cstring>
#include <limits>
#include <vector>

class DvbSubtitleDecoder::Impl final
{
public:
	~Impl()
	{
		clear();
	}

	[[nodiscard]] bool reset(int compositionPageId, int ancillaryPageId)
	{
		clear();
		const auto *codec = avcodec_find_decoder(AV_CODEC_ID_DVB_SUBTITLE);
		if (codec == nullptr)
		{
			return false;
		}
		_context = avcodec_alloc_context3(codec);
		if (_context == nullptr)
		{
			return false;
		}
		_context->pkt_timebase = AV_TIME_BASE_Q;
		_context->extradata_size = 4;
		_context->extradata = static_cast<std::uint8_t *>(av_mallocz(
			_context->extradata_size + AV_INPUT_BUFFER_PADDING_SIZE));
		if (_context->extradata == nullptr)
		{
			clear();
			return false;
		}
		_context->extradata[0] = static_cast<std::uint8_t>(
			(compositionPageId >> 8) & 0xff);
		_context->extradata[1] = static_cast<std::uint8_t>(
			compositionPageId & 0xff);
		_context->extradata[2] = static_cast<std::uint8_t>(
			(ancillaryPageId >> 8) & 0xff);
		_context->extradata[3] = static_cast<std::uint8_t>(
			ancillaryPageId & 0xff);
		if (avcodec_open2(_context, codec, nullptr) < 0)
		{
			clear();
			return false;
		}
		return true;
	}

	[[nodiscard]] std::optional<SubtitleCue> decode(
		std::span<const std::byte> payload,
		std::int64_t presentationTimestampMicroseconds)
	{
		if (payload.size() >= 3
			&& std::to_integer<std::uint8_t>(payload[0]) == 0x20
			&& std::to_integer<std::uint8_t>(payload[2]) == 0x0f)
		{
			// tsdemux preserves the DVB data identifier and subtitle stream ID,
			// whereas libavformat removes them before invoking the decoder.
			payload = payload.subspan(2);
		}
		if (_context == nullptr || payload.empty()
			|| payload.size() > static_cast<std::size_t>(
				std::numeric_limits<int>::max()))
		{
			return std::nullopt;
		}
		std::vector<std::uint8_t> paddedPayload(
			payload.size() + AV_INPUT_BUFFER_PADDING_SIZE,
			0);
		std::memcpy(paddedPayload.data(), payload.data(), payload.size());
		AVPacket packet {};
		packet.data = paddedPayload.data();
		packet.size = static_cast<int>(payload.size());
		packet.pts = presentationTimestampMicroseconds;
		packet.dts = presentationTimestampMicroseconds;
		AVSubtitle subtitle {};
		int decoded = 0;
		const auto result = avcodec_decode_subtitle2(
			_context,
			&subtitle,
			&decoded,
			&packet);
		if (result < 0 || decoded == 0)
		{
			avsubtitle_free(&subtitle);
			return std::nullopt;
		}

		const auto canvasWidth = _context->width > 0 ? _context->width : 720;
		const auto canvasHeight = _context->height > 0 ? _context->height : 576;
		QImage canvas(
			canvasWidth,
			canvasHeight,
			QImage::Format_ARGB32_Premultiplied);
		canvas.fill(Qt::transparent);
		QPainter painter {&canvas};
		QRect contentBounds;
		std::vector<QRect> bitmapRegions;
		bitmapRegions.reserve(subtitle.num_rects);
		for (unsigned int index = 0; index < subtitle.num_rects; ++index)
		{
			const auto *rectangle = subtitle.rects[index];
			if (rectangle == nullptr
				|| rectangle->type != SUBTITLE_BITMAP
				|| rectangle->w <= 0
				|| rectangle->h <= 0
				|| rectangle->data[0] == nullptr
				|| rectangle->data[1] == nullptr)
			{
				continue;
			}
			QImage bitmap(
				rectangle->w,
				rectangle->h,
				QImage::Format_Indexed8);
			QVector<QRgb> palette;
			palette.reserve(rectangle->nb_colors);
			const auto *colors = reinterpret_cast<const std::uint32_t *>(
				rectangle->data[1]);
			for (int colorIndex = 0;
				colorIndex < rectangle->nb_colors;
				++colorIndex)
			{
				palette.push_back(colors[colorIndex]);
			}
			bitmap.setColorTable(palette);
			for (int line = 0; line < rectangle->h; ++line)
			{
				std::memcpy(
					bitmap.scanLine(line),
					rectangle->data[0]
						+ line * rectangle->linesize[0],
					static_cast<std::size_t>(rectangle->w));
			}
			const QRect rectangleBounds {
				rectangle->x,
				rectangle->y,
				rectangle->w,
				rectangle->h
			};
			painter.drawImage(rectangleBounds.topLeft(), bitmap);
			bitmapRegions.push_back(rectangleBounds);
			contentBounds = contentBounds.isNull()
				? rectangleBounds
				: contentBounds.united(rectangleBounds);
		}
		painter.end();
		SubtitleCue cue {
			.type = SubtitleCueType::Bitmap,
			.bitmap = std::move(canvas),
			.canvasSize = QSize {canvasWidth, canvasHeight},
			.contentBounds = contentBounds,
			.bitmapRegions = std::move(bitmapRegions),
			.text = {},
			.presentationTimestampMicroseconds =
				presentationTimestampMicroseconds,
			.startMilliseconds = static_cast<int>(subtitle.start_display_time),
			.durationMilliseconds = static_cast<int>(
				subtitle.end_display_time > subtitle.start_display_time
					? subtitle.end_display_time - subtitle.start_display_time
					: 0)
		};
		avsubtitle_free(&subtitle);
		if (cue.contentBounds.isEmpty())
		{
			return std::nullopt;
		}
		return cue;
	}

	void clear()
	{
		avcodec_free_context(&_context);
	}

private:
	AVCodecContext *_context {};
};

#else

class DvbSubtitleDecoder::Impl final
{
};

#endif

DvbSubtitleDecoder::DvbSubtitleDecoder()
	: _impl(std::make_unique<Impl>())
{
}

DvbSubtitleDecoder::~DvbSubtitleDecoder() = default;

bool DvbSubtitleDecoder::reset(int compositionPageId, int ancillaryPageId)
{
#ifdef OPENTV_HAS_FFMPEG
	return _impl->reset(compositionPageId, ancillaryPageId);
#else
	Q_UNUSED(compositionPageId)
	Q_UNUSED(ancillaryPageId)
	return false;
#endif
}

std::optional<SubtitleCue> DvbSubtitleDecoder::decode(
	std::span<const std::byte> payload,
	std::int64_t presentationTimestampMicroseconds)
{
#ifdef OPENTV_HAS_FFMPEG
	return _impl->decode(payload, presentationTimestampMicroseconds);
#else
	Q_UNUSED(payload)
	Q_UNUSED(presentationTimestampMicroseconds)
	return std::nullopt;
#endif
}

void DvbSubtitleDecoder::clear()
{
#ifdef OPENTV_HAS_FFMPEG
	_impl->clear();
#endif
}
