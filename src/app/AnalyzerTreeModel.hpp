#pragma once

#include <QSet>
#include <QStandardItemModel>
#include <QString>
#include <QVariantMap>

namespace opentv
{
	struct TsInspectionResult;
}

class AnalyzerTreeModel final : public QStandardItemModel
{
public:
	enum Role
	{
		PidRole = Qt::UserRole + 1,
		ObservedRole
	};

	explicit AnalyzerTreeModel(QObject *parent = nullptr);

	void rebuild(
		const QString& title,
		const opentv::TsInspectionResult& result);
	[[nodiscard]] QVariantMap entryForPid(int pid) const;

private:
	QSet<int> _pids;
	QString _title;
	QString _metadataSignature;
};
