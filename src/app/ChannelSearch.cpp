#include "ChannelSearch.hpp"

#include "AppController.hpp"
#include "ChannelScanner.hpp"
#include "Logging.hpp"

#include <utility>

namespace
{
	// Signal quality before the tuner reports it.
	[[nodiscard]] QVariantMap unreportedSignal(const QString& text)
	{
		return {
			{"available", false},
			{"minimum", 0.0},
			{"maximum", 100.0},
			{"value", 0.0},
			{"text", text}
		};
	}
}

ChannelSearch::ChannelSearch(AppController& appController, QObject *parent)
	: QObject(parent),
	  _appController(appController),
	  _scanner(std::make_unique<ChannelScanner>()),
	  _signalQuality(unreportedSignal(tr("Not reported")))
{
	connect(_scanner.get(), &ChannelScanner::transponderStarted, this,
		[this](int index, const QString& satelliteName, const QString& label)
		{
			_progress = index;
			_signalQuality = unreportedSignal(tr("Waiting…"));
			emit progressChanged();
			emit signalQualityChanged();
			setStatus(tr("Scanning %1 — %2").arg(satelliteName, label));
		});
	connect(_scanner.get(), &ChannelScanner::signalUpdated, this,
		[this](QVariantMap signal)
		{
			_signalQuality = std::move(signal);
			emit signalQualityChanged();
		});
	connect(_scanner.get(), &ChannelScanner::progressUpdated, this,
		[this](int progress, QVector<ChannelEntry> channels)
		{
			_progress = progress;
			_channels = std::move(channels);
			emit progressChanged();
			emit resultsChanged();
		});
	connect(_scanner.get(), &ChannelScanner::finished, this,
		[this](QVector<ChannelEntry> channels, bool cancelled)
		{
			finish(std::move(channels), cancelled);
		});
}

ChannelSearch::~ChannelSearch() = default;

bool ChannelSearch::active() const
{
	return _active;
}

int ChannelSearch::progress() const
{
	return _progress;
}

int ChannelSearch::total() const
{
	return _total;
}

QVariantMap ChannelSearch::signalQuality() const
{
	return _signalQuality;
}

QString ChannelSearch::status() const
{
	return _status;
}

QVariantList ChannelSearch::results() const
{
	QVariantList results;
	results.reserve(_channels.size());
	for (const auto& channel : _channels)
	{
		results.push_back(QVariantMap {
			{QStringLiteral("name"), channel.name},
			{QStringLiteral("provider"), channel.provider},
			{QStringLiteral("channelType"), channel.type},
			{QStringLiteral("encrypted"), channel.encrypted}
		});
	}
	return results;
}

void ChannelSearch::setStatus(QString status)
{
	if (_status == status)
	{
		return;
	}
	_status = std::move(status);
	emit statusChanged();
}

bool ChannelSearch::start(
	int tunerIndex,
	int satellitePosition,
	const QVariantList& transponderIndices,
	bool clearOldChannels)
{
#ifdef OPENTV_HAS_LINUX_DVB
	if (!validateStart(tunerIndex))
	{
		return false;
	}

	if (!_appController.satelliteRouting(tunerIndex, satellitePosition))
	{
		setStatus(tr("The selected satellite is not configured for this tuner"));
		return false;
	}

	const auto availableTransponders = _appController.satelliteTransponders(satellitePosition);
	if (availableTransponders.isEmpty())
	{
		setStatus(tr("The selected satellite has no transponders"));
		return false;
	}
	QVariantList transponders;
	QSet<int> selectedIndices;
	for (const auto& indexValue : transponderIndices)
	{
		bool valid = false;
		const auto index = indexValue.toInt(&valid);
		if (!valid || index < 0 || index >= availableTransponders.size())
		{
			setStatus(tr("The selected transponder range is invalid"));
			return false;
		}
		if (!selectedIndices.contains(index))
		{
			selectedIndices.insert(index);
			auto transponder = availableTransponders[index].toMap();
			if (!_appController.transponderScanEnabled(
				tunerIndex,
				satellitePosition,
				transponder))
			{
				continue;
			}
			transponder[QStringLiteral("scanSatellitePosition")] =
				satellitePosition;
			transponder[QStringLiteral("scanSatelliteName")] =
				_appController.satelliteName(satellitePosition);
			transponders.push_back(transponder);
		}
	}
	if (transponders.isEmpty())
	{
		setStatus(tr(
			"The selected transponders are disabled by this tuner's scan inputs"));
		return false;
	}

	return begin(
		tunerIndex,
		std::move(transponders),
		tr("Starting channel search on %1…").arg(
			_appController.satelliteName(satellitePosition)),
		clearOldChannels);
#else
	Q_UNUSED(tunerIndex)
	Q_UNUSED(satellitePosition)
	Q_UNUSED(transponderIndices)
	Q_UNUSED(clearOldChannels)
	setStatus(tr("Channel search is not implemented for this platform"));
	return false;
#endif
}

bool ChannelSearch::startAllSatellites(
	int tunerIndex,
	bool clearOldChannels)
{
#ifdef OPENTV_HAS_LINUX_DVB
	if (!validateStart(tunerIndex))
	{
		return false;
	}

	QVariantList scanTransponders;
	for (const auto& satelliteValue : _appController.satellitesForTuner(tunerIndex))
	{
		const auto satellite = satelliteValue.toMap();
		const auto satellitePosition =
			satellite.value(QStringLiteral("position")).toInt();
		const auto satelliteName =
			satellite.value(QStringLiteral("name")).toString();
		for (const auto& transponderValue :
			_appController.satelliteTransponders(satellitePosition))
		{
			auto transponder = transponderValue.toMap();
			if (!_appController.transponderScanEnabled(
				tunerIndex,
				satellitePosition,
				transponder))
			{
				continue;
			}
			transponder[QStringLiteral("scanSatellitePosition")] =
				satellitePosition;
			transponder[QStringLiteral("scanSatelliteName")] = satelliteName;
			scanTransponders.push_back(transponder);
		}
	}
	if (scanTransponders.isEmpty())
	{
		setStatus(
			tr("No configured satellites have transponders"));
		return false;
	}

	return begin(
		tunerIndex,
		std::move(scanTransponders),
		tr("Starting channel search on all configured satellites…"),
		clearOldChannels);
#else
	Q_UNUSED(tunerIndex)
	Q_UNUSED(clearOldChannels)
	setStatus(tr("Channel search is not implemented for this platform"));
	return false;
#endif
}

bool ChannelSearch::validateStart(int tunerIndex)
{
	if (_active)
	{
		setStatus(tr("A channel search is already running"));
		return false;
	}
	if (_appController.channelListHasPendingChanges())
	{
		setStatus(
			tr("Apply or discard the pending channel-list changes before searching"));
		return false;
	}
	if (_appController.favouritesEditorHasPendingChanges())
	{
		setStatus(
			tr("Apply or discard the pending favourites changes before searching"));
		return false;
	}
	if (tunerIndex < 0 || tunerIndex >= _appController.adapters().size())
	{
		setStatus(tr("Select a valid tuner"));
		return false;
	}
	if (!_appController.tunerEnabled(tunerIndex))
	{
		setStatus(tr("The selected tuner is disabled"));
		return false;
	}
	return true;
}

bool ChannelSearch::begin(
	int tunerIndex,
	QVariantList scanTransponders,
	const QString& initialStatus,
	bool clearOldChannels)
{
#ifdef OPENTV_HAS_LINUX_DVB
	const auto tuner = _appController.adapters()[tunerIndex].toMap();
	ChannelScanRequest request {
		.frontendPath = tuner.value(QStringLiteral("path")).toString()
	};
	request.transponders.reserve(scanTransponders.size());
	_satellitePositions.clear();
	for (const auto& transponderValue : scanTransponders)
	{
		const auto transponder = transponderValue.toMap();
		const auto satellitePosition = transponder.value(
			QStringLiteral("scanSatellitePosition")).toInt();
		_satellitePositions.insert(satellitePosition);
		request.transponders.push_back(ChannelScanTransponder {
			.label = transponder.value(QStringLiteral("label")).toString(),
			.satelliteName = transponder.value(
				QStringLiteral("scanSatelliteName")).toString(),
			.routing = _appController.satelliteRouting(tunerIndex, satellitePosition)
				.value_or(opentv::SatelliteRouting {}),
			.satellitePosition = satellitePosition,
			.frequencyKhz = transponder.value(
				QStringLiteral("frequencyKhz")).toUInt(),
			.symbolRate = transponder.value(
				QStringLiteral("symbolRate")).toUInt(),
			.polarization = transponder.value(
				QStringLiteral("polarization")).toInt(),
			.fec = transponder.value(QStringLiteral("fec")).toInt(),
			.system = transponder.value(QStringLiteral("system")).toInt(),
			.modulation = transponder.value(
				QStringLiteral("modulation")).toInt()
		});
	}

	_channels.clear();
	_clearOldChannels = clearOldChannels;
	_progress = 0;
	_total = request.transponders.size();
	_signalQuality = unreportedSignal(tr("Waiting…"));
	_active = true;
	_pendingRequest = std::make_unique<ChannelScanRequest>(
		std::move(request));
	_pendingStatus = initialStatus;
	emit resultsChanged();
	emit progressChanged();
	emit signalQualityChanged();
	emit activeChanged();
	// Every viewer window answers once it has released its tuner; the
	// search starts after the last one.
	_pendingPlaybackStops = _appController.playbackStopReceivers();
	const auto waitsForPlayback = _pendingPlaybackStops > 0;
	if (waitsForPlayback)
	{
		setStatus(tr("Stopping playback before channel search…"));
	}
	_appController.requestPlaybackStop();
	if (!waitsForPlayback)
	{
		playbackStopped();
	}
	return true;
#else
	Q_UNUSED(tunerIndex)
	Q_UNUSED(scanTransponders)
	Q_UNUSED(initialStatus)
	Q_UNUSED(clearOldChannels)
	setStatus(tr("Channel search is not implemented for this platform"));
	return false;
#endif
}

void ChannelSearch::playbackStopped()
{
	if (!_active || _pendingRequest == nullptr)
	{
		return;
	}
	if (_pendingPlaybackStops > 0 && --_pendingPlaybackStops > 0)
	{
		return;
	}
	startPending();
}

void ChannelSearch::startPending()
{
	auto request = std::move(*_pendingRequest);
	_pendingRequest.reset();
	setStatus(std::move(_pendingStatus));
	qCInfo(dvbLog).noquote()
		<< "Starting channel scan on" << request.frontendPath
		<< "across" << request.transponders.size() << "transponders";
	if (_scanner->start(std::move(request)))
	{
		return;
	}
	_active = false;
	emit activeChanged();
	setStatus(tr("Unable to start channel search"));
}

void ChannelSearch::cancel()
{
	if (!_active)
	{
		return;
	}
	if (_pendingRequest != nullptr)
	{
		_pendingRequest.reset();
		_pendingStatus.clear();
		_active = false;
		emit activeChanged();
		setStatus(
			tr("Channel search stopped; the existing channel list was not changed"));
		return;
	}
	_scanner->cancel();
	setStatus(tr("Stopping channel search…"));
}

void ChannelSearch::finish(QVector<ChannelEntry> channels, bool cancelled)
{
	_channels = std::move(channels);
	_active = false;
	emit resultsChanged();
	emit activeChanged();
	if (cancelled)
	{
		qCInfo(dvbLog) << "Channel scan cancelled after discovering" << _channels.size() << "services";
		setStatus(tr("Channel search stopped; the existing channel list was not changed"));
		return;
	}
	if (!_appController.applyChannelScanResults(_channels, _clearOldChannels, _satellitePositions))
	{
		return;
	}
	if (_channels.isEmpty())
	{
		setStatus(_clearOldChannels
			? tr("Channel search completed; no TV or radio services were found. "
				"Channels on the scanned satellites were cleared.")
			: tr("Channel search completed; no TV or radio services were found. "
				"Existing channels were kept."));
	}
	else
	{
		setStatus(_clearOldChannels
			? tr("Found and updated %1 channel(s); old channels were cleared only "
				"on the scanned satellites").arg(_channels.size())
			: tr("Found and updated %1 channel(s); unavailable channels were kept")
				.arg(_channels.size()));
	}
	qCInfo(dvbLog) << "Channel scan completed with" << _channels.size() << "services";
}
