#include "InspectorController.hpp"

#include "AnalyzerTreeModel.hpp"
#include "AppController.hpp"
#include "Logging.hpp"
#include "PidTableModel.hpp"

#include "opentv/core/TsInspector.hpp"
#ifdef OPENTV_HAS_LINUX_DVB
#include "opentv/dvb/LinuxDvbTuner.hpp"
#endif

#include <QFile>
#include <QFileInfo>
#include <QUrl>

#include <span>

InspectorController::InspectorController(AppController& appController, QObject *parent)
	: QObject(parent),
	  _appController(appController),
	  _pidTableModel(new PidTableModel(this)),
	  _analyzerTreeModel(new AnalyzerTreeModel(this))
#ifdef OPENTV_HAS_LINUX_DVB
	  , _dvbSession(std::make_unique<opentv::LinuxDvbSession>())
#endif
{
	// A channel search needs the tuner.
	connect(&_appController, &AppController::liveCaptureStopRequested,
		this, &InspectorController::stopLiveCapture);
}

InspectorController::~InspectorController()
{
#ifdef OPENTV_HAS_LINUX_DVB
	_dvbSession->stop();
#endif
}

QAbstractItemModel *InspectorController::pidTableModel() const
{
	return _pidTableModel;
}

QAbstractItemModel *InspectorController::analyzerTreeModel() const
{
	return _analyzerTreeModel;
}

QString InspectorController::analyzerTitle() const
{
	return _analyzerTitle;
}

QString InspectorController::pidSortColumn() const
{
	return _pidTableModel->sortColumn();
}

bool InspectorController::pidSortAscending() const
{
	return _pidTableModel->sortAscending();
}

bool InspectorController::liveCaptureActive() const
{
	return _liveCaptureActive;
}

bool InspectorController::canRestartLiveCapture() const
{
	return _canRestartLiveCapture;
}

void InspectorController::setCanRestartLiveCapture(bool canRestart)
{
	if (_canRestartLiveCapture != canRestart)
	{
		_canRestartLiveCapture = canRestart;
		emit liveCaptureSourceChanged();
	}
}

void InspectorController::inspectTransportStream(const QString& path)
{
	const QUrl url {path.trimmed()};
	const auto localPath = url.isLocalFile() ? url.toLocalFile() : path.trimmed();
	QFile file(localPath);
	if (!file.open(QIODevice::ReadOnly))
	{
		qCWarning(inspectionLog).noquote()
			<< "Unable to open transport stream" << localPath << ':'
			<< file.errorString();
		_appController.reportStatus(tr("Unable to open %1: %2").arg(path, file.errorString()));
		return;
	}

	const auto data = file.readAll();
	const auto bytes = std::span {
		reinterpret_cast<const std::byte *>(data.constData()),
		static_cast<std::size_t>(data.size())
	};
	const opentv::TsInspector inspector;
	const auto result = inspector.inspect(bytes);
	qCInfo(inspectionLog).noquote()
		<< "Inspected" << localPath << ':' << result.packetCount
		<< "packets," << result.invalidPacketCount << "invalid,"
		<< result.pids.size() << "PIDs and" << result.programs.size()
		<< "services";
	setCanRestartLiveCapture(false);
	_appController.setLastTransportStreamPath(localPath);

	_analyzerTitle = QFileInfo {file}.fileName();
	emit analyzerTitleChanged();
	updatePidRows(result);
	_appController.reportStatus(tr("%1: %2 packets, %3 invalid, %4 PIDs")
		.arg(QFileInfo {file}.fileName())
		.arg(result.packetCount)
		.arg(result.invalidPacketCount)
		.arg(result.pids.size()));
}

bool InspectorController::tuneTransponder(int tunerIndex, int transponderIndex)
{
#ifdef OPENTV_HAS_LINUX_DVB
	if (tunerIndex < 0 || tunerIndex >= _appController.adapters().size()
		|| transponderIndex < 0 || transponderIndex >= _appController.transponders().size())
	{
		_appController.reportStatus(tr("Select a valid tuner and transponder"));
		return false;
	}
	if (!_appController.tunerEnabled(tunerIndex))
	{
		_appController.reportStatus(tr("The selected tuner is disabled"));
		return false;
	}

	stopLiveCapture();
	_pidTableModel->clear();
	_analyzerTreeModel->rebuild(_analyzerTitle, {});
	const auto tuner = _appController.adapters()[tunerIndex].toMap();
	const auto transponder = _appController.transponders()[transponderIndex].toMap();
	const auto routing = _appController.satelliteRouting(
		tunerIndex, _appController.selectedSatellitePosition());
	if (!routing)
	{
		_appController.reportStatus(tr("Configure this satellite for the selected tuner before tuning"));
		return false;
	}
	const opentv::SatelliteTuneRequest request {
		.frontendPath = tuner.value(QStringLiteral("path")).toString().toStdString(),
		.frequencyKhz = transponder.value(QStringLiteral("frequencyKhz")).toUInt(),
		.symbolRate = transponder.value(QStringLiteral("symbolRate")).toUInt(),
		.polarization = transponder.value(QStringLiteral("polarization")).toInt(),
		.fec = transponder.value(QStringLiteral("fec")).toInt(),
		.system = transponder.value(QStringLiteral("system")).toInt(),
		.modulation = transponder.value(QStringLiteral("modulation")).toInt(),
		.routing = *routing
	};
	const auto routingDescription = QString::fromStdString(opentv::describeRouting(*routing));
	qCInfo(dvbLog).noquote()
		<< "Tuning" << tuner.value(QStringLiteral("path")).toString()
		<< "to" << request.frequencyKhz << "kHz at" << request.symbolRate
		<< "symbols/s through" << routingDescription;
	_appController.reportStatus(tr("Tuning %1 through %2…").arg(
		transponder.value(QStringLiteral("label")).toString(), routingDescription));
	const auto result = _dvbSession->start(
		request,
		[this](opentv::TsInspectionResult inspectionResult)
		{
			QMetaObject::invokeMethod(this, [this, inspectionResult = std::move(inspectionResult)]()
			{
				updatePidRows(inspectionResult);
			}, Qt::QueuedConnection);
		},
		[this](std::string message)
		{
			QMetaObject::invokeMethod(this, [this, message = std::move(message)]()
			{
				_appController.reportStatus(QString::fromStdString(message));
				if (_liveCaptureActive && !_dvbSession->isActive())
				{
					_liveCaptureActive = false;
					emit liveCaptureActiveChanged();
				}
			}, Qt::QueuedConnection);
		});
	_appController.reportStatus(QString::fromStdString(result.message));
	if (!_dvbSession->isActive())
	{
		qCWarning(dvbLog).noquote()
			<< "Tuning failed:" << QString::fromStdString(result.message);
		return false;
	}
	qCInfo(dvbLog).noquote()
		<< "Live transport-stream capture started:"
		<< QString::fromStdString(result.message);

	_pidTableModel->clear();
	_liveCaptureActive = true;
	emit liveCaptureActiveChanged();
	_lastTunerIndex = tunerIndex;
	_lastTransponderIndex = transponderIndex;
	setCanRestartLiveCapture(true);

	QString satelliteName;
	for (const auto& satelliteValue : _appController.satellites())
	{
		const auto satellite = satelliteValue.toMap();
		if (satellite.value(QStringLiteral("position")).toInt() == _appController.selectedSatellitePosition())
		{
			satelliteName = satellite.value(QStringLiteral("name")).toString();
			break;
		}
	}
	_analyzerTitle = QStringLiteral("%1 — %2").arg(
		satelliteName,
		transponder.value(QStringLiteral("label")).toString());
	emit analyzerTitleChanged();
	_analyzerTreeModel->rebuild(_analyzerTitle, {});
	return true;
#else
	Q_UNUSED(tunerIndex)
	Q_UNUSED(transponderIndex)
	_appController.reportStatus(tr("Satellite tuning is not implemented for this platform"));
	return false;
#endif
}

void InspectorController::stopLiveCapture()
{
#ifdef OPENTV_HAS_LINUX_DVB
	_dvbSession->stop();
#endif
	if (_liveCaptureActive)
	{
		qCInfo(dvbLog) << "Stopping live transport-stream capture";
		_liveCaptureActive = false;
		emit liveCaptureActiveChanged();
		_appController.reportStatus(tr("Live TS analysis stopped"));
	}
}

bool InspectorController::restartLiveCapture()
{
	if (!_canRestartLiveCapture)
	{
		_appController.reportStatus(tr("No live transponder is available to restart"));
		return false;
	}
	return tuneTransponder(_lastTunerIndex, _lastTransponderIndex);
}

void InspectorController::sortPidRows(const QString& column)
{
	if (!_pidTableModel->sortByColumn(column))
	{
		return;
	}
	emit pidSortChanged();
}

void InspectorController::updatePidRows(const opentv::TsInspectionResult& result)
{
	_pidTableModel->update(result);
	_analyzerTreeModel->rebuild(_analyzerTitle, result);
}

int InspectorController::pidRowForPid(int pid) const
{
	return _pidTableModel->rowForPid(pid);
}

QVariantMap InspectorController::analyzerTreeEntryForPid(int pid) const
{
	return _analyzerTreeModel->entryForPid(pid);
}
