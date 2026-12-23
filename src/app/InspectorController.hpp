#pragma once

#include <QAbstractItemModel>
#include <QObject>
#include <QString>
#include <QVariantMap>

#include <memory>

class AnalyzerTreeModel;
class AppController;
class PidTableModel;

namespace opentv
{
	class LinuxDvbSession;
	struct TsInspectionResult;
}

// The inspector's analysis: live capture of a tuned transponder, inspection
// of transport-stream files, and the PID table and analyzer tree that show
// the result. Only the inspector creates it; tuners, satellites and the
// status line come from the shared AppController.
class InspectorController final : public QObject
{
	Q_OBJECT
	Q_PROPERTY(QAbstractItemModel *pidTableModel READ pidTableModel CONSTANT)
	Q_PROPERTY(QAbstractItemModel *analyzerTreeModel READ analyzerTreeModel CONSTANT)
	Q_PROPERTY(QString analyzerTitle READ analyzerTitle NOTIFY analyzerTitleChanged)
	Q_PROPERTY(QString pidSortColumn READ pidSortColumn NOTIFY pidSortChanged)
	Q_PROPERTY(bool pidSortAscending READ pidSortAscending NOTIFY pidSortChanged)
	Q_PROPERTY(bool liveCaptureActive READ liveCaptureActive NOTIFY liveCaptureActiveChanged)
	Q_PROPERTY(bool canRestartLiveCapture READ canRestartLiveCapture NOTIFY liveCaptureSourceChanged)

public:
	explicit InspectorController(AppController& appController, QObject *parent = nullptr);
	~InspectorController() override;

	[[nodiscard]] QAbstractItemModel *pidTableModel() const;
	[[nodiscard]] QAbstractItemModel *analyzerTreeModel() const;
	[[nodiscard]] QString analyzerTitle() const;
	[[nodiscard]] QString pidSortColumn() const;
	[[nodiscard]] bool pidSortAscending() const;
	[[nodiscard]] bool liveCaptureActive() const;
	[[nodiscard]] bool canRestartLiveCapture() const;

	Q_INVOKABLE void inspectTransportStream(const QString& path);
	Q_INVOKABLE bool tuneTransponder(int tunerIndex, int transponderIndex);
	Q_INVOKABLE void stopLiveCapture();
	Q_INVOKABLE bool restartLiveCapture();
	Q_INVOKABLE void sortPidRows(const QString& column);
	Q_INVOKABLE int pidRowForPid(int pid) const;
	Q_INVOKABLE QVariantMap analyzerTreeEntryForPid(int pid) const;

signals:
	void analyzerTitleChanged();
	void pidSortChanged();
	void liveCaptureActiveChanged();
	void liveCaptureSourceChanged();

private:
	void updatePidRows(const opentv::TsInspectionResult& result);
	void setCanRestartLiveCapture(bool canRestart);

	AppController& _appController;
	PidTableModel *_pidTableModel {};
	AnalyzerTreeModel *_analyzerTreeModel {};
	std::unique_ptr<opentv::LinuxDvbSession> _dvbSession;
	QString _analyzerTitle;
	bool _liveCaptureActive {};
	bool _canRestartLiveCapture {};
	int _lastTunerIndex {-1};
	int _lastTransponderIndex {-1};
};
