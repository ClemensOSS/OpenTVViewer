#include "ChannelListModel.hpp"

#include <QStringList>

#include <algorithm>

namespace
{
	[[nodiscard]] int compareText(const QString& left, const QString& right)
	{
		return QString::localeAwareCompare(left, right);
	}

	template<typename Value>
	[[nodiscard]] int compareValue(const Value& left, const Value& right)
	{
		return left < right ? -1 : left > right ? 1 : 0;
	}


}

ChannelListModel::ChannelListModel(QObject *parent)
	: QAbstractListModel(parent)
{
}

int ChannelListModel::rowCount(const QModelIndex& parent) const
{
	return parent.isValid() ? 0 : _visibleRows.size();
}

QVariant ChannelListModel::data(const QModelIndex& index, int role) const
{
	if (!index.isValid() || index.row() < 0 || index.row() >= _visibleRows.size())
	{
		return {};
	}

	const auto& entry = _entries[_visibleRows[index.row()]];
	switch (role)
	{
		case NameRole: return entry.name;
		case NameDetailRole:
		{
			if (_nameCounts.value(entry.name) < 2)
			{
				return QString {};
			}
			const auto source = isStreamChannel(entry) || entry.satellitePosition == 0
				? entry.satelliteName
				: QStringLiteral("%1°%2")
					.arg(std::abs(entry.satellitePosition) / 10.0, 0, 'f', 1)
					.arg(entry.satellitePosition < 0 ? QLatin1Char {'W'} : QLatin1Char {'E'});
			return entry.serviceId > 0
				? QStringLiteral("%1 · %2").arg(source).arg(entry.serviceId)
				: source;
		}
		case ProviderRole: return entry.provider;
		case SatelliteNameRole: return entry.satelliteName;
		case TypeRole: return entry.type;
		case SatellitePositionRole: return entry.satellitePosition;
		case ServiceIdRole: return entry.serviceId;
		case PmtPidRole: return entry.pmtPid;
		case FrequencyKhzRole: return entry.frequencyKhz;
		case SymbolRateRole: return entry.symbolRate;
		case PolarizationRole: return entry.polarization;
		case FecRole: return entry.fec;
		case SystemRole: return entry.system;
		case ModulationRole: return entry.modulation;
		case EncryptedRole: return entry.encrypted;
		case FavouriteRole: return _favouriteIdentities.contains(channelIdentity(entry));
		case IdentityRole: return channelIdentity(entry);
		case AudioSelectionRole:
		{
			const auto identity = channelIdentity(entry);
			const auto options = audioTrackOptions(
				entry.streams,
				_audioPreferences,
				_audioOverrides.value(identity));
			const auto override = _audioOverrides.value(identity);
			for (const auto& optionValue : options)
			{
				const auto option = optionValue.toMap();
				if (option.value(QStringLiteral("value")).toString() == override)
				{
					return option.value(QStringLiteral("label"));
				}
			}
			return options.front().toMap().value(QStringLiteral("label"));
		}
		case AudioOverrideRole:
			return _audioOverrides.value(channelIdentity(entry));
		case AudioOptionsRole:
			return audioTrackOptions(
				entry.streams,
				_audioPreferences,
				_audioOverrides.value(channelIdentity(entry)));
		case PiconRole: return _picons.value(channelIdentity(entry));
		case PrimaryPiconRole:
			return _primaryPicons.value(channelIdentity(entry));
		case SecondaryPiconRole:
			return _secondaryPicons.value(channelIdentity(entry));
		case SourceIndexRole: return _visibleRows[index.row()];
		case FavouriteNumberRole: return _favouriteNumbers.value(channelIdentity(entry), -1);
		default: return {};
	}
}

QHash<int, QByteArray> ChannelListModel::roleNames() const
{
	return {
		{NameRole, QByteArrayLiteral("name")},
		{NameDetailRole, QByteArrayLiteral("nameDetail")},
		{ProviderRole, QByteArrayLiteral("provider")},
		{SatelliteNameRole, QByteArrayLiteral("satelliteName")},
		{TypeRole, QByteArrayLiteral("channelType")},
		{SatellitePositionRole, QByteArrayLiteral("satellitePosition")},
		{ServiceIdRole, QByteArrayLiteral("serviceId")},
		{PmtPidRole, QByteArrayLiteral("pmtPid")},
		{FrequencyKhzRole, QByteArrayLiteral("frequencyKhz")},
		{SymbolRateRole, QByteArrayLiteral("symbolRate")},
		{PolarizationRole, QByteArrayLiteral("polarization")},
		{FecRole, QByteArrayLiteral("fec")},
		{SystemRole, QByteArrayLiteral("system")},
		{ModulationRole, QByteArrayLiteral("modulation")},
		{EncryptedRole, QByteArrayLiteral("encrypted")},
		{FavouriteRole, QByteArrayLiteral("favourite")},
		{IdentityRole, QByteArrayLiteral("channelIdentity")},
		{AudioSelectionRole, QByteArrayLiteral("audioSelection")},
		{AudioOverrideRole, QByteArrayLiteral("audioOverride")},
		{AudioOptionsRole, QByteArrayLiteral("audioOptions")},
		{PiconRole, QByteArrayLiteral("picon")},
		{PrimaryPiconRole, QByteArrayLiteral("primaryPicon")},
		{SecondaryPiconRole, QByteArrayLiteral("secondaryPicon")},
		{SourceIndexRole, QByteArrayLiteral("sourceIndex")},
		{FavouriteNumberRole, QByteArrayLiteral("favouriteNumber")}
	};
}

int ChannelListModel::count() const
{
	return _visibleRows.size();
}

QString ChannelListModel::filterText() const
{
	return _filterText;
}

QStringList ChannelListModel::filterColumns() const
{
	QStringList columns;
	columns.reserve(_filterColumns.size());
	for (const auto& column : _filterColumns)
	{
		columns.push_back(column);
	}
	columns.sort();
	return columns;
}

QString ChannelListModel::sortColumn() const
{
	return _sortColumn;
}

bool ChannelListModel::sortAscending() const
{
	return _sortAscending;
}

void ChannelListModel::setFilterText(const QString& filterText)
{
	const auto normalizedFilter = filterText.trimmed();
	if (_filterText == normalizedFilter)
	{
		return;
	}

	_filterText = normalizedFilter;
	beginResetModel();
	rebuildVisibleRows();
	endResetModel();
	emit countChanged();
	emit filterTextChanged();
}

void ChannelListModel::setFilterColumnEnabled(const QString& column, bool enabled)
{
	static const QSet<QString> supportedColumns {
		QStringLiteral("name"),
		QStringLiteral("type"),
		QStringLiteral("provider"),
		QStringLiteral("satellite"),
		QStringLiteral("frequency"),
		QStringLiteral("serviceId"),
		QStringLiteral("encrypted")
	};
	if (!supportedColumns.contains(column)
		|| _filterColumns.contains(column) == enabled)
	{
		return;
	}

	if (enabled)
	{
		_filterColumns.insert(column);
	}
	else
	{
		_filterColumns.remove(column);
	}
	beginResetModel();
	rebuildVisibleRows();
	endResetModel();
	emit countChanged();
	emit filterColumnsChanged();
}

void ChannelListModel::sortByColumn(const QString& column)
{
	static const QStringList supportedColumns {
		QStringLiteral("name"),
		QStringLiteral("type"),
		QStringLiteral("provider"),
		QStringLiteral("satellite"),
		QStringLiteral("frequency"),
		QStringLiteral("serviceId"),
		QStringLiteral("encrypted")
	};
	if (!supportedColumns.contains(column))
	{
		return;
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
	beginResetModel();
	rebuildVisibleRows();
	endResetModel();
	emit countChanged();
	emit sortChanged();
}

void ChannelListModel::setEntries(QVector<ChannelEntry> entries)
{
	if (_entries == entries)
	{
		return;
	}
	QVector<ChannelEntry> uniqueEntries;
	uniqueEntries.reserve(entries.size());
	QHash<QString, int> identityRows;
	for (auto& entry : entries)
	{
		const auto identity = channelIdentity(entry);
		const auto existingRow = identityRows.constFind(identity);
		if (existingRow == identityRows.cend())
		{
			identityRows.insert(identity, uniqueEntries.size());
			uniqueEntries.push_back(std::move(entry));
		}
		else
		{
			uniqueEntries[*existingRow] = std::move(entry);
		}
	}

	beginResetModel();
	_entries = std::move(uniqueEntries);
	rebuildVisibleRows();
	endResetModel();
	emit countChanged();
}

const QVector<ChannelEntry>& ChannelListModel::entries() const
{
	return _entries;
}

void ChannelListModel::setFavouriteIdentities(QSet<QString> identities)
{
	if (_favouriteIdentities == identities)
	{
		return;
	}
	_favouriteIdentities = std::move(identities);
	if (!_visibleRows.isEmpty())
	{
		emit dataChanged(
			index(0, 0),
			index(_visibleRows.size() - 1, 0),
			{FavouriteRole});
	}
}

void ChannelListModel::setFavouriteOrder(const QStringList& favourites)
{
	QHash<QString, int> numbers;
	numbers.reserve(favourites.size());
	for (int number = 0; number < favourites.size(); ++number)
	{
		numbers.insert(favourites[number], number);
	}
	setFavouriteIdentities({favourites.cbegin(), favourites.cend()});
	if (_favouriteNumbers == numbers)
	{
		return;
	}
	_favouriteNumbers = std::move(numbers);
	if (!_visibleRows.isEmpty())
	{
		emit dataChanged(
			index(0, 0),
			index(_visibleRows.size() - 1, 0),
			{FavouriteNumberRole});
	}
}

void ChannelListModel::setAudioSelection(
	QStringList preferences,
	QHash<QString, QString> overrides)
{
	if (_audioPreferences == preferences && _audioOverrides == overrides)
	{
		return;
	}
	_audioPreferences = std::move(preferences);
	_audioOverrides = std::move(overrides);
	if (!_visibleRows.isEmpty())
	{
		emit dataChanged(
			index(0, 0),
			index(_visibleRows.size() - 1, 0),
			{AudioSelectionRole, AudioOverrideRole, AudioOptionsRole});
	}
}

void ChannelListModel::setPicons(
	QHash<QString, QUrl> picons,
	bool forceRefresh)
{
	if (!forceRefresh && _picons == picons)
	{
		return;
	}
	_picons = std::move(picons);
	if (!_visibleRows.isEmpty())
	{
		emit dataChanged(
			index(0, 0),
			index(_visibleRows.size() - 1, 0),
			{PiconRole});
	}
}

void ChannelListModel::setPiconPreviews(
	QHash<QString, QUrl> primaryPicons,
	QHash<QString, QUrl> secondaryPicons,
	bool forceRefresh)
{
	if (!forceRefresh
		&& _primaryPicons == primaryPicons
		&& _secondaryPicons == secondaryPicons)
	{
		return;
	}
	_primaryPicons = std::move(primaryPicons);
	_secondaryPicons = std::move(secondaryPicons);
	if (!_visibleRows.isEmpty())
	{
		emit dataChanged(
			index(0, 0),
			index(_visibleRows.size() - 1, 0),
			{PrimaryPiconRole, SecondaryPiconRole});
	}
}

void ChannelListModel::setSortingEnabled(bool enabled)
{
	if (_sortingEnabled == enabled)
	{
		return;
	}
	_sortingEnabled = enabled;
	beginResetModel();
	rebuildVisibleRows();
	endResetModel();
	emit countChanged();
}

QString ChannelListModel::identityForVisibleRow(int row) const
{
	if (row < 0 || row >= _visibleRows.size())
	{
		return {};
	}
	return channelIdentity(_entries[_visibleRows[row]]);
}

bool ChannelListModel::moveVisibleRow(int row, int targetRow)
{
	if (_sortingEnabled
		|| !_filterText.isEmpty()
		|| row < 0
		|| row >= _visibleRows.size()
		|| targetRow < 0
		|| targetRow >= _visibleRows.size())
	{
		return false;
	}
	if (row == targetRow)
	{
		return true;
	}

	const auto destinationRow = targetRow > row ? targetRow + 1 : targetRow;
	beginMoveRows({}, row, row, {}, destinationRow);
	_entries.move(row, targetRow);
	endMoveRows();
	return true;
}

bool ChannelListModel::updateEntry(
	const QString& identity,
	ChannelEntry updatedEntry)
{
	const auto entry = std::ranges::find_if(
		_entries,
		[&identity](const ChannelEntry& channel)
		{
			return channelIdentity(channel) == identity;
		});
	if (entry == _entries.end() || *entry == updatedEntry)
	{
		return false;
	}
	beginResetModel();
	*entry = std::move(updatedEntry);
	rebuildVisibleRows();
	endResetModel();
	emit countChanged();
	return true;
}

bool ChannelListModel::updateStreams(
	const QString& identity,
	QVector<ChannelStream> streams)
{
	const auto entry = std::ranges::find_if(
		_entries,
		[&identity](const ChannelEntry& channel)
		{
			return channelIdentity(channel) == identity;
		});
	if (entry == _entries.end() || entry->streams == streams)
	{
		return false;
	}
	entry->streams = std::move(streams);
	return true;
}

bool ChannelListModel::removeVisibleRow(int row)
{
	if (row < 0 || row >= _visibleRows.size())
	{
		return false;
	}

	beginResetModel();
	_entries.removeAt(_visibleRows[row]);
	rebuildVisibleRows();
	endResetModel();
	emit countChanged();
	return true;
}

void ChannelListModel::rebuildVisibleRows()
{
	_visibleRows.clear();
	_nameCounts.clear();
	for (int index = 0; index < _entries.size(); ++index)
	{
		++_nameCounts[_entries[index].name];
		if (matchesFilter(_entries[index]))
		{
			_visibleRows.push_back(index);
		}
	}
	if (_sortingEnabled)
	{
		std::stable_sort(
			_visibleRows.begin(),
			_visibleRows.end(),
			[this](int leftIndex, int rightIndex)
			{
				const auto comparison = compareEntries(
					_entries[leftIndex],
					_entries[rightIndex]);
				return _sortAscending ? comparison < 0 : comparison > 0;
			});
	}
}

bool ChannelListModel::matchesFilter(const ChannelEntry& entry) const
{
	if (_filterText.isEmpty() || _filterColumns.isEmpty())
	{
		return true;
	}
	if (_filterColumns.contains(QStringLiteral("name"))
		&& entry.name.contains(_filterText, Qt::CaseInsensitive))
	{
		return true;
	}
	if (_filterColumns.contains(QStringLiteral("type"))
		&& entry.type.contains(_filterText, Qt::CaseInsensitive))
	{
		return true;
	}
	if (_filterColumns.contains(QStringLiteral("provider"))
		&& entry.provider.contains(_filterText, Qt::CaseInsensitive))
	{
		return true;
	}
	if (_filterColumns.contains(QStringLiteral("satellite"))
		&& entry.satelliteName.contains(_filterText, Qt::CaseInsensitive))
	{
		return true;
	}
	if (_filterColumns.contains(QStringLiteral("frequency"))
		&& QString::number(entry.frequencyKhz).contains(_filterText, Qt::CaseInsensitive))
	{
		return true;
	}
	if (_filterColumns.contains(QStringLiteral("serviceId"))
		&& QString::number(entry.serviceId).contains(_filterText, Qt::CaseInsensitive))
	{
		return true;
	}
	if (_filterColumns.contains(QStringLiteral("encrypted")))
	{
		const auto access = entry.encrypted
			? QStringLiteral("encrypted")
			: QStringLiteral("free");
		if (access.contains(_filterText, Qt::CaseInsensitive))
		{
			return true;
		}
	}
	return false;
}

int ChannelListModel::compareEntries(
	const ChannelEntry& left,
	const ChannelEntry& right) const
{
	auto comparison = 0;
	if (_sortColumn == QStringLiteral("type"))
	{
		comparison = compareText(left.type, right.type);
	}
	else if (_sortColumn == QStringLiteral("provider"))
	{
		comparison = compareText(left.provider, right.provider);
	}
	else if (_sortColumn == QStringLiteral("satellite"))
	{
		comparison = compareText(left.satelliteName, right.satelliteName);
	}
	else if (_sortColumn == QStringLiteral("frequency"))
	{
		comparison = compareValue(left.frequencyKhz, right.frequencyKhz);
	}
	else if (_sortColumn == QStringLiteral("serviceId"))
	{
		comparison = compareValue(left.serviceId, right.serviceId);
	}
	else if (_sortColumn == QStringLiteral("encrypted"))
	{
		comparison = compareValue(left.encrypted, right.encrypted);
	}
	else
	{
		comparison = compareText(left.name, right.name);
	}

	if (comparison != 0)
	{
		return comparison;
	}
	comparison = compareText(left.name, right.name);
	if (comparison != 0)
	{
		return comparison;
	}
	comparison = compareValue(left.satellitePosition, right.satellitePosition);
	if (comparison != 0)
	{
		return comparison;
	}
	comparison = compareValue(left.frequencyKhz, right.frequencyKhz);
	if (comparison != 0)
	{
		return comparison;
	}
	return compareValue(left.serviceId, right.serviceId);
}
