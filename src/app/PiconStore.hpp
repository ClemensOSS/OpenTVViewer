#pragma once

#include "Channel.hpp"

#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVector>

#include <optional>

struct PiconFolderInspection
{
	QHash<QString, QString> files;
	int ignoredFileCount {};
	QString error;
};

class PiconStore final
{
public:
	explicit PiconStore(QString directoryPath);

	[[nodiscard]] QString directoryPath() const;
	[[nodiscard]] int installedFileCount() const;
	[[nodiscard]] static QString serviceReferenceFileName(
		const ChannelEntry& entry);
	[[nodiscard]] static QStringList candidateFileNames(
		const ChannelEntry& entry);
	[[nodiscard]] PiconFolderInspection inspectFolder(
		const QString& directoryPath) const;
	[[nodiscard]] QHash<QString, QString> matchingFiles(
		const QVector<ChannelEntry>& entries,
		const QHash<QString, QString>& files) const;
	[[nodiscard]] QHash<QString, QString> matchingInstalledFiles(
		const QVector<ChannelEntry>& entries) const;
	[[nodiscard]] QHash<QString, QUrl> resolve(
		const QVector<ChannelEntry>& entries,
		const std::optional<QHash<QString, QString>>& replacement = {},
		const QHash<QString, QString>& stagedAssignments = {}) const;
	[[nodiscard]] bool apply(
		const QHash<QString, QString>& files,
		QString& error,
		bool removeOtherFiles = false,
		const QSet<QString>& retainedFileNames = {}) const;
	[[nodiscard]] bool applyChannelChanges(
		const QVector<ChannelEntry>& entries,
		std::optional<QHash<QString, QString>> replacement,
		const QHash<QString, QString>& assignments,
		QString& error) const;

private:
	[[nodiscard]] QHash<QString, QString> availableFiles() const;

	QString _directoryPath;
};
