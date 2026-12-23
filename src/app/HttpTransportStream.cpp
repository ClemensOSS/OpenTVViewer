#include "HttpTransportStream.hpp"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>

#include <utility>

namespace
{
	constexpr auto SyncByte = std::byte {0x47};
	// Packets that must start with the sync byte before the stream counts as
	// found.
	constexpr std::size_t SyncPackets = 3;
}

void HttpTransportStream::Packetizer::append(std::span<const std::byte> data, const Data& deliver)
{
	_pending.insert(_pending.end(), data.begin(), data.end());
	std::size_t offset = 0;
	const auto packetStartsAt = [this](std::size_t position)
	{
		return _pending[position] == SyncByte;
	};
	while (true)
	{
		if (!_synchronized)
		{
			// The first offset at which SyncPackets packets in a row start.
			while (offset + PacketSize * SyncPackets <= _pending.size())
			{
				auto found = true;
				for (std::size_t packet = 0; packet < SyncPackets && found; ++packet)
				{
					found = packetStartsAt(offset + packet * PacketSize);
				}
				if (found)
				{
					_synchronized = true;
					break;
				}
				++offset;
			}
			if (!_synchronized)
			{
				break;
			}
		}
		// Whole packets as long as each starts with the sync byte.
		auto end = offset;
		while (end + PacketSize <= _pending.size() && packetStartsAt(end))
		{
			end += PacketSize;
		}
		if (end > offset && deliver)
		{
			deliver(std::span {_pending}.subspan(offset, end - offset));
		}
		offset = end;
		if (offset + PacketSize <= _pending.size())
		{
			// A packet without the sync byte: find the start again.
			_synchronized = false;
			continue;
		}
		break;
	}
	_pending.erase(_pending.begin(), _pending.begin() + static_cast<std::ptrdiff_t>(offset));
}

HttpTransportStream::HttpTransportStream(
	QNetworkAccessManager& network,
	QUrl url,
	Data data,
	Finished finished,
	QObject *parent)
	: QObject(parent),
	  _network(network),
	  _url(std::move(url)),
	  _data(std::move(data)),
	  _finished(std::move(finished))
{
}

HttpTransportStream::~HttpTransportStream()
{
	stop();
}

void HttpTransportStream::start()
{
	if (_reply != nullptr || _stopped)
	{
		return;
	}
	QNetworkRequest request {_url};
	request.setTransferTimeout(StallTimeoutMilliseconds);
	request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
	request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("OpenTVViewer"));
	_reply = _network.get(request);
	connect(_reply, &QNetworkReply::readyRead, this, &HttpTransportStream::read);
	connect(_reply, &QNetworkReply::finished, this, &HttpTransportStream::finish);
}

void HttpTransportStream::stop()
{
	_stopped = true;
	if (_reply != nullptr)
	{
		auto *reply = _reply.data();
		_reply.clear();
		reply->disconnect(this);
		reply->abort();
		reply->deleteLater();
	}
}

void HttpTransportStream::read()
{
	if (_reply == nullptr)
	{
		return;
	}
	const auto status = _reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
	if (status.isValid() && status.toInt() != 200)
	{
		// The body of an error page is no stream; finish reports it.
		_reply->readAll();
		return;
	}
	const auto bytes = _reply->readAll();
	_packetizer.append(
		std::as_bytes(std::span {bytes.constData(), static_cast<std::size_t>(bytes.size())}),
		_data);
}

void HttpTransportStream::finish()
{
	if (_reply == nullptr)
	{
		return;
	}
	auto *reply = _reply.data();
	_reply.clear();
	const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
	QString error;
	if (reply->error() == QNetworkReply::OperationCanceledError)
	{
		// Only the transfer timeout cancels a reply that was not stopped.
		error = tr("No data within %1 s").arg(StallTimeoutMilliseconds / 1000);
	}
	else if (reply->error() != QNetworkReply::NoError)
	{
		error = reply->errorString();
	}
	else if (status.isValid() && status.toInt() != 200)
	{
		error = QStringLiteral("HTTP %1 %2")
			.arg(status.toInt())
			.arg(reply->attribute(QNetworkRequest::HttpReasonPhraseAttribute).toString());
	}
	reply->deleteLater();
	_stopped = true;
	if (_finished)
	{
		_finished(error);
	}
}
