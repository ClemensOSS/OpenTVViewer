#pragma once

#include <QAbstractListModel>
#include <QString>
#include <QVector>

namespace opentv
{
	struct TsInspectionResult;
}

struct PidTableRow
{
	int pid {};
	qulonglong packets {};
	qulonglong bitrateKbps {};
	double sharePercent {};
	QString shareLabel;
	qulonglong payloadBytes {};
	qulonglong continuityErrors {};
};

class PidTableModel final : public QAbstractListModel
{
public:
	enum Role
	{
		PidRole = Qt::UserRole + 1,
		PacketsRole,
		BitrateKbpsRole,
		SharePercentRole,
		ShareLabelRole,
		PayloadBytesRole,
		ContinuityErrorsRole
	};

	explicit PidTableModel(QObject *parent = nullptr);

	[[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
	[[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
	[[nodiscard]] QHash<int, QByteArray> roleNames() const override;
	[[nodiscard]] int rowForPid(int pid) const;
	[[nodiscard]] QString sortColumn() const;
	[[nodiscard]] bool sortAscending() const;

	void clear();
	void setRows(QVector<PidTableRow> rows);
	void update(const opentv::TsInspectionResult& result);
	[[nodiscard]] bool sortByColumn(const QString& column);

private:
	void applySort(QVector<PidTableRow>& rows) const;

	QVector<PidTableRow> _rows;
	QString _sortColumn {QStringLiteral("pid")};
	bool _sortAscending {true};
};
