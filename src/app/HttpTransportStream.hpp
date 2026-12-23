#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>

#include <cstddef>
#include <functional>
#include <span>
#include <vector>

class QNetworkAccessManager;
class QNetworkReply;

// Reads a transport stream over HTTP, such as an Enigma2 receiver's stream
// of a service, and delivers it in whole 188-byte packets. Runs on the
// thread it lives on, which needs an event loop, like its network manager.
class HttpTransportStream final : public QObject
{
	Q_OBJECT

public:
	using Data = std::function<void(std::span<const std::byte>)>;
	// The stream ended; the error says why, empty when the server closed it.
	using Finished = std::function<void(const QString& error)>;

	static constexpr std::size_t PacketSize = 188;
	// Without data for this long, the stream counts as ended.
	static constexpr int StallTimeoutMilliseconds = 10000;

	HttpTransportStream(
		QNetworkAccessManager& network,
		QUrl url,
		Data data,
		Finished finished,
		QObject *parent = nullptr);
	~HttpTransportStream() override;

	void start();
	// No callback is called afterwards.
	void stop();

	// Splits data into whole packets, finding the packet start first and
	// again after the stream lost it. Public for tests.
	class Packetizer
	{
	public:
		void append(std::span<const std::byte> data, const Data& deliver);

	private:
		std::vector<std::byte> _pending;
		bool _synchronized {};
	};

private:
	void read();
	void finish();

	QNetworkAccessManager& _network;
	QUrl _url;
	Data _data;
	Finished _finished;
	QPointer<QNetworkReply> _reply;
	Packetizer _packetizer;
	bool _stopped {};
};
