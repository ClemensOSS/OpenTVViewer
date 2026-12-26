#include "PiconStore.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QUuid>

#include <utility>

namespace
{
	[[nodiscard]] QString hexadecimal(quint64 value)
	{
		return QString::number(value, 16).toUpper();
	}

	[[nodiscard]] QString serviceReferenceFileName(
		const ChannelEntry& entry,
		int serviceType,
		std::uint32_t dvbNamespace)
	{
		return QStringLiteral("1_0_%1_%2_%3_%4_%5_0_0_0.png")
			.arg(hexadecimal(static_cast<unsigned int>(serviceType)))
			.arg(hexadecimal(static_cast<unsigned int>(entry.serviceId)))
			.arg(hexadecimal(static_cast<unsigned int>(
				entry.transportStreamId)))
			.arg(hexadecimal(static_cast<unsigned int>(
				entry.originalNetworkId)))
			.arg(hexadecimal(dvbNamespace));
	}

	[[nodiscard]] bool isServiceReferenceFileName(const QString& fileName)
	{
		static const QRegularExpression pattern {
			QStringLiteral(
				"^[0-9A-F]+(?:_[0-9A-F]+){9}\\.png$"),
			QRegularExpression::CaseInsensitiveOption
		};
		return pattern.match(fileName).hasMatch();
	}

	[[nodiscard]] bool writePng(
		const QString& sourcePath,
		const QString& destinationPath,
		QString& error)
	{
		QImageReader reader(sourcePath);
		reader.setAutoTransform(true);
		if (!reader.canRead())
		{
			error = reader.errorString();
			return false;
		}
		if (reader.format().compare("png", Qt::CaseInsensitive) == 0)
		{
			QFile source(sourcePath);
			QSaveFile destination(destinationPath);
			if (!source.open(QIODevice::ReadOnly)
				|| !destination.open(QIODevice::WriteOnly))
			{
				error = source.isOpen()
					? destination.errorString()
					: source.errorString();
				return false;
			}
			while (!source.atEnd())
			{
				const auto block = source.read(1024 * 1024);
				if (block.isEmpty() && source.error() != QFile::NoError)
				{
					error = source.errorString();
					return false;
				}
				if (destination.write(block) != block.size())
				{
					error = destination.errorString();
					return false;
				}
			}
			if (!destination.commit())
			{
				error = destination.errorString();
				return false;
			}
			return true;
		}
		const auto image = reader.read();
		if (image.isNull())
		{
			error = reader.errorString();
			return false;
		}

		QSaveFile destination(destinationPath);
		if (!destination.open(QIODevice::WriteOnly)
			|| !image.save(&destination, "PNG")
			|| !destination.commit())
		{
			error = destination.errorString();
			return false;
		}
		return true;
	}

	[[nodiscard]] QString movedServiceKey(const QString& fileName)
	{
		const auto fields = QFileInfo(fileName).completeBaseName().split(
			QLatin1Char {'_'});
		if (fields.size() != 10)
		{
			return {};
		}
		bool serviceIdValid = false;
		bool namespaceValid = false;
		const auto serviceId = fields[3].toUInt(&serviceIdValid, 16);
		const auto dvbNamespace = fields[6].toUInt(&namespaceValid, 16);
		if (!serviceIdValid || !namespaceValid)
		{
			return {};
		}
		return QStringLiteral("%1:%2")
			.arg(serviceId)
			.arg(dvbNamespace & 0xffff0000U);
	}

	[[nodiscard]] QString normalizedServiceReferenceFileName(
		const QString& fileName)
	{
		auto fields = QFileInfo(fileName).completeBaseName().split(
			QLatin1Char {'_'});
		if (fields.size() != 10)
		{
			return {};
		}
		for (auto& field : fields)
		{
			bool valid = false;
			const auto value = field.toULongLong(&valid, 16);
			if (!valid)
			{
				return {};
			}
			field = hexadecimal(value);
		}
		return fields.join(QLatin1Char {'_'}) + QStringLiteral(".png");
	}

	[[nodiscard]] QString movedServiceKey(const ChannelEntry& entry)
	{
		return QStringLiteral("%1:%2")
			.arg(entry.serviceId)
			.arg(entry.dvbNamespace & 0xffff0000U);
	}
}

PiconStore::PiconStore(QString directoryPath)
	: _directoryPath(QDir::cleanPath(std::move(directoryPath)))
{
}

QString PiconStore::directoryPath() const
{
	return _directoryPath;
}

int PiconStore::installedFileCount() const
{
	return QDir(_directoryPath).entryList(
		{QStringLiteral("*.png")},
		QDir::Files | QDir::Readable | QDir::NoDotAndDotDot).size();
}

QString PiconStore::serviceReferenceFileName(const ChannelEntry& entry)
{
	return ::serviceReferenceFileName(
		entry,
		entry.serviceType,
		entry.dvbNamespace);
}

QStringList PiconStore::candidateFileNames(const ChannelEntry& entry)
{
	QStringList candidates {serviceReferenceFileName(entry)};
	const auto normalizedNamespace = entry.dvbNamespace & 0xffff0000U;
	if (normalizedNamespace != entry.dvbNamespace)
	{
		candidates.push_back(::serviceReferenceFileName(
			entry,
			entry.serviceType,
			normalizedNamespace));
	}
	if (entry.serviceType != 1)
	{
		candidates.push_back(::serviceReferenceFileName(
			entry,
			1,
			normalizedNamespace));
	}
	return candidates;
}

PiconFolderInspection PiconStore::inspectFolder(
	const QString& directoryPath) const
{
	QDir directory(directoryPath);
	if (!directory.exists())
	{
		return {.error = QStringLiteral("Folder does not exist")};
	}

	PiconFolderInspection result;
	const auto files = directory.entryInfoList(
		QDir::Files | QDir::Readable | QDir::NoDotAndDotDot,
		QDir::Name);
	for (const auto& file : files)
	{
		if (!isServiceReferenceFileName(file.fileName()))
		{
			++result.ignoredFileCount;
			continue;
		}
		const auto canonicalName = file.completeBaseName().toUpper()
			+ QStringLiteral(".png");
		result.files.insert(canonicalName, file.absoluteFilePath());
	}
	return result;
}

QHash<QString, QString> PiconStore::matchingFiles(
	const QVector<ChannelEntry>& entries,
	const QHash<QString, QString>& files) const
{
	QHash<QString, QString> fileNamesByAlias;
	QHash<QString, QString> uniqueMovedServiceFileNames;
	for (auto iterator = files.cbegin(); iterator != files.cend(); ++iterator)
	{
		fileNamesByAlias.insert(iterator.key().toCaseFolded(), iterator.key());
		const auto normalizedName = normalizedServiceReferenceFileName(
			iterator.key());
		if (!normalizedName.isEmpty())
		{
			fileNamesByAlias.insert(
				normalizedName.toCaseFolded(),
				iterator.key());
		}
		const auto movedKey = movedServiceKey(iterator.key());
		if (movedKey.isEmpty())
		{
			continue;
		}
		if (!uniqueMovedServiceFileNames.contains(movedKey))
		{
			uniqueMovedServiceFileNames.insert(movedKey, iterator.key());
		}
		else if (uniqueMovedServiceFileNames.value(movedKey) != iterator.key())
		{
			uniqueMovedServiceFileNames.insert(movedKey, {});
		}
	}

	QHash<QString, QString> matching;
	for (const auto& entry : entries)
	{
		QString matchingFileName;
		for (const auto& candidate : candidateFileNames(entry))
		{
			matchingFileName = fileNamesByAlias.value(candidate.toCaseFolded());
			if (!matchingFileName.isEmpty())
			{
				break;
			}
		}
		if (matchingFileName.isEmpty())
		{
			matchingFileName = uniqueMovedServiceFileNames.value(
				movedServiceKey(entry));
		}
		if (!matchingFileName.isEmpty())
		{
			matching.insert(matchingFileName, files.value(matchingFileName));
		}
	}
	return matching;
}

QHash<QString, QString> PiconStore::matchingInstalledFiles(
	const QVector<ChannelEntry>& entries) const
{
	QHash<QString, QString> installedFiles;
	const QDir directory(_directoryPath);
	for (const auto& file : directory.entryInfoList(
		QDir::Files | QDir::Readable | QDir::NoDotAndDotDot,
		QDir::Name))
	{
		if (file.suffix().compare(
			QStringLiteral("png"),
			Qt::CaseInsensitive) == 0)
		{
			installedFiles.insert(file.fileName(), file.absoluteFilePath());
		}
	}
	return matchingFiles(entries, installedFiles);
}

QHash<QString, QString> PiconStore::availableFiles() const
{
	QHash<QString, QString> filesByNormalizedName;
	const QDir directory(_directoryPath);
	for (const auto& file : directory.entryInfoList(
		QDir::Files | QDir::Readable | QDir::NoDotAndDotDot,
		QDir::Name))
	{
		if (file.suffix().compare(
			QStringLiteral("png"),
			Qt::CaseInsensitive) == 0)
		{
			filesByNormalizedName.insert(
				file.fileName().toCaseFolded(),
				file.absoluteFilePath());
			const auto normalizedName = normalizedServiceReferenceFileName(
				file.fileName());
			if (!normalizedName.isEmpty())
			{
				filesByNormalizedName.insert(
					normalizedName.toCaseFolded(),
					file.absoluteFilePath());
			}
		}
	}
	return filesByNormalizedName;
}

QHash<QString, QUrl> PiconStore::resolve(
	const QVector<ChannelEntry>& entries,
	const std::optional<QHash<QString, QString>>& replacement,
	const QHash<QString, QString>& stagedAssignments) const
{
	const auto stagedImports = replacement.value_or(QHash<QString, QString> {});
	auto filesByNormalizedName = !replacement
		? availableFiles()
		: QHash<QString, QString> {};
	for (auto iterator = stagedImports.cbegin();
		iterator != stagedImports.cend();
		++iterator)
	{
		filesByNormalizedName.insert(
			iterator.key().toCaseFolded(),
			iterator.value());
		const auto normalizedName = normalizedServiceReferenceFileName(
			iterator.key());
		if (!normalizedName.isEmpty())
		{
			filesByNormalizedName.insert(
				normalizedName.toCaseFolded(),
				iterator.value());
		}
	}
	QHash<QString, QString> uniqueMovedServiceFiles;
	for (auto iterator = filesByNormalizedName.cbegin();
		iterator != filesByNormalizedName.cend();
		++iterator)
	{
		const auto key = movedServiceKey(iterator.key());
		if (key.isEmpty())
		{
			continue;
		}
		if (!uniqueMovedServiceFiles.contains(key))
		{
			uniqueMovedServiceFiles.insert(key, iterator.value());
		}
		else if (uniqueMovedServiceFiles.value(key) != iterator.value())
		{
			uniqueMovedServiceFiles.insert(key, {});
		}
	}

	QHash<QString, QUrl> resolved;
	for (const auto& entry : entries)
	{
		const auto identity = channelIdentity(entry);
		const auto assignment = stagedAssignments.constFind(identity);
		if (assignment != stagedAssignments.cend()
			&& QFileInfo::exists(assignment.value()))
		{
			resolved.insert(identity, QUrl::fromLocalFile(assignment.value()));
			continue;
		}
		for (const auto& candidate : candidateFileNames(entry))
		{
			const auto path = filesByNormalizedName.constFind(
				candidate.toCaseFolded());
			if (path != filesByNormalizedName.cend())
			{
				resolved.insert(identity, QUrl::fromLocalFile(path.value()));
				break;
			}
		}
		if (!resolved.contains(identity))
		{
			const auto path = uniqueMovedServiceFiles.value(
				movedServiceKey(entry));
			if (!path.isEmpty())
			{
				resolved.insert(identity, QUrl::fromLocalFile(path));
			}
		}
	}
	return resolved;
}

bool PiconStore::applyChannelChanges(
	const QVector<ChannelEntry>& entries,
	std::optional<QHash<QString, QString>> replacement,
	const QHash<QString, QString>& assignments,
	QString& error) const
{
	auto files = std::move(replacement).value_or(QHash<QString, QString> {});
	for (const auto& entry : entries)
	{
		const auto assignment = assignments.constFind(
			channelIdentity(entry));
		if (assignment == assignments.cend())
		{
			continue;
		}
		const auto fileName =
			PiconStore::serviceReferenceFileName(entry);
		for (auto iterator = files.begin();
			iterator != files.end();)
		{
			if (iterator.key().compare(
				fileName,
				Qt::CaseInsensitive) == 0)
			{
				iterator = files.erase(iterator);
			}
			else
			{
				++iterator;
			}
		}
		files.insert(fileName, assignment.value());
	}
	QSet<QString> retainedFileNames;
	for (auto iterator = files.cbegin();
		iterator != files.cend();
		++iterator)
	{
		retainedFileNames.insert(iterator.key());
	}
	return apply(files, error, replacement.has_value(), retainedFileNames);
}

bool PiconStore::apply(
	const QHash<QString, QString>& files,
	QString& error,
	bool removeOtherFiles,
	const QSet<QString>& retainedFileNames) const
{
	if (files.isEmpty() && !removeOtherFiles)
	{
		return true;
	}

	const QFileInfo directoryInfo(_directoryPath);
	QDir parentDirectory(directoryInfo.absolutePath());
	if (!parentDirectory.mkpath(QStringLiteral(".")))
	{
		error = QStringLiteral("Unable to create the picon data directory");
		return false;
	}

	QTemporaryDir stagingDirectory(
		parentDirectory.filePath(QStringLiteral(".picons-staging-XXXXXX")));
	if (!stagingDirectory.isValid())
	{
		error = stagingDirectory.errorString();
		return false;
	}

	QDir existingDirectory(_directoryPath);
	QSet<QString> normalizedRetainedFileNames;
	for (const auto& fileName : retainedFileNames)
	{
		normalizedRetainedFileNames.insert(fileName.toCaseFolded());
	}
	QHash<QString, QString> stagedNamesByNormalizedName;
	for (const auto& existingFile : existingDirectory.entryInfoList(
		QDir::Files | QDir::Readable | QDir::NoDotAndDotDot,
		QDir::Name))
	{
		if (removeOtherFiles
			&& !normalizedRetainedFileNames.contains(
				existingFile.fileName().toCaseFolded()))
		{
			continue;
		}
		const auto stagedPath = QDir(stagingDirectory.path()).filePath(
			existingFile.fileName());
		if (!QFile::copy(existingFile.absoluteFilePath(), stagedPath))
		{
			error = QStringLiteral("Unable to stage existing picon %1").arg(
				existingFile.fileName());
			return false;
		}
		stagedNamesByNormalizedName.insert(
			existingFile.fileName().toCaseFolded(),
			existingFile.fileName());
	}

	for (auto iterator = files.cbegin(); iterator != files.cend(); ++iterator)
	{
		const auto previousName = stagedNamesByNormalizedName.value(
			iterator.key().toCaseFolded());
		if (!previousName.isEmpty())
		{
			QFile::remove(QDir(stagingDirectory.path()).filePath(previousName));
		}
		const auto destinationPath = QDir(stagingDirectory.path()).filePath(
			iterator.key());
		if (!writePng(iterator.value(), destinationPath, error))
		{
			error = QStringLiteral("Unable to import %1: %2").arg(
				QFileInfo(iterator.value()).fileName(),
				error);
			return false;
		}
		stagedNamesByNormalizedName.insert(
			iterator.key().toCaseFolded(),
			iterator.key());
	}

	const auto targetName = directoryInfo.fileName();
	const auto stagingName = QFileInfo(stagingDirectory.path()).fileName();
	const auto backupName = QStringLiteral(".%1-backup-%2")
		.arg(targetName, QUuid::createUuid().toString(QUuid::Id128));
	const auto hadExistingDirectory = existingDirectory.exists();
	if (hadExistingDirectory && !parentDirectory.rename(targetName, backupName))
	{
		error = QStringLiteral("Unable to replace the existing picon folder");
		return false;
	}
	if (!parentDirectory.rename(stagingName, targetName))
	{
		if (hadExistingDirectory)
		{
			parentDirectory.rename(backupName, targetName);
		}
		error = QStringLiteral("Unable to install the staged picon folder");
		return false;
	}
	if (hadExistingDirectory)
	{
		QDir(parentDirectory.filePath(backupName)).removeRecursively();
	}
	return true;
}
