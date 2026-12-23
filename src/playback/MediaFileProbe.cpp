#include "MediaFileProbe.hpp"

#include <QFile>

extern "C"
{
#include <libavformat/avformat.h>
#include <libavutil/dict.h>
}

bool isTransportStreamFile(const QString& path)
{
	QFile file {path};
	if (!file.open(QIODevice::ReadOnly))
	{
		return false;
	}
	constexpr qint64 PacketSize = 188;
	constexpr int CheckedPackets = 8;
	const auto data = file.read(PacketSize * CheckedPackets);
	if (data.size() < PacketSize * 2)
	{
		return false;
	}
	for (qint64 offset = 0; offset < data.size(); offset += PacketSize)
	{
		if (static_cast<unsigned char>(data[offset]) != 0x47)
		{
			return false;
		}
	}
	return true;
}

MediaFileInformation probeMediaFile(const QString& path)
{
	MediaFileInformation information;
	information.transportStream = isTransportStreamFile(path);
	AVFormatContext *context = nullptr;
	const auto encodedPath = path.toUtf8();
	auto result = avformat_open_input(&context, encodedPath.constData(), nullptr, nullptr);
	if (result < 0)
	{
		char message[AV_ERROR_MAX_STRING_SIZE] {};
		av_strerror(result, message, sizeof(message));
		information.error = QString::fromUtf8(message);
		return information;
	}
	result = avformat_find_stream_info(context, nullptr);
	if (result < 0)
	{
		char message[AV_ERROR_MAX_STRING_SIZE] {};
		av_strerror(result, message, sizeof(message));
		information.error = QString::fromUtf8(message);
		avformat_close_input(&context);
		return information;
	}
	if (context->duration != AV_NOPTS_VALUE && context->duration > 0)
	{
		information.durationMilliseconds = context->duration / (AV_TIME_BASE / 1000);
	}
	if (const auto *title = av_dict_get(context->metadata, "title", nullptr, 0))
	{
		information.title = QString::fromUtf8(title->value).trimmed();
	}
	auto ordinal = 0;
	for (unsigned int index = 0; index < context->nb_streams; ++index)
	{
		const auto *stream = context->streams[index];
		const auto *parameters = stream->codecpar;
		if (parameters->codec_type == AVMEDIA_TYPE_VIDEO
			&& (stream->disposition & AV_DISPOSITION_ATTACHED_PIC) == 0)
		{
			information.hasVideo = true;
		}
		else if (parameters->codec_type == AVMEDIA_TYPE_AUDIO)
		{
			MediaFileAudioStream audio {
				.ordinal = ordinal++,
				.codec = QString::fromUtf8(avcodec_get_name(parameters->codec_id)),
				.channels = parameters->ch_layout.nb_channels
			};
			if (const auto *language = av_dict_get(stream->metadata, "language", nullptr, 0))
			{
				audio.language = QString::fromUtf8(language->value);
			}
			if (const auto *title = av_dict_get(stream->metadata, "title", nullptr, 0))
			{
				audio.title = QString::fromUtf8(title->value);
			}
			information.audioStreams.push_back(audio);
		}
	}
	avformat_close_input(&context);
	information.valid = information.hasVideo || !information.audioStreams.isEmpty();
	if (!information.valid)
	{
		information.error = QStringLiteral("The file contains no audio or video");
	}
	return information;
}
