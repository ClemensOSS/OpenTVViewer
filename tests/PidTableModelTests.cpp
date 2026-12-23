#include "PidTableModel.hpp"

#include "opentv/core/TsInspector.hpp"

#include <QPersistentModelIndex>

#include <cassert>

int main()
{
	PidTableModel model;
	int modelResetCount = 0;
	int dataChangedCount = 0;
	int rowsInsertedCount = 0;
	int rowsMovedCount = 0;

	QObject::connect(&model, &QAbstractItemModel::modelReset,
		[&modelResetCount]()
		{
			++modelResetCount;
		});
	QObject::connect(&model, &QAbstractItemModel::dataChanged,
		[&dataChangedCount]()
		{
			++dataChangedCount;
		});
	QObject::connect(&model, &QAbstractItemModel::rowsInserted,
		[&rowsInsertedCount]()
		{
			++rowsInsertedCount;
		});
	QObject::connect(&model, &QAbstractItemModel::rowsMoved,
		[&rowsMovedCount]()
		{
			++rowsMovedCount;
		});

	model.setRows({
		{.pid = 0, .packets = 10},
		{.pid = 20, .packets = 20}
	});
	assert(model.rowCount() == 2);
	assert(rowsInsertedCount == 2);
	assert(modelResetCount == 0);

	const QPersistentModelIndex patIndex {model.index(0, 0)};
	model.setRows({
		{.pid = 0, .packets = 30},
		{.pid = 20, .packets = 40}
	});
	assert(dataChangedCount == 2);
	assert(model.data(patIndex, PidTableModel::PacketsRole).toULongLong() == 30);
	assert(modelResetCount == 0);

	model.setRows({
		{.pid = 20, .packets = 40},
		{.pid = 0, .packets = 30}
	});
	assert(rowsMovedCount == 1);
	assert(patIndex.row() == 1);
	assert(model.rowForPid(0) == 1);
	assert(modelResetCount == 0);

	model.clear();
	assert(model.rowCount() == 0);
	assert(modelResetCount == 0);

	PidTableModel inspectionModel;
	assert(inspectionModel.sortColumn() == QStringLiteral("pid"));
	assert(inspectionModel.sortAscending());

	opentv::TsInspectionResult result;
	result.packetCount = 400;
	result.durationSeconds = 2.0;
	result.pids = {
		{
			.pid = 20,
			.packetCount = 100,
			.payloadBytes = 12000,
			.continuityErrors = 2
		},
		{
			.pid = 10,
			.packetCount = 300,
			.payloadBytes = 40000,
			.continuityErrors = 0
		}
	};
	inspectionModel.update(result);
	assert(inspectionModel.rowCount() == 2);
	assert(inspectionModel.data(
		inspectionModel.index(0, 0),
		PidTableModel::PidRole).toInt() == 10);
	assert(inspectionModel.data(
		inspectionModel.index(1, 0),
		PidTableModel::BitrateKbpsRole).toULongLong() == 75);
	assert(inspectionModel.data(
		inspectionModel.index(1, 0),
		PidTableModel::ShareLabelRole).toString() == QStringLiteral("25.00%"));

	const QPersistentModelIndex pidTenIndex {
		inspectionModel.index(inspectionModel.rowForPid(10), 0)
	};
	assert(inspectionModel.sortByColumn(QStringLiteral("packets")));
	assert(inspectionModel.sortColumn() == QStringLiteral("packets"));
	assert(inspectionModel.sortAscending());
	assert(pidTenIndex.row() == 1);
	assert(inspectionModel.sortByColumn(QStringLiteral("packets")));
	assert(!inspectionModel.sortAscending());
	assert(pidTenIndex.row() == 0);
	assert(!inspectionModel.sortByColumn(QStringLiteral("unsupported")));
	assert(inspectionModel.sortColumn() == QStringLiteral("packets"));
	assert(!inspectionModel.sortAscending());
}
