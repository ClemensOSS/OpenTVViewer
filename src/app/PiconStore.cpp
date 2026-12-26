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

	[[nodiscard]] QStringList serviceNameCandidates(QString name)
	{
		static const QRegularExpression nonAsciiLettersOrDigits {
			QStringLiteral("[^a-z0-9]")
		};
		static const QRegularExpression qualitySuffix {
			QStringLiteral("(?:fhd|uhd|hd|sd|4k)$")
		};
		name = name.trimmed().normalized(QString::NormalizationForm_C).toCaseFolded();
		auto compact = name;
		compact.replace(QLatin1Char {'&'}, QStringLiteral("and"));
		compact.replace(QLatin1Char {'+'}, QStringLiteral("plus"));
		compact.replace(QLatin1Char {'*'}, QStringLiteral("star"));
		compact.remove(nonAsciiLettersOrDigits);
		QStringList candidates {name, compact};
		candidates.append(name.remove(qualitySuffix).trimmed());
		candidates.append(compact.remove(qualitySuffix));
		candidates.removeAll(QString {});
		candidates.removeDuplicates();
		return candidates;
	}

	class PiconIndex
	{
	public:
		explicit PiconIndex(const QHash<QString, QString>& files)
		{
			for (auto file = files.cbegin(); file != files.cend(); ++file)
			{
				const auto& name = file.key();
				if (!isServiceReferenceFileName(name))
				{
					_serviceNames.insert(QFileInfo(name).completeBaseName()
						.normalized(QString::NormalizationForm_C).toCaseFolded(), name);
					continue;
				}
				_references.insert(name.toCaseFolded(), name);
				const auto normalized = normalizedServiceReferenceFileName(name).toCaseFolded();
				if (!normalized.isEmpty() && !_references.contains(normalized))
				{
					_references.insert(normalized, name);
				}
				const auto key = movedServiceKey(name);
				if (!key.isEmpty())
				{
					if (_movedServices.contains(key))
					{
						_movedServices.insert(key, {});
					}
					else
					{
						_movedServices.insert(key, name);
					}
				}
			}
		}

		[[nodiscard]] QString match(const ChannelEntry& entry) const
		{
			for (const auto& candidate : PiconStore::candidateFileNames(entry))
			{
				const auto name = _references.value(candidate.toCaseFolded());
				if (!name.isEmpty())
				{
					return name;
				}
			}
			const auto moved = _movedServices.value(movedServiceKey(entry));
			if (!moved.isEmpty())
			{
				return moved;
			}
			if (!_serviceNames.isEmpty())
			{
				for (const auto& candidate : serviceNameCandidates(entry.name))
				{
					const auto name = _serviceNames.value(candidate);
					if (!name.isEmpty())
					{
						return name;
					}
				}
			}
			return {};
		}

	private:
		QHash<QString, QString> _references;
		QHash<QString, QString> _movedServices;
		QHash<QString, QString> _serviceNames;
	};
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
		if (file.suffix().compare(QStringLiteral("png"), Qt::CaseInsensitive) != 0
			|| file.completeBaseName().trimmed().isEmpty())
		{
			++result.ignoredFileCount;
			continue;
		}
		const auto canonicalName = (isServiceReferenceFileName(file.fileName())
			? file.completeBaseName().toUpper()
			: file.completeBaseName().toLower())
			+ QStringLiteral(".png");
		result.files.insert(canonicalName, file.absoluteFilePath());
	}
	return result;
}

QHash<QString, QString> PiconStore::matchingFiles(
	const QVector<ChannelEntry>& entries,
	const QHash<QString, QString>& files) const
{
	const PiconIndex index(files);
	QHash<QString, QString> matching;
	for (const auto& entry : entries)
	{
		const auto matchingFileName = index.match(entry);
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
	return matchingFiles(entries, inspectFolder(_directoryPath).files);
}

QHash<QString, QUrl> PiconStore::resolve(
	const QVector<ChannelEntry>& entries,
	const std::optional<QHash<QString, QString>>& replacement,
	const QHash<QString, QString>& stagedAssignments) const
{
	const auto files = replacement ? *replacement : inspectFolder(_directoryPath).files;
	const PiconIndex index(files);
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
		const auto fileName = index.match(entry);
		if (!fileName.isEmpty())
		{
			resolved.insert(identity, QUrl::fromLocalFile(files.value(fileName)));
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
