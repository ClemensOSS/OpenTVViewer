#pragma once

#include "RecordingWriter.hpp"
#include "TimeshiftBuffer.hpp"

#include <QString>

#include <cstdint>
#include <memory>
#include <variant>

// Copies a range of the timeshift cache into a file, a part at a time, so
// the playback worker is never held up by a long save. When the cache is
// about to be cleared, the save keeps the part it still needs and continues.
class TimeshiftSave final
{
public:
	struct Progress
	{
		bool finished {};
		// While running: the copied share, 0 to 1.
		double share {};
		// When finished.
		bool written {};
		QString error;
		quint64 bytes {};
	};

	// Opens the file for the range of the cache, or returns why it cannot.
	[[nodiscard]] static std::variant<std::unique_ptr<TimeshiftSave>, QString> start(
		const TimeshiftBuffer& cache,
		qint64 startMilliseconds,
		qint64 endMilliseconds,
		const QString& path);

	// Copies the next part. Draining copies the rest at once, waiting for the
	// writer. A finished save has completed or removed its file.
	[[nodiscard]] Progress advance(const TimeshiftBuffer& cache, bool drain);
	// Moves the part still to be copied out of the cache, which is about to
	// be cleared. Returns false if the cache cannot give it up (an external
	// file); the caller then drains the save first.
	bool detachFrom(TimeshiftBuffer& cache);
	// Stops and removes the file.
	void cancel();

	[[nodiscard]] QString path() const;
	[[nodiscard]] std::uint64_t bytes() const;

private:
	TimeshiftSave(std::unique_ptr<RecordingWriter> writer, std::uint64_t startOffset,
		std::uint64_t endOffset);

	static constexpr std::size_t ReadChunkBytes = 4U * 1024U * 1024U;
	static constexpr std::uint64_t TickBudgetBytes = 64ULL * 1024ULL * 1024ULL;
	static constexpr std::uint64_t MaximumQueuedBytes = 32ULL * 1024ULL * 1024ULL;

	std::unique_ptr<RecordingWriter> _writer;
	std::uint64_t _startOffset {};
	std::uint64_t _readOffset {};
	std::uint64_t _endOffset {};
	std::unique_ptr<TimeshiftBuffer> _detachedSource;
};
