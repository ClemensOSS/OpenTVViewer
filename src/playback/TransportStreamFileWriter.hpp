#pragma once

#include "RecordingWriter.hpp"

#include <QFile>
#include <QString>

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <span>
#include <thread>
#include <vector>

// Writes transport-stream data unchanged to a .ts file on its own thread,
// so slow storage never blocks the playback worker.
class TransportStreamFileWriter final : public RecordingWriter
{
public:
	explicit TransportStreamFileWriter(
		std::uint64_t maximumQueuedBytes = 256ULL * 1024ULL * 1024ULL);
	~TransportStreamFileWriter();
	TransportStreamFileWriter(const TransportStreamFileWriter&) = delete;
	TransportStreamFileWriter& operator=(const TransportStreamFileWriter&) = delete;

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
	void run(std::stop_token stop);
	void fail(QString error);

	const std::uint64_t _maximumQueuedBytes;
	QString _path;
	mutable std::mutex _mutex;
	std::condition_variable_any _available;
	std::deque<std::vector<std::byte>> _queue;
	QString _error;
	std::atomic<std::uint64_t> _queuedBytes {};
	std::atomic<std::uint64_t> _writtenBytes {};
	std::atomic_bool _failed {};
	bool _finishing {};
	QFile _file;
	std::jthread _thread;
};
