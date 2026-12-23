#pragma once

#include "Channel.hpp"

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>

#include "opentv/dvb/SatelliteCable.hpp"

#include <thread>

struct ChannelScanTransponder
{
	QString label;
	QString satelliteName;
	opentv::SatelliteRouting routing;
	int satellitePosition {};
	unsigned int frequencyKhz {};
	unsigned int symbolRate {};
	int polarization {};
	int fec {};
	int system {};
	int modulation {};
};

struct ChannelScanRequest
{
	QString frontendPath;
	QVector<ChannelScanTransponder> transponders;
};

class ChannelScanner final : public QObject
{
	Q_OBJECT

public:
	explicit ChannelScanner(QObject *parent = nullptr);
	~ChannelScanner() override;

	[[nodiscard]] bool start(ChannelScanRequest request);
	void cancel();

signals:
	void transponderStarted(
		int index,
		QString satelliteName,
		QString label);
	void signalUpdated(QVariantMap signal);
	// The services found so far, newest first.
	void progressUpdated(int progress, QVector<ChannelEntry> channels);
	void finished(QVector<ChannelEntry> channels, bool cancelled);

private:
	void run(ChannelScanRequest request, std::stop_token stopToken);
	void stopAndJoin();

	std::jthread _thread;
};
