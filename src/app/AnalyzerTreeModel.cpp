#include "AnalyzerTreeModel.hpp"

#include "opentv/core/TsInspector.hpp"

#include <QCoreApplication>
#include <QStandardItem>

#include <algorithm>

namespace
{
	[[nodiscard]] QString translated(const char *text)
	{
		return QCoreApplication::translate("AnalyzerTreeModel", text);
	}

	[[nodiscard]] QString metadataSignature(
		const opentv::TsInspectionResult& result)
	{
		QStringList parts;
		for (const auto& program : result.programs)
		{
			parts.push_back(QStringLiteral("%1:%2:%3:%4:%5")
				.arg(program.programNumber)
				.arg(program.pmtPid)
				.arg(program.pcrPid)
				.arg(QString::fromStdString(program.serviceName))
				.arg(QString::fromStdString(program.providerName)));
			for (const auto& stream : program.streams)
			{
				parts.push_back(QStringLiteral("s:%1:%2:%3:%4:%5")
					.arg(stream.pid)
					.arg(stream.streamType)
					.arg(static_cast<int>(stream.kind))
					.arg(QString::fromStdString(stream.description))
					.arg(QString::fromStdString(stream.language)));
			}
			for (const auto& access : program.ecmPids)
			{
				parts.push_back(QStringLiteral("e:%1:%2")
					.arg(access.pid)
					.arg(access.systemId));
			}
		}
		for (const auto& access : result.emmPids)
		{
			parts.push_back(QStringLiteral("m:%1:%2")
				.arg(access.pid)
				.arg(access.systemId));
		}
		return parts.join(QLatin1Char {'|'});
	}
}

AnalyzerTreeModel::AnalyzerTreeModel(QObject *parent)
	: QStandardItemModel(parent)
{
	setItemRoleNames({
		{Qt::DisplayRole, QByteArrayLiteral("display")},
		{PidRole, QByteArrayLiteral("pid")},
		{ObservedRole, QByteArrayLiteral("observed")}
	});
}

void AnalyzerTreeModel::rebuild(
	const QString& title,
	const opentv::TsInspectionResult& result)
{
	QSet<int> currentPids;
	for (const auto& pid : result.pids)
	{
		currentPids.insert(pid.pid);
	}
	const auto currentMetadataSignature = metadataSignature(result);
	if (currentPids == _pids
		&& title == _title
		&& currentMetadataSignature == _metadataSignature)
	{
		return;
	}

	_pids = currentPids;
	_title = title;
	_metadataSignature = currentMetadataSignature;
	clear();
	auto *transportStream = new QStandardItem {
		QStringLiteral("▦ %1").arg(
			title.isEmpty() ? translated("Transport stream") : title)
	};
	auto *programTables = new QStandardItem {
		QStringLiteral("▤ %1").arg(translated("Program tables"))
	};
	auto *serviceInformation = new QStandardItem {
		QStringLiteral("ℹ %1").arg(translated("Service information"))
	};
	auto *services = new QStandardItem {
		QStringLiteral("◉ %1").arg(translated("Services"))
	};
	auto *conditionalAccess = new QStandardItem {
		QStringLiteral("🔑 %1").arg(translated("Conditional access"))
	};
	auto *unclassifiedPids = new QStandardItem {
		QStringLiteral("? %1").arg(translated("Unclassified PIDs"))
	};
	QSet<int> classifiedPids;

	const auto pidLabel = [](const QString& name, int pid)
	{
		return QStringLiteral("%1 — PID %2 (0x%3)")
			.arg(name)
			.arg(pid)
			.arg(pid, 4, 16, QChar {'0'});
	};
	const auto makePidItem = [&currentPids, &pidLabel](
		const QString& name,
		int pid)
	{
		auto *item = new QStandardItem {pidLabel(name, pid)};
		item->setData(pid, PidRole);
		item->setData(currentPids.contains(pid), ObservedRole);
		return item;
	};
	const auto assignPidIfUnset = [&currentPids](QStandardItem *item, int pid)
	{
		if (currentPids.contains(pid) && !item->data(PidRole).isValid())
		{
			item->setData(pid, PidRole);
			item->setData(true, ObservedRole);
		}
	};
	const auto appendKnownPid = [
		&currentPids,
		&classifiedPids,
		&makePidItem](QStandardItem *parent, int pid, const QString& name)
	{
		if (currentPids.contains(pid))
		{
			parent->appendRow(makePidItem(QStringLiteral("▤ %1").arg(name), pid));
			if (!parent->data(PidRole).isValid())
			{
				parent->setData(pid, PidRole);
				parent->setData(true, ObservedRole);
			}
			classifiedPids.insert(pid);
		}
	};
	appendKnownPid(programTables, 0, translated("PAT"));
	appendKnownPid(programTables, 1, translated("CAT"));
	for (const auto& program : result.programs)
	{
		appendKnownPid(
			programTables,
			program.pmtPid,
			translated("PMT for service %1").arg(program.programNumber));
	}
	appendKnownPid(serviceInformation, 16, translated("NIT"));
	appendKnownPid(serviceInformation, 17, translated("SDT / BAT"));
	appendKnownPid(serviceInformation, 18, translated("EIT"));
	appendKnownPid(serviceInformation, 20, translated("TDT / TOT"));

	for (const auto& program : result.programs)
	{
		const auto serviceName = QString::fromStdString(program.serviceName);
		const auto providerName = QString::fromStdString(program.providerName);
		auto serviceTitle = serviceName.isEmpty()
			? translated("Service %1").arg(program.programNumber)
			: serviceName;
		if (!providerName.isEmpty())
		{
			serviceTitle += QStringLiteral(" — %1").arg(providerName);
		}
		const auto hasVideo = std::ranges::any_of(
			program.streams,
			[](const auto& stream)
			{
				return stream.kind == opentv::ElementaryStreamKind::Video;
			});
		const auto hasAudio = std::ranges::any_of(
			program.streams,
			[](const auto& stream)
			{
				return stream.kind == opentv::ElementaryStreamKind::Audio;
			});
		serviceTitle.prepend(hasVideo ? QStringLiteral("📺 ")
			: hasAudio ? QStringLiteral("📻 ")
			: QStringLiteral("◆ "));
		auto *service = new QStandardItem {serviceTitle};
		assignPidIfUnset(service, program.pmtPid);
		if (program.pcrPid != 0x1fff)
		{
			service->appendRow(makePidItem(
				QStringLiteral("◷ %1").arg(translated("PCR")),
				program.pcrPid));
			assignPidIfUnset(service, program.pcrPid);
			classifiedPids.insert(program.pcrPid);
		}
		for (const auto& stream : program.streams)
		{
			auto description = QString::fromStdString(stream.description);
			const auto icon = stream.kind == opentv::ElementaryStreamKind::Video
				? QStringLiteral("🎞 ")
				: stream.kind == opentv::ElementaryStreamKind::Audio
					? QStringLiteral("♪ ")
					: stream.kind == opentv::ElementaryStreamKind::Teletext
						? QStringLiteral("▤ ")
						: stream.kind == opentv::ElementaryStreamKind::Subtitle
							? QStringLiteral("CC ")
							: stream.kind == opentv::ElementaryStreamKind::Data
								? QStringLiteral("◆ ")
								: QStringLiteral("? ");
			description.prepend(icon);
			const auto language = QString::fromStdString(stream.language);
			if (!language.isEmpty())
			{
				description += QStringLiteral(" [%1]").arg(language);
			}
			if (stream.kind == opentv::ElementaryStreamKind::Subtitle)
			{
				description += QStringLiteral(" · type 0x%1 · pages %2/%3")
					.arg(stream.subtitleType, 2, 16, QLatin1Char {'0'})
					.arg(stream.compositionPageId)
					.arg(stream.ancillaryPageId);
			}
			else if (stream.kind == opentv::ElementaryStreamKind::Teletext)
			{
				description += QStringLiteral(" · type %1 · page %2%3")
					.arg(stream.teletextType)
					.arg(stream.teletextMagazine == 0
						? 8
						: stream.teletextMagazine)
					.arg(stream.teletextPage, 2, 16, QLatin1Char {'0'});
			}
			service->appendRow(makePidItem(description, stream.pid));
			assignPidIfUnset(service, stream.pid);
			classifiedPids.insert(stream.pid);
		}
		for (const auto& access : program.ecmPids)
		{
			const auto description = QStringLiteral("🔑 %1").arg(
				translated("ECM, CAID 0x%1").arg(
					access.systemId,
					4,
					16,
					QChar {'0'}));
			service->appendRow(makePidItem(description, access.pid));
			assignPidIfUnset(service, access.pid);
			classifiedPids.insert(access.pid);
		}
		if (!services->data(PidRole).isValid()
			&& service->data(PidRole).isValid())
		{
			services->setData(service->data(PidRole), PidRole);
			services->setData(service->data(ObservedRole), ObservedRole);
		}
		services->appendRow(service);
	}

	for (const auto& access : result.emmPids)
	{
		const auto description = QStringLiteral("🔑 %1").arg(
			translated("EMM, CAID 0x%1").arg(
				access.systemId,
				4,
				16,
				QChar {'0'}));
		conditionalAccess->appendRow(makePidItem(description, access.pid));
		assignPidIfUnset(conditionalAccess, access.pid);
		classifiedPids.insert(access.pid);
	}

	for (const auto& statistics : result.pids)
	{
		const auto pid = static_cast<int>(statistics.pid);
		if (!classifiedPids.contains(pid) && pid != 0x1fff)
		{
			unclassifiedPids->appendRow(makePidItem(
				QStringLiteral("? %1").arg(translated("Unknown")),
				pid));
			assignPidIfUnset(unclassifiedPids, pid);
		}
	}
	if (currentPids.contains(0x1fff))
	{
		unclassifiedPids->appendRow(makePidItem(
			QStringLiteral("∅ %1").arg(translated("Null packets")),
			0x1fff));
		assignPidIfUnset(unclassifiedPids, 0x1fff);
	}

	const auto appendCategory = [transportStream](QStandardItem *category)
	{
		if (category->hasChildren())
		{
			if (!transportStream->data(PidRole).isValid()
				&& category->data(PidRole).isValid())
			{
				transportStream->setData(category->data(PidRole), PidRole);
				transportStream->setData(
					category->data(ObservedRole),
					ObservedRole);
			}
			transportStream->appendRow(category);
		}
		else
		{
			delete category;
		}
	};
	appendCategory(programTables);
	appendCategory(serviceInformation);
	appendCategory(services);
	appendCategory(conditionalAccess);
	appendCategory(unclassifiedPids);
	appendRow(transportStream);
}

QVariantMap AnalyzerTreeModel::entryForPid(int pid) const
{
	QModelIndex bestMatch;
	int bestDepth = -1;
	const auto findMatch = [&bestMatch, &bestDepth, pid](
		const auto& self,
		QStandardItem *item,
		int depth) -> void
	{
		const auto itemPid = item->data(PidRole);
		if (itemPid.isValid() && itemPid.toInt() == pid && depth >= bestDepth)
		{
			bestMatch = item->index();
			bestDepth = depth;
		}
		for (auto row = 0; row < item->rowCount(); ++row)
		{
			self(self, item->child(row), depth + 1);
		}
	};

	auto *root = invisibleRootItem();
	for (auto row = 0; row < root->rowCount(); ++row)
	{
		findMatch(findMatch, root->child(row), 0);
	}
	if (!bestMatch.isValid())
	{
		return {{QStringLiteral("valid"), false}};
	}
	return {
		{QStringLiteral("valid"), true},
		{QStringLiteral("modelIndex"), QVariant::fromValue(bestMatch)},
		{QStringLiteral("label"), bestMatch.data(Qt::DisplayRole)}
	};
}
