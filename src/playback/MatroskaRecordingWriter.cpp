#include "MatroskaRecordingWriter.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLoggingCategory>

#include <algorithm>
#include <cstring>
#include <utility>

extern "C"
{
#include <libavformat/avformat.h>
#include <libavutil/dict.h>
#include <libavutil/mathematics.h>
}

// Recording messages share the playback controller's category.
Q_LOGGING_CATEGORY(matroskaRecordingLog, "opentv.playback.controller", QtWarningMsg)

namespace
{
	[[nodiscard]] QString ffmpegError(int code)
	{
		char message[AV_ERROR_MAX_STRING_SIZE] {};
		av_strerror(code, message, sizeof(message));
		return QString::fromUtf8(message);
	}
}

MatroskaRecordingWriter::MatroskaRecordingWriter(
	QString title,
	std::uint64_t maximumQueuedBytes)
	: _title(std::move(title)),
	  _maximumQueuedBytes(maximumQueuedBytes)
{
}

MatroskaRecordingWriter::~MatroskaRecordingWriter()
{
	finish();
}

bool MatroskaRecordingWriter::open(const QString& path)
{
	if (_thread.joinable())
	{
		return false;
	}
	_path = path;
	const auto directory = QFileInfo {path}.absoluteDir();
	if (!directory.exists() && !directory.mkpath(QStringLiteral(".")))
	{
		fail(QStringLiteral("Unable to create the folder %1")
			.arg(QDir::toNativeSeparators(directory.path())));
		return false;
	}
	// Reserve the name now; the muxer opens the file once the streams are known.
	QFile file {path};
	if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
	{
		fail(QStringLiteral("Unable to create %1: %2")
			.arg(QDir::toNativeSeparators(path), file.errorString()));
		return false;
	}
	file.close();
	_thread = std::thread {[this]() { run(); }};
	return true;
}

bool MatroskaRecordingWriter::write(std::vector<std::byte> data)
{
	if (_failed || !_thread.joinable())
	{
		return false;
	}
	if (data.empty())
	{
		return true;
	}
	{
		const std::scoped_lock lock {_mutex};
		if (_finishing)
		{
			return false;
		}
		if (_queuedBytes + data.size() > _maximumQueuedBytes)
		{
			_error = QStringLiteral(
				"The storage is too slow; more than %1 MiB are waiting to be written")
				.arg(_maximumQueuedBytes / (1024ULL * 1024ULL));
			_failed = true;
			_cancelled = true;
			_available.notify_all();
			return false;
		}
		_queuedBytes += data.size();
		_queue.push_back(std::move(data));
	}
	_available.notify_all();
	return true;
}

bool MatroskaRecordingWriter::finish()
{
	if (_thread.joinable())
	{
		{
			const std::scoped_lock lock {_mutex};
			_finishing = true;
		}
		_available.notify_all();
		_thread.join();
	}
	return !_failed;
}

void MatroskaRecordingWriter::discard()
{
	if (_thread.joinable())
	{
		{
			const std::scoped_lock lock {_mutex};
			_queue.clear();
			_queuedBytes = 0;
			_finishing = true;
		}
		_cancelled = true;
		_available.notify_all();
		_thread.join();
	}
	if (!_path.isEmpty())
	{
		QFile::remove(_path);
	}
}

QString MatroskaRecordingWriter::path() const
{
	return _path;
}

bool MatroskaRecordingWriter::failed() const
{
	return _failed;
}

QString MatroskaRecordingWriter::error() const
{
	const std::scoped_lock lock {_mutex};
	return _error;
}

std::uint64_t MatroskaRecordingWriter::queuedBytes() const
{
	return _queuedBytes;
}

std::uint64_t MatroskaRecordingWriter::writtenBytes() const
{
	return _writtenBytes;
}

int MatroskaRecordingWriter::readInput(void *opaque, std::uint8_t *buffer, int size)
{
	auto& writer = *static_cast<MatroskaRecordingWriter *>(opaque);
	std::unique_lock lock {writer._mutex};
	writer._available.wait(lock, [&writer]()
		{
			return writer._cancelled
				|| writer._currentOffset < writer._current.size()
				|| !writer._queue.empty()
				|| writer._finishing;
		});
	if (writer._cancelled)
	{
		return AVERROR_EXIT;
	}
	auto copied = 0;
	while (copied < size)
	{
		if (writer._currentOffset >= writer._current.size())
		{
			if (writer._queue.empty())
			{
				break;
			}
			writer._current = std::move(writer._queue.front());
			writer._queue.pop_front();
			writer._currentOffset = 0;
		}
		const auto count = std::min<std::size_t>(
			static_cast<std::size_t>(size - copied),
			writer._current.size() - writer._currentOffset);
		std::memcpy(buffer + copied, writer._current.data() + writer._currentOffset, count);
		writer._currentOffset += count;
		writer._queuedBytes -= count;
		copied += static_cast<int>(count);
	}
	return copied > 0 ? copied : AVERROR_EOF;
}

int MatroskaRecordingWriter::interrupt(void *opaque)
{
	return static_cast<MatroskaRecordingWriter *>(opaque)->_cancelled ? 1 : 0;
}

void MatroskaRecordingWriter::run()
{
	if (!remux() && !_cancelled)
	{
		fail(error().isEmpty()
			? QStringLiteral("Unable to write the Matroska recording")
			: error());
	}
}

bool MatroskaRecordingWriter::remux()
{
	constexpr int IoBufferSize = 64 * 1024;
	auto *input = avformat_alloc_context();
	auto *ioBuffer = static_cast<unsigned char *>(av_malloc(IoBufferSize));
	auto *ioContext = ioBuffer != nullptr
		? avio_alloc_context(ioBuffer, IoBufferSize, 0, this, readInput, nullptr, nullptr)
		: nullptr;
	AVFormatContext *output = nullptr;
	AVPacket *packet = av_packet_alloc();
	const auto cleanup = [&]()
	{
		av_packet_free(&packet);
		if (output != nullptr)
		{
			if (output->pb != nullptr)
			{
				avio_closep(&output->pb);
			}
			avformat_free_context(output);
		}
		avformat_close_input(&input);
		if (ioContext != nullptr)
		{
			av_freep(&ioContext->buffer);
		}
		avio_context_free(&ioContext);
	};
	const auto failWith = [&](const QString& message)
	{
		fail(message);
		cleanup();
		return false;
	};
	if (input == nullptr || ioContext == nullptr || packet == nullptr)
	{
		av_free(ioBuffer);
		return failWith(QStringLiteral("Unable to allocate the Matroska remuxer"));
	}
	input->pb = ioContext;
	input->flags |= AVFMT_FLAG_CUSTOM_IO;
	input->interrupt_callback = {.callback = interrupt, .opaque = this};
	AVDictionary *options = nullptr;
	av_dict_set(&options, "probesize", "5000000", 0);
	av_dict_set(&options, "analyzeduration", "5000000", 0);
	auto result = avformat_open_input(
		&input, nullptr, av_find_input_format("mpegts"), &options);
	av_dict_free(&options);
	if (result < 0)
	{
		input = nullptr;
		return _cancelled ? (cleanup(), false)
			: failWith(QStringLiteral("Unable to read the recorded stream: %1")
				.arg(ffmpegError(result)));
	}
	result = avformat_find_stream_info(input, nullptr);
	if (result < 0)
	{
		return failWith(QStringLiteral("Unable to identify the recorded streams: %1")
			.arg(ffmpegError(result)));
	}
	const auto encodedPath = _path.toUtf8();
	result = avformat_alloc_output_context2(&output, nullptr, "matroska", encodedPath.constData());
	if (result < 0 || output == nullptr)
	{
		return failWith(QStringLiteral("Matroska output is unavailable: %1")
			.arg(ffmpegError(result)));
	}
	std::vector<int> mapping(input->nb_streams, -1);
	for (unsigned int index = 0; index < input->nb_streams; ++index)
	{
		const auto *stream = input->streams[index];
		const auto *parameters = stream->codecpar;
		const auto type = parameters->codec_type;
		const auto usable =
			(type == AVMEDIA_TYPE_VIDEO && parameters->width > 0)
			|| (type == AVMEDIA_TYPE_AUDIO && parameters->sample_rate > 0)
			|| type == AVMEDIA_TYPE_SUBTITLE;
		if (!usable || parameters->codec_id == AV_CODEC_ID_NONE
			|| avformat_query_codec(output->oformat, parameters->codec_id,
				FF_COMPLIANCE_NORMAL) != 1)
		{
			continue;
		}
		auto *copy = avformat_new_stream(output, nullptr);
		if (copy == nullptr || avcodec_parameters_copy(copy->codecpar, parameters) < 0)
		{
			return failWith(QStringLiteral("Unable to add a Matroska stream"));
		}
		copy->codecpar->codec_tag = 0;
		copy->time_base = stream->time_base;
		copy->disposition = stream->disposition;
		if (const auto *language = av_dict_get(stream->metadata, "language", nullptr, 0))
		{
			av_dict_set(&copy->metadata, "language", language->value, 0);
		}
		mapping[index] = copy->index;
	}
	if (output->nb_streams == 0)
	{
		return failWith(QStringLiteral("The recorded stream has no streams Matroska can store"));
	}
	if (!_title.isEmpty())
	{
		av_dict_set(&output->metadata, "title", _title.toUtf8().constData(), 0);
	}
	result = avio_open(&output->pb, encodedPath.constData(), AVIO_FLAG_WRITE);
	if (result < 0)
	{
		return failWith(QStringLiteral("Unable to open %1: %2")
			.arg(QDir::toNativeSeparators(_path), ffmpegError(result)));
	}
	result = avformat_write_header(output, nullptr);
	if (result < 0)
	{
		return failWith(QStringLiteral("Unable to start the Matroska file: %1")
			.arg(ffmpegError(result)));
	}
	// Timestamps start at the first packet; earlier packets of other
	// streams and timestamps running backwards are dropped, because
	// Matroska requires monotonic timestamps per stream. When the source
	// clock jumps (a broadcaster reset), the following packets are shifted
	// to continue after the last written timestamp, so the recording keeps
	// growing instead of dropping everything after the jump.
	constexpr std::int64_t BackwardJumpUs = 3'000'000;
	constexpr std::int64_t ForwardJumpUs = 10'000'000;
	constexpr std::int64_t JumpGapUs = 40'000;
	std::int64_t originUs = AV_NOPTS_VALUE;
	std::int64_t shiftUs = 0;
	std::int64_t lastWrittenUs = AV_NOPTS_VALUE;
	std::vector<std::int64_t> lastDts(output->nb_streams, AV_NOPTS_VALUE);
	while ((result = av_read_frame(input, packet)) >= 0)
	{
		const auto target = packet->stream_index < static_cast<int>(mapping.size())
			? mapping[packet->stream_index] : -1;
		if (target < 0 || (packet->pts == AV_NOPTS_VALUE && packet->dts == AV_NOPTS_VALUE))
		{
			av_packet_unref(packet);
			continue;
		}
		const auto inputBase = input->streams[packet->stream_index]->time_base;
		const auto reference = packet->dts != AV_NOPTS_VALUE ? packet->dts : packet->pts;
		if (originUs == AV_NOPTS_VALUE)
		{
			originUs = av_rescale_q(reference, inputBase, AV_TIME_BASE_Q);
		}
		auto packetUs = av_rescale_q(reference, inputBase, AV_TIME_BASE_Q) - originUs + shiftUs;
		if (lastWrittenUs != AV_NOPTS_VALUE
			&& (packetUs < lastWrittenUs - BackwardJumpUs
				|| packetUs > lastWrittenUs + ForwardJumpUs))
		{
			const auto adjustment = lastWrittenUs + JumpGapUs - packetUs;
			qCInfo(matroskaRecordingLog).noquote()
				<< "Source timestamps jumped by" << -adjustment / 1000
				<< "ms; continuing the recording timeline";
			shiftUs += adjustment;
			packetUs += adjustment;
		}
		const auto origin = av_rescale_q(originUs - shiftUs, AV_TIME_BASE_Q, inputBase);
		if (packet->pts != AV_NOPTS_VALUE)
		{
			packet->pts -= origin;
		}
		if (packet->dts != AV_NOPTS_VALUE)
		{
			packet->dts -= origin;
		}
		auto *outputStream = output->streams[target];
		av_packet_rescale_ts(packet, inputBase, outputStream->time_base);
		const auto dts = packet->dts != AV_NOPTS_VALUE ? packet->dts : packet->pts;
		if (dts < 0 || (lastDts[target] != AV_NOPTS_VALUE && dts <= lastDts[target]))
		{
			av_packet_unref(packet);
			continue;
		}
		lastDts[target] = dts;
		lastWrittenUs = std::max(lastWrittenUs, packetUs);
		packet->stream_index = target;
		packet->pos = -1;
		result = av_interleaved_write_frame(output, packet);
		av_packet_unref(packet);
		if (result < 0)
		{
			return failWith(QStringLiteral("Unable to write %1: %2")
				.arg(QDir::toNativeSeparators(_path), ffmpegError(result)));
		}
		_writtenBytes = static_cast<std::uint64_t>(std::max<std::int64_t>(0, avio_tell(output->pb)));
	}
	if (_cancelled)
	{
		cleanup();
		return false;
	}
	result = av_write_trailer(output);
	if (result < 0)
	{
		return failWith(QStringLiteral("Unable to complete %1: %2")
			.arg(QDir::toNativeSeparators(_path), ffmpegError(result)));
	}
	_writtenBytes = static_cast<std::uint64_t>(std::max<std::int64_t>(0, avio_tell(output->pb)));
	cleanup();
	return true;
}

void MatroskaRecordingWriter::fail(QString error)
{
	{
		const std::scoped_lock lock {_mutex};
		if (_error.isEmpty())
		{
			_error = std::move(error);
		}
		_queue.clear();
		_queuedBytes = 0;
	}
	_failed = true;
	_available.notify_all();
}
