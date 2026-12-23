#include "TransportStreamFileWriter.hpp"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <cassert>
#include <cstddef>
#include <vector>

int main()
{
	QTemporaryDir directory;
	assert(directory.isValid());
	const auto path = QDir {directory.path()}.filePath(
		QStringLiteral("nested/folder/recording.ts"));

	std::vector<std::byte> expected;
	{
		TransportStreamFileWriter writer;
		assert(writer.open(path));
		for (int index = 0; index < 500; ++index)
		{
			std::vector<std::byte> block(188 * 7, static_cast<std::byte>(index));
			expected.insert(expected.end(), block.begin(), block.end());
			assert(writer.write(std::span<const std::byte> {block}));
		}
		assert(writer.finish());
		assert(writer.writtenBytes() == expected.size());
		assert(writer.queuedBytes() == 0);
		// Writing after finishing is rejected.
		assert(!writer.write(std::vector<std::byte>(188)));
	}
	QFile written {path};
	assert(written.open(QIODevice::ReadOnly));
	const auto contents = written.readAll();
	assert(static_cast<std::size_t>(contents.size()) == expected.size());
	assert(std::equal(expected.begin(), expected.end(),
		reinterpret_cast<const std::byte *>(contents.constData())));
	written.close();

	// An existing file is never overwritten.
	{
		TransportStreamFileWriter writer;
		assert(!writer.open(path));
		assert(writer.failed());
		assert(!writer.error().isEmpty());
	}
	assert(QFile {path}.size() == static_cast<qint64>(expected.size()));

	// A queue above its bound fails the writer instead of growing.
	{
		TransportStreamFileWriter writer {1024};
		const auto boundedPath = QDir {directory.path()}.filePath(
			QStringLiteral("bounded.ts"));
		assert(writer.open(boundedPath));
		assert(!writer.write(std::vector<std::byte>(4096)));
		assert(writer.failed());
		assert(!writer.finish());
	}

	// Discarding removes the partial file.
	{
		TransportStreamFileWriter writer;
		const auto discardedPath = QDir {directory.path()}.filePath(
			QStringLiteral("discarded.ts"));
		assert(writer.open(discardedPath));
		assert(writer.write(std::vector<std::byte>(188)));
		writer.discard();
		assert(!QFile::exists(discardedPath));
	}
	return 0;
}
