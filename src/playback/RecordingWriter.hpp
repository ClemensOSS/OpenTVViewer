#pragma once

#include <QString>

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// Writes a recorded transport stream to a file on a worker thread. Data is
// queued up to a bound; a writer whose queue overflows or whose output fails
// stops accepting data and reports the error.
class RecordingWriter
{
public:
	virtual ~RecordingWriter() = default;

	// Creates missing directories and the file; an existing file is not
	// overwritten.
	[[nodiscard]] virtual bool open(const QString& path) = 0;
	// Queues transport-stream data. Returns false once the writer has failed.
	virtual bool write(std::span<const std::byte> data)
	{
		return write(std::vector<std::byte> {data.begin(), data.end()});
	}
	virtual bool write(std::vector<std::byte> data) = 0;
	// Writes everything queued, completes the file and stops the thread.
	// Returns false if the file could not be completed.
	virtual bool finish() = 0;
	// Stops without writing queued data and removes the file.
	virtual void discard() = 0;

	[[nodiscard]] virtual QString path() const = 0;
	[[nodiscard]] virtual bool failed() const = 0;
	[[nodiscard]] virtual QString error() const = 0;
	[[nodiscard]] virtual std::uint64_t queuedBytes() const = 0;
	[[nodiscard]] virtual std::uint64_t writtenBytes() const = 0;
};
