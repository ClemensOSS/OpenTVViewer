#pragma once

#include "RecordingWriter.hpp"

#include <QString>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

struct AVFormatContext;

// Remuxes a recorded transport stream into Matroska (.mkv) on its own thread
// with libavformat. Streams are copied without re-encoding; streams Matroska
// cannot store (for example teletext) are left out.
class MatroskaRecordingWriter final : public RecordingWriter
{
public:
	explicit MatroskaRecordingWriter(
		QString title = {},
		std::uint64_t maximumQueuedBytes = 256ULL * 1024ULL * 1024ULL);
	~MatroskaRecordingWriter() override;
	MatroskaRecordingWriter(const MatroskaRecordingWriter&) = delete;
	MatroskaRecordingWriter& operator=(const MatroskaRecordingWriter&) = delete;

	using RecordingWriter::write;
	[[nodiscard]] bool open(const QString& path) override;
	bool write(std::vector<std::byte> data) override;
	bool finish() override;
	void discard() override;

	[[nodiscard]] QString path() const override;
	[[nodiscard]] bool failed() const override;
	[[nodiscard]] QString error() const override;
	[[nodiscard]] std::uint64_t queuedBytes() const override;
	[[nodiscard]] std::uint64_t writtenBytes() const override;

private:
	static int readInput(void *opaque, std::uint8_t *buffer, int size);
	static int interrupt(void *opaque);
	void run();
	bool remux();
	void fail(QString error);

	const QString _title;
	const std::uint64_t _maximumQueuedBytes;
	QString _path;
	mutable std::mutex _mutex;
	std::condition_variable _available;
	std::deque<std::vector<std::byte>> _queue;
	std::vector<std::byte> _current;
	std::size_t _currentOffset {};
	QString _error;
	std::atomic<std::uint64_t> _queuedBytes {};
	std::atomic<std::uint64_t> _writtenBytes {};
	std::atomic_bool _failed {};
	std::atomic_bool _cancelled {};
	bool _finishing {};
	bool _completed {};
	std::thread _thread;
};
