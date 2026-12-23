#include "TransportStreamFileWriter.hpp"

#include <QDir>
#include <QFileInfo>

#include <utility>

TransportStreamFileWriter::TransportStreamFileWriter(
	std::uint64_t maximumQueuedBytes)
	: _maximumQueuedBytes(maximumQueuedBytes)
{
}

TransportStreamFileWriter::~TransportStreamFileWriter()
{
	finish();
}

bool TransportStreamFileWriter::open(const QString& path)
{
	if (_thread.joinable() || _file.isOpen())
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
	_file.setFileName(path);
	if (!_file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
	{
		fail(QStringLiteral("Unable to create %1: %2")
			.arg(QDir::toNativeSeparators(path), _file.errorString()));
		return false;
	}
	_thread = std::jthread {
		[this](std::stop_token stop)
		{
			run(stop);
		}
	};
	return true;
}

bool TransportStreamFileWriter::write(std::vector<std::byte> data)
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
			_available.notify_all();
			return false;
		}
		_queuedBytes += data.size();
		_queue.push_back(std::move(data));
	}
	_available.notify_all();
	return true;
}

bool TransportStreamFileWriter::finish()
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
	if (_file.isOpen())
	{
		if (!_file.flush())
		{
			fail(QStringLiteral("Unable to write %1: %2")
				.arg(QDir::toNativeSeparators(_path), _file.errorString()));
		}
		_file.close();
	}
	return !_failed;
}

void TransportStreamFileWriter::discard()
{
	if (_thread.joinable())
	{
		{
			const std::scoped_lock lock {_mutex};
			_queue.clear();
			_queuedBytes = 0;
			_finishing = true;
		}
		_thread.request_stop();
		_available.notify_all();
		_thread.join();
	}
	if (_file.isOpen())
	{
		_file.close();
		QFile::remove(_path);
	}
}

QString TransportStreamFileWriter::path() const
{
	return _path;
}

bool TransportStreamFileWriter::failed() const
{
	return _failed;
}

QString TransportStreamFileWriter::error() const
{
	const std::scoped_lock lock {_mutex};
	return _error;
}

std::uint64_t TransportStreamFileWriter::queuedBytes() const
{
	return _queuedBytes;
}

std::uint64_t TransportStreamFileWriter::writtenBytes() const
{
	return _writtenBytes;
}

void TransportStreamFileWriter::run(std::stop_token stop)
{
	while (!stop.stop_requested())
	{
		std::vector<std::byte> data;
		{
			std::unique_lock lock {_mutex};
			_available.wait(lock, stop, [this]()
				{
					return !_queue.empty() || _finishing || _failed;
				});
			if (_failed || _queue.empty())
			{
				// Finishing with an empty queue, failed or stopped.
				if (_failed || _finishing || stop.stop_requested())
				{
					return;
				}
				continue;
			}
			data = std::move(_queue.front());
			_queue.pop_front();
		}
		const auto written = _file.write(
			reinterpret_cast<const char *>(data.data()),
			static_cast<qint64>(data.size()));
		_queuedBytes -= data.size();
		if (written != static_cast<qint64>(data.size()))
		{
			fail(QStringLiteral("Unable to write %1: %2")
				.arg(QDir::toNativeSeparators(_path), _file.errorString()));
			return;
		}
		_writtenBytes += data.size();
	}
}

void TransportStreamFileWriter::fail(QString error)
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
