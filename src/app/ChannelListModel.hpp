#pragma once

#include "Channel.hpp"
#include "AudioTrackSelection.hpp"

#include <QAbstractListModel>
#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVector>

#include <cstdint>

class ChannelListModel final : public QAbstractListModel
{
	Q_OBJECT
	Q_PROPERTY(int count READ count NOTIFY countChanged)
	Q_PROPERTY(QString filterText READ filterText WRITE setFilterText NOTIFY filterTextChanged)
	Q_PROPERTY(QStringList filterColumns READ filterColumns NOTIFY filterColumnsChanged)
	Q_PROPERTY(QString sortColumn READ sortColumn NOTIFY sortChanged)
	Q_PROPERTY(bool sortAscending READ sortAscending NOTIFY sortChanged)

public:
	enum Role
	{
		NameRole = Qt::UserRole + 1,
		ProviderRole,
		SatelliteNameRole,
		TypeRole,
		SatellitePositionRole,
		ServiceIdRole,
		PmtPidRole,
		FrequencyKhzRole,
		SymbolRateRole,
		PolarizationRole,
		FecRole,
		SystemRole,
		ModulationRole,
		EncryptedRole,
		FavouriteRole,
		IdentityRole,
		AudioSelectionRole,
		AudioOverrideRole,
		AudioOptionsRole,
		PiconRole,
		PrimaryPiconRole,
		SecondaryPiconRole,
		SourceIndexRole,
		// The channel's 0-based place in the Favourites list, or -1.
		FavouriteNumberRole,
		NameDetailRole
	};

	explicit ChannelListModel(QObject *parent = nullptr);

	[[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
	[[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
	[[nodiscard]] QHash<int, QByteArray> roleNames() const override;
	[[nodiscard]] int count() const;
	[[nodiscard]] QString filterText() const;
	[[nodiscard]] QStringList filterColumns() const;
	[[nodiscard]] QString sortColumn() const;
	[[nodiscard]] bool sortAscending() const;
	void setFilterText(const QString& filterText);
	Q_INVOKABLE void setFilterColumnEnabled(const QString& column, bool enabled);
	Q_INVOKABLE void sortByColumn(const QString& column);

	void setEntries(QVector<ChannelEntry> entries);
	[[nodiscard]] const QVector<ChannelEntry>& entries() const;
	void setFavouriteIdentities(QSet<QString> identities);
	// Sets the favourite identities too: the channels with a number.
	void setFavouriteOrder(const QStringList& favourites);
	void setAudioSelection(
		QStringList preferences,
		QHash<QString, QString> overrides);
	void setPicons(QHash<QString, QUrl> picons, bool forceRefresh = false);
	void setPiconPreviews(
		QHash<QString, QUrl> primaryPicons,
		QHash<QString, QUrl> secondaryPicons,
		bool forceRefresh = false);
	void setSortingEnabled(bool enabled);
	[[nodiscard]] QString identityForVisibleRow(int row) const;
	bool moveVisibleRow(int row, int targetRow);
	bool updateEntry(const QString& identity, ChannelEntry updatedEntry);
	bool updateStreams(const QString& identity, QVector<ChannelStream> streams);
	bool removeVisibleRow(int row);

signals:
	void countChanged();
	void filterTextChanged();
	void filterColumnsChanged();
	void sortChanged();

private:
	void rebuildVisibleRows();
	[[nodiscard]] bool matchesFilter(const ChannelEntry& entry) const;
	[[nodiscard]] int compareEntries(
		const ChannelEntry& left,
		const ChannelEntry& right) const;

	QVector<ChannelEntry> _entries;
	QVector<int> _visibleRows;
	QHash<QString, int> _nameCounts;
	QString _filterText;
	QSet<QString> _filterColumns {QStringLiteral("name")};
	QSet<QString> _favouriteIdentities;
	QHash<QString, int> _favouriteNumbers;
	QStringList _audioPreferences;
	QHash<QString, QString> _audioOverrides;
	QHash<QString, QUrl> _picons;
	QHash<QString, QUrl> _primaryPicons;
	QHash<QString, QUrl> _secondaryPicons;
	QString _sortColumn {QStringLiteral("name")};
	bool _sortAscending {true};
	bool _sortingEnabled {true};
};
