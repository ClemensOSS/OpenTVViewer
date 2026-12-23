#include "PidTableModel.hpp"

#include "opentv/core/TsInspector.hpp"

#include <QStringList>

#include <algorithm>

namespace
{
	[[nodiscard]] bool isSupportedSortColumn(const QString& column)
	{
		static const QStringList columns {
			QStringLiteral("pid"),
			QStringLiteral("packets"),
			QStringLiteral("bitrateKbps"),
			QStringLiteral("sharePercent"),
			QStringLiteral("payloadBytes"),
			QStringLiteral("continuityErrors")
		};
		return columns.contains(column);
	}

	[[nodiscard]] double sortValue(
		const PidTableRow& row,
		const QString& column)
	{
		if (column == QStringLiteral("packets"))
		{
			return static_cast<double>(row.packets);
		}
		if (column == QStringLiteral("bitrateKbps"))
		{
			return static_cast<double>(row.bitrateKbps);
		}
		if (column == QStringLiteral("sharePercent"))
		{
			return row.sharePercent;
		}
		if (column == QStringLiteral("payloadBytes"))
		{
			return static_cast<double>(row.payloadBytes);
		}
		if (column == QStringLiteral("continuityErrors"))
		{
			return static_cast<double>(row.continuityErrors);
		}
		return static_cast<double>(row.pid);
	}
}

PidTableModel::PidTableModel(QObject *parent)
	: QAbstractListModel(parent)
{
}

int PidTableModel::rowCount(const QModelIndex& parent) const
{
	return parent.isValid() ? 0 : _rows.size();
}

QVariant PidTableModel::data(const QModelIndex& index, int role) const
{
	if (!index.isValid() || index.row() < 0 || index.row() >= _rows.size())
	{
		return {};
	}

	const auto& row = _rows[index.row()];
	switch (role)
	{
	case PidRole:
		return row.pid;
	case PacketsRole:
		return QVariant::fromValue(row.packets);
	case BitrateKbpsRole:
		return QVariant::fromValue(row.bitrateKbps);
	case SharePercentRole:
		return row.sharePercent;
	case ShareLabelRole:
		return row.shareLabel;
	case PayloadBytesRole:
		return QVariant::fromValue(row.payloadBytes);
	case ContinuityErrorsRole:
		return QVariant::fromValue(row.continuityErrors);
	default:
		return {};
	}
}

QHash<int, QByteArray> PidTableModel::roleNames() const
{
	return {
		{PidRole, QByteArrayLiteral("pid")},
		{PacketsRole, QByteArrayLiteral("packets")},
		{BitrateKbpsRole, QByteArrayLiteral("bitrateKbps")},
		{SharePercentRole, QByteArrayLiteral("sharePercent")},
		{ShareLabelRole, QByteArrayLiteral("shareLabel")},
		{PayloadBytesRole, QByteArrayLiteral("payloadBytes")},
		{ContinuityErrorsRole, QByteArrayLiteral("continuityErrors")}
	};
}

int PidTableModel::rowForPid(int pid) const
{
	const auto match = std::ranges::find_if(_rows,
		[pid](const PidTableRow& row)
		{
			return row.pid == pid;
		});
	return match == _rows.end()
		? -1
		: static_cast<int>(std::distance(_rows.begin(), match));
}

QString PidTableModel::sortColumn() const
{
	return _sortColumn;
}

bool PidTableModel::sortAscending() const
{
	return _sortAscending;
}

void PidTableModel::clear()
{
	if (_rows.isEmpty())
	{
		return;
	}

	beginRemoveRows({}, 0, _rows.size() - 1);
	_rows.clear();
	endRemoveRows();
}

void PidTableModel::setRows(QVector<PidTableRow> rows)
{
	for (int index = _rows.size() - 1; index >= 0; --index)
	{
		const auto pid = _rows[index].pid;
		const auto remainsPresent = std::ranges::any_of(rows,
			[pid](const PidTableRow& row)
			{
				return row.pid == pid;
			});
		if (!remainsPresent)
		{
			beginRemoveRows({}, index, index);
			_rows.removeAt(index);
			endRemoveRows();
		}
	}

	for (int targetIndex = 0; targetIndex < rows.size(); ++targetIndex)
	{
		const auto targetPid = rows[targetIndex].pid;
		int currentIndex = targetIndex;
		while (currentIndex < _rows.size() && _rows[currentIndex].pid != targetPid)
		{
			++currentIndex;
		}

		if (currentIndex == _rows.size())
		{
			beginInsertRows({}, targetIndex, targetIndex);
			_rows.insert(targetIndex, rows[targetIndex]);
			endInsertRows();
		}
		else if (currentIndex != targetIndex)
		{
			beginMoveRows({}, currentIndex, currentIndex, {}, targetIndex);
			_rows.move(currentIndex, targetIndex);
			endMoveRows();
		}
	}

	_rows = std::move(rows);
	if (!_rows.isEmpty())
	{
		emit dataChanged(index(0, 0), index(_rows.size() - 1, 0));
	}
}

void PidTableModel::update(const opentv::TsInspectionResult& result)
{
	QVector<PidTableRow> rows;
	rows.reserve(static_cast<qsizetype>(result.pids.size()));
	for (const auto& pid : result.pids)
	{
		const auto bitrateKbps = result.durationSeconds > 0.0
			? static_cast<qulonglong>(
				static_cast<double>(pid.packetCount) * 188.0 * 8.0
					/ result.durationSeconds / 1000.0)
			: 0;
		const auto sharePercent = result.packetCount > 0
			? static_cast<double>(pid.packetCount) * 100.0
				/ static_cast<double>(result.packetCount)
			: 0.0;
		rows.push_back(PidTableRow {
			.pid = pid.pid,
			.packets = pid.packetCount,
			.bitrateKbps = bitrateKbps,
			.sharePercent = sharePercent,
			.shareLabel = QStringLiteral("%1%").arg(sharePercent, 0, 'f', 2),
			.payloadBytes = pid.payloadBytes,
			.continuityErrors = pid.continuityErrors
		});
	}

	applySort(rows);
	setRows(std::move(rows));
}

bool PidTableModel::sortByColumn(const QString& column)
{
	if (!isSupportedSortColumn(column))
	{
		return false;
	}

	if (_sortColumn == column)
	{
		_sortAscending = !_sortAscending;
	}
	else
	{
		_sortColumn = column;
		_sortAscending = true;
	}

	auto sortedRows = _rows;
	applySort(sortedRows);
	setRows(std::move(sortedRows));
	return true;
}

void PidTableModel::applySort(QVector<PidTableRow>& rows) const
{
	std::stable_sort(rows.begin(), rows.end(),
		[this](const PidTableRow& left, const PidTableRow& right)
		{
			const auto leftNumber = sortValue(left, _sortColumn);
			const auto rightNumber = sortValue(right, _sortColumn);
			if (leftNumber == rightNumber)
			{
				return left.pid < right.pid;
			}
			return _sortAscending
				? leftNumber < rightNumber
				: leftNumber > rightNumber;
		});
}
