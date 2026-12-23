#pragma once

#include "Channel.hpp"

#include <QObject>
#include <QSet>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include <memory>

class AppController;
class ChannelScanner;
struct ChannelScanRequest;

// A channel search on one tuner: picks the transponders, waits until every
// viewer window has released its tuner, runs the scanner and reports its
// progress. The found services are merged into the channel list by the
// AppController, which exposes this object to QML as channelSearch.
class ChannelSearch final : public QObject
{
	Q_OBJECT
	Q_PROPERTY(bool active READ active NOTIFY activeChanged)
	Q_PROPERTY(int progress READ progress NOTIFY progressChanged)
	Q_PROPERTY(int total READ total NOTIFY progressChanged)
	Q_PROPERTY(QVariantMap signalQuality READ signalQuality NOTIFY signalQualityChanged)
	Q_PROPERTY(QString status READ status NOTIFY statusChanged)
	// {name, provider, channelType, encrypted} for each found service.
	Q_PROPERTY(QVariantList results READ results NOTIFY resultsChanged)

public:
	explicit ChannelSearch(AppController& appController, QObject *parent = nullptr);
	~ChannelSearch() override;

	[[nodiscard]] bool active() const;
	[[nodiscard]] int progress() const;
	[[nodiscard]] int total() const;
	[[nodiscard]] QVariantMap signalQuality() const;
	[[nodiscard]] QString status() const;
	[[nodiscard]] QVariantList results() const;

	// Searches the given transponders (indexes into the satellite's list).
	Q_INVOKABLE bool start(
		int tunerIndex,
		int satellitePosition,
		const QVariantList& transponderIndices,
		bool clearOldChannels);
	// Searches every satellite configured for the tuner.
	Q_INVOKABLE bool startAllSatellites(int tunerIndex, bool clearOldChannels);
	Q_INVOKABLE void cancel();

	// A viewer window has stopped playback for the pending search.
	void playbackStopped();
	void setStatus(QString status);

signals:
	void activeChanged();
	void progressChanged();
	void signalQualityChanged();
	void statusChanged();
	void resultsChanged();

private:
	[[nodiscard]] bool validateStart(int tunerIndex);
	bool begin(
		int tunerIndex,
		QVariantList scanTransponders,
		const QString& initialStatus,
		bool clearOldChannels);
	void startPending();
	void finish(QVector<ChannelEntry> channels, bool cancelled);

	AppController& _appController;
	std::unique_ptr<ChannelScanner> _scanner;
	std::unique_ptr<ChannelScanRequest> _pendingRequest;
	QString _pendingStatus;
	// Viewer windows that have not yet stopped for the pending search.
	int _pendingPlaybackStops {};
	QVector<ChannelEntry> _channels;
	QVariantMap _signalQuality;
	QString _status;
	QSet<int> _satellitePositions;
	int _progress {};
	int _total {};
	bool _active {};
	bool _clearOldChannels {};
};
