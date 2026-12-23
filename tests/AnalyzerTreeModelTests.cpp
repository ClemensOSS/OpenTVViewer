#include "AnalyzerTreeModel.hpp"

#include "opentv/core/TsInspector.hpp"

#include <QPersistentModelIndex>

#include <cassert>

int main()
{
	AnalyzerTreeModel model;
	opentv::TsInspectionResult result {
		.pids = {
			{.pid = 0},
			{.pid = 100},
			{.pid = 101},
			{.pid = 102},
			{.pid = 0x1fff}
		},
		.programs = {
			{
				.programNumber = 1,
				.pmtPid = 100,
				.pcrPid = 101,
				.serviceName = "Demo TV",
				.providerName = "Demo Provider",
				.streams = {
					{
						.pid = 102,
						.streamType = 0x04,
						.kind = opentv::ElementaryStreamKind::Audio,
						.description = "MPEG audio",
						.language = "eng"
					}
				}
			}
		}
	};
	model.rebuild(QStringLiteral("Test transponder"), result);
	assert(model.rowCount() == 1);
	assert(model.index(0, 0).data().toString().contains(
		QStringLiteral("Test transponder")));
	const auto audioEntry = model.entryForPid(102);
	assert(audioEntry.value(QStringLiteral("valid")).toBool());
	assert(audioEntry.value(QStringLiteral("label")).toString().contains(
		QStringLiteral("MPEG audio")));
	assert(!model.entryForPid(999).value(QStringLiteral("valid")).toBool());

	const QPersistentModelIndex rootIndex {model.index(0, 0)};
	model.rebuild(QStringLiteral("Test transponder"), result);
	assert(rootIndex.isValid());
	assert(rootIndex == model.index(0, 0));

	result.programs.front().serviceName = "Updated TV";
	model.rebuild(QStringLiteral("Test transponder"), result);
	assert(!rootIndex.isValid());
	assert(model.entryForPid(102).value(QStringLiteral("valid")).toBool());
	return 0;
}
