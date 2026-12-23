#include "BouquetEditor.hpp"

#include "AppController.hpp"
#include "Channel.hpp"
#include "ChannelCatalog.hpp"
#include "ChannelListModel.hpp"
#include "Logging.hpp"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QSet>
#include <QTextBoundaryFinder>

#include <algorithm>
#include <utility>

namespace
{
	const QString IconFolder {QStringLiteral("bouquet-icons")};
	// Icons are shown at tab and menu size; keep them small on disk.
	constexpr int MaximumIconHeight = 96;
}

BouquetEditor::BouquetEditor(AppController& appController, ChannelCatalog& catalog, QObject *parent)
	: QObject(parent),
	  _appController(appController),
	  _catalog(catalog),
	  _model(new ChannelListModel(this)),
	  _pickerModel(new ChannelListModel(this))
{
	_model->setSortingEnabled(false);
	connect(this, &BouquetEditor::bouquetsChanged, this, [this]() { ++_revision; });
}

QAbstractItemModel *BouquetEditor::model() const
{
	return _model;
}

ChannelListModel& BouquetEditor::listModel() const
{
	return *_model;
}

QAbstractItemModel *BouquetEditor::channelPickerModel() const
{
	return _pickerModel;
}

ChannelListModel& BouquetEditor::pickerListModel() const
{
	return *_pickerModel;
}

int BouquetEditor::revision() const
{
	return _revision;
}

bool BouquetEditor::pickerShowsAllChannels() const
{
	return _pickerShowsAllChannels;
}

void BouquetEditor::setPickerShowsAllChannels(bool allChannels)
{
	if (_pickerShowsAllChannels == allChannels)
	{
		return;
	}
	_pickerShowsAllChannels = allChannels;
	preparePicker();
	emit pickerShowsAllChannelsChanged();
}

void BouquetEditor::preparePicker()
{
	rebuildPicker(stagedFavourites());
}

int BouquetEditor::favouriteCount() const
{
	return static_cast<int>(stagedFavourites().size());
}

QStringList BouquetEditor::stagedFavourites() const
{
	QStringList favourites;
	for (const auto& identity : _editing ? _favourites : _catalog.favourites())
	{
		if (_catalog.contains(identity))
		{
			favourites.push_back(identity);
		}
	}
	return favourites;
}

void BouquetEditor::rebuildPicker(const QStringList& favourites)
{
	QVector<ChannelEntry> entries;
	if (_pickerShowsAllChannels)
	{
		entries = _catalog.channels();
	}
	else
	{
		entries.reserve(favourites.size());
		for (const auto& identity : favourites)
		{
			if (const auto entry = _catalog.channel(identity))
			{
				entries.push_back(*entry);
			}
		}
	}
	if (_pickerModel->entries() != entries)
	{
		_pickerModel->setSortingEnabled(_pickerShowsAllChannels);
		_pickerModel->setEntries(std::move(entries));
	}
	_pickerModel->setFavouriteOrder(favourites);
}

QString BouquetEditor::displayName(const Bouquet& bouquet)
{
	return bouquet.name.isEmpty() ? tr("Bouquet") : bouquet.name;
}

QUrl BouquetEditor::iconUrl(const QString& dataDirectory, const QString& icon)
{
	if (icon.isEmpty() || icon.startsWith(BouquetSymbolPrefix))
	{
		return {};
	}
	return QUrl::fromLocalFile(QDir::isAbsolutePath(icon)
		? icon
		: dataDirectory + QLatin1Char {'/'} + icon);
}

QString BouquetEditor::iconSymbol(const QString& icon)
{
	return icon.startsWith(BouquetSymbolPrefix) ? icon.mid(BouquetSymbolPrefix.size()) : QString {};
}

int BouquetEditor::listCount() const
{
	return 1 + static_cast<int>((_editing ? _bouquets : _catalog.bouquets()).size());
}

const QStringList *BouquetEditor::listChannels(int index) const
{
	const auto& bouquets = _editing ? _bouquets : _catalog.bouquets();
	if (index == 0)
	{
		return _editing ? &_favourites : &_catalog.favourites();
	}
	return index > 0 && index <= bouquets.size() ? &bouquets[index - 1].channels : nullptr;
}

QStringList *BouquetEditor::stagedListChannels(int index)
{
	ensureEditing();
	if (index == 0)
	{
		return &_favourites;
	}
	return index > 0 && index <= _bouquets.size() ? &_bouquets[index - 1].channels : nullptr;
}

QVariantList BouquetEditor::bouquets() const
{
	QVariantList result;
	result.push_back(QVariantMap {
		{QStringLiteral("id"), DefaultBouquetId},
		{QStringLiteral("favourites"), true},
		{QStringLiteral("name"), QString {}},
		{QStringLiteral("displayName"), tr("Favourites")},
		{QStringLiteral("icon"), QUrl {}},
		{QStringLiteral("symbol"), QString {}},
		{QStringLiteral("count"), listChannels(0)->size()}
	});
	for (const auto& bouquet : _editing ? _bouquets : _catalog.bouquets())
	{
		result.push_back(QVariantMap {
			{QStringLiteral("id"), bouquet.id},
			{QStringLiteral("favourites"), false},
			{QStringLiteral("name"), bouquet.name},
			{QStringLiteral("displayName"), displayName(bouquet)},
			{QStringLiteral("icon"), iconUrl(_catalog.dataDirectory(), bouquet.icon)},
			{QStringLiteral("symbol"), iconSymbol(bouquet.icon)},
			{QStringLiteral("count"), bouquet.channels.size()}
		});
	}
	return result;
}

int BouquetEditor::currentBouquet() const
{
	return _currentBouquet;
}

void BouquetEditor::setCurrentBouquet(int index)
{
	index = std::clamp(index, 0, listCount() - 1);
	if (index == _currentBouquet)
	{
		return;
	}
	_currentBouquet = index;
	rebuildModel();
	emit currentBouquetChanged();
}

bool BouquetEditor::hasPendingChanges() const
{
	return _pending;
}

bool BouquetEditor::editing() const
{
	return _editing;
}

void BouquetEditor::ensureEditing()
{
	if (!_editing)
	{
		begin();
	}
}

void BouquetEditor::updatePending()
{
	_pending = _favourites != _catalog.favourites() || _bouquets != _catalog.bouquets();
	emit pendingChangesChanged();
}

void BouquetEditor::changed(const QString& status)
{
	_currentBouquet = std::clamp(_currentBouquet, 0, listCount() - 1);
	rebuildModel();
	emit bouquetsChanged();
	emit currentBouquetChanged();
	updatePending();
	if (!status.isEmpty())
	{
		_appController.reportStatus(status);
	}
}

void BouquetEditor::begin()
{
	if (_editing)
	{
		return;
	}
	_favourites = _catalog.favourites();
	_bouquets = _catalog.bouquets();
	_editing = true;
	_pending = false;
	_currentBouquet = std::clamp(_currentBouquet, 0, listCount() - 1);
	rebuildModel();
	emit bouquetsChanged();
	emit pendingChangesChanged();
}

int BouquetEditor::addBouquet(const QString& name)
{
	ensureEditing();
	_bouquets.push_back({
		.id = newBouquetId(),
		.name = name.trimmed().isEmpty()
			? tr("Bouquet %1").arg(_bouquets.size() + 1)
			: name.trimmed(),
		.icon = {},
		.channels = {}
	});
	_currentBouquet = static_cast<int>(_bouquets.size());
	changed(tr("Bouquet added; press Apply to save"));
	return _currentBouquet;
}

bool BouquetEditor::renameBouquet(int index, const QString& name)
{
	ensureEditing();
	const auto trimmed = name.trimmed();
	if (index < 1 || index > _bouquets.size() || trimmed.isEmpty()
		|| displayName(_bouquets[index - 1]) == trimmed)
	{
		return false;
	}
	_bouquets[index - 1].name = trimmed;
	changed({});
	return true;
}

bool BouquetEditor::removeBouquet(int index)
{
	ensureEditing();
	if (index < 1 || index > _bouquets.size())
	{
		return false;
	}
	_bouquets.removeAt(index - 1);
	if (_currentBouquet >= index)
	{
		--_currentBouquet;
	}
	changed(tr("Bouquet marked for removal; press Apply to save"));
	return true;
}

bool BouquetEditor::moveBouquet(int index, int targetIndex)
{
	ensureEditing();
	if (index < 1 || index > _bouquets.size() || targetIndex < 1
		|| targetIndex > _bouquets.size() || index == targetIndex)
	{
		return false;
	}
	_bouquets.move(index - 1, targetIndex - 1);
	if (_currentBouquet == index)
	{
		_currentBouquet = targetIndex;
	}
	else if (index < _currentBouquet && targetIndex >= _currentBouquet)
	{
		--_currentBouquet;
	}
	else if (index > _currentBouquet && targetIndex <= _currentBouquet)
	{
		++_currentBouquet;
	}
	changed(tr("Bouquet order changed; press Apply to save"));
	return true;
}

bool BouquetEditor::setBouquetIcon(int index, const QUrl& file)
{
	ensureEditing();
	const auto path = file.isLocalFile() ? file.toLocalFile() : file.toString();
	if (index < 1 || index > _bouquets.size() || !QFileInfo {path}.isFile())
	{
		return false;
	}
	_bouquets[index - 1].icon = QFileInfo {path}.absoluteFilePath();
	changed({});
	return true;
}

bool BouquetEditor::setBouquetSymbol(int index, const QString& symbol)
{
	ensureEditing();
	const auto text = symbol.trimmed();
	if (index < 1 || index > _bouquets.size() || text.isEmpty())
	{
		return false;
	}
	// Count what the user sees as characters, so a symbol with a variation
	// selector or an accent counts once.
	int characters = 0;
	QTextBoundaryFinder boundaries {QTextBoundaryFinder::Grapheme, text};
	while (boundaries.toNextBoundary() > 0)
	{
		++characters;
	}
	const auto icon = BouquetSymbolPrefix + text;
	if (characters > MaximumSymbolLength || _bouquets[index - 1].icon == icon)
	{
		return false;
	}
	_bouquets[index - 1].icon = icon;
	changed({});
	return true;
}

bool BouquetEditor::clearBouquetIcon(int index)
{
	ensureEditing();
	if (index < 1 || index > _bouquets.size() || _bouquets[index - 1].icon.isEmpty())
	{
		return false;
	}
	_bouquets[index - 1].icon.clear();
	changed({});
	return true;
}

bool BouquetEditor::move(int visibleRow, int targetRow)
{
	auto *channels = stagedListChannels(_currentBouquet);
	const auto identity = _model->identityForVisibleRow(visibleRow);
	const auto targetIdentity = _model->identityForVisibleRow(targetRow);
	const auto sourceIndex = channels != nullptr ? channels->indexOf(identity) : -1;
	const auto targetIndex = channels != nullptr ? channels->indexOf(targetIdentity) : -1;
	if (identity.isEmpty() || targetIdentity.isEmpty() || sourceIndex < 0 || targetIndex < 0)
	{
		return false;
	}
	if (sourceIndex == targetIndex)
	{
		return true;
	}
	channels->move(sourceIndex, targetIndex);
	changed(_currentBouquet == 0
		? tr("Favourite order changed; press Apply to save")
		: tr("Bouquet order changed; press Apply to save"));
	return true;
}

bool BouquetEditor::remove(int visibleRow)
{
	auto *channels = stagedListChannels(_currentBouquet);
	const auto identity = _model->identityForVisibleRow(visibleRow);
	if (channels == nullptr || identity.isEmpty() || channels->removeAll(identity) == 0)
	{
		return false;
	}
	changed(_currentBouquet == 0
		? tr("Favourite marked for removal; press Apply to save")
		: tr("Channel marked for removal from the bouquet; press Apply to save"));
	return true;
}

bool BouquetEditor::bouquetContains(int index, const QString& identity) const
{
	const auto *channels = listChannels(index);
	return channels != nullptr && channels->contains(identity);
}

bool BouquetEditor::setChannelInBouquet(int index, const QString& identity, bool member)
{
	if (identity.isEmpty() || listChannels(index) == nullptr || bouquetContains(index, identity) == member)
	{
		return false;
	}
	auto *channels = stagedListChannels(index);
	if (member)
	{
		channels->push_back(identity);
	}
	else
	{
		channels->removeAll(identity);
	}
	if (index == 0)
	{
		changed(member
			? tr("Channel added to Favourites; press Apply to save")
			: tr("Favourite marked for removal; press Apply to save"));
	}
	else
	{
		changed(member
			? tr("Channel added to the bouquet; press Apply to save")
			: tr("Channel marked for removal from the bouquet; press Apply to save"));
	}
	return true;
}

int BouquetEditor::favouriteNumber(const QString& identity) const
{
	return static_cast<int>(stagedFavourites().indexOf(identity));
}

QString BouquetEditor::storeIcons(QVector<Bouquet>& bouquets) const
{
	const QDir dataDirectory {_catalog.dataDirectory()};
	for (auto& bouquet : bouquets)
	{
		if (bouquet.icon.isEmpty() || !QDir::isAbsolutePath(bouquet.icon))
		{
			continue;
		}
		if (!dataDirectory.mkpath(IconFolder))
		{
			return tr("Unable to create the folder for bouquet icons");
		}
		// A new name for each import, so cached images of the old icon
		// are not shown.
		const auto stem = QStringLiteral("%1/%2-%3")
			.arg(IconFolder, bouquet.id)
			.arg(QDateTime::currentMSecsSinceEpoch());
		const QFileInfo source {bouquet.icon};
		if (source.suffix().compare(QStringLiteral("svg"), Qt::CaseInsensitive) == 0)
		{
			const auto target = stem + QStringLiteral(".svg");
			if (!QFile::copy(source.absoluteFilePath(), dataDirectory.filePath(target)))
			{
				return tr("Unable to copy the icon %1").arg(source.fileName());
			}
			bouquet.icon = target;
			continue;
		}
		QImage image {source.absoluteFilePath()};
		if (image.isNull())
		{
			return tr("%1 is not an image file").arg(source.fileName());
		}
		if (image.height() > MaximumIconHeight)
		{
			image = image.scaledToHeight(MaximumIconHeight, Qt::SmoothTransformation);
		}
		const auto target = stem + QStringLiteral(".png");
		if (!image.save(dataDirectory.filePath(target), "PNG"))
		{
			return tr("Unable to save the icon %1").arg(source.fileName());
		}
		bouquet.icon = target;
	}
	return {};
}

void BouquetEditor::removeUnusedIcons() const
{
	QSet<QString> used;
	for (const auto& bouquet : _catalog.bouquets())
	{
		if (!bouquet.icon.startsWith(BouquetSymbolPrefix))
		{
			used.insert(QFileInfo {bouquet.icon}.fileName());
		}
	}
	QDir folder {_catalog.dataDirectory() + QLatin1Char {'/'} + IconFolder};
	for (const auto& file : folder.entryList(QDir::Files))
	{
		if (!used.contains(file))
		{
			folder.remove(file);
		}
	}
}

bool BouquetEditor::apply()
{
	if (!_editing || !_pending)
	{
		return true;
	}
	auto bouquets = _bouquets;
	if (const auto error = storeIcons(bouquets); !error.isEmpty())
	{
		_appController.reportStatus(error);
		return false;
	}
	const auto previousFavourites = _catalog.favourites();
	const auto previousBouquets = _catalog.bouquets();
	_catalog.setFavourites(_favourites);
	_catalog.setBouquets(bouquets);
	if (const auto error = _catalog.saveFavourites(_catalog.channels()); !error.isEmpty())
	{
		qCWarning(storageLog).noquote() << "Unable to save favourites and bouquets:" << error;
		_appController.reportStatus(tr("Unable to save favourites: %1").arg(error));
		_catalog.setFavourites(previousFavourites);
		_catalog.setBouquets(previousBouquets);
		return false;
	}
	qCInfo(storageLog) << "Saved" << _catalog.favourites().size() << "favourites and"
		<< _catalog.bouquets().size() << "bouquets";
	removeUnusedIcons();
	_bouquets = _catalog.bouquets();
	_pending = false;
	emit applied();
	emit bouquetsChanged();
	emit pendingChangesChanged();
	_appController.reportStatus(tr("Favourites changes applied"));
	return true;
}

void BouquetEditor::restore()
{
	if (!_editing || !_pending)
	{
		return;
	}
	_favourites = _catalog.favourites();
	_bouquets = _catalog.bouquets();
	_pending = false;
	changed(tr("Favourites changes restored"));
}

void BouquetEditor::discard()
{
	if (!_editing)
	{
		return;
	}
	const auto hadPendingChanges = _pending;
	_favourites = _catalog.favourites();
	_bouquets = _catalog.bouquets();
	_editing = false;
	_pending = false;
	_currentBouquet = std::clamp(_currentBouquet, 0, listCount() - 1);
	rebuildModel();
	emit bouquetsChanged();
	emit currentBouquetChanged();
	emit pendingChangesChanged();
	if (hadPendingChanges)
	{
		_appController.reportStatus(tr("Unapplied favourites changes discarded"));
	}
}

void BouquetEditor::mergeChannelEditorChanges(
	const QHash<QString, QStringList>& additions,
	const QHash<QString, QSet<QString>>& removals)
{
	if (!_editing)
	{
		rebuildModel();
		emit bouquetsChanged();
		return;
	}
	const auto merge = [&additions, &removals](QStringList& channels, const QString& id)
	{
		for (const auto& identity : removals.value(id))
		{
			channels.removeAll(identity);
		}
		for (const auto& identity : additions.value(id))
		{
			if (!channels.contains(identity))
			{
				channels.push_back(identity);
			}
		}
	};
	merge(_favourites, DefaultBouquetId);
	for (auto& bouquet : _bouquets)
	{
		merge(bouquet.channels, bouquet.id);
	}
	changed({});
}

void BouquetEditor::followCatalog(const QHash<QString, QString>& identityReplacements)
{
	const auto previousIndex = _currentBouquet;
	if (!_pending)
	{
		const auto selectedId = _bouquets.value(_currentBouquet - 1).id;
		_favourites = _catalog.favourites();
		_bouquets = _catalog.bouquets();
		if (_currentBouquet > 0)
		{
			const auto selected = std::ranges::find(std::as_const(_bouquets), selectedId, &Bouquet::id);
			_currentBouquet = selected == _bouquets.cend()
				? 0 : static_cast<int>(selected - _bouquets.cbegin()) + 1;
		}
	}
	else if (!identityReplacements.isEmpty())
	{
		_favourites = relinkChannelIdentityList(_favourites, identityReplacements);
		for (auto& bouquet : _bouquets)
		{
			bouquet.channels = relinkChannelIdentityList(bouquet.channels, identityReplacements);
		}
		updatePending();
	}
	emit bouquetsChanged();
	if (_currentBouquet != previousIndex)
	{
		emit currentBouquetChanged();
	}
}

void BouquetEditor::rebuildModel()
{
	const auto index = std::clamp(_currentBouquet, 0, listCount() - 1);
	const auto *channels = listChannels(index);
	QVector<ChannelEntry> entries;
	if (channels != nullptr)
	{
		entries.reserve(channels->size());
		for (const auto& identity : *channels)
		{
			if (const auto entry = _catalog.channel(identity))
			{
				entries.push_back(*entry);
			}
		}
	}
	const auto favourites = stagedFavourites();
	_model->setEntries(std::move(entries));
	_model->setFavouriteOrder(favourites);
	_pickerModel->setFavouriteOrder(favourites);
	_model->setAudioSelection(
		_appController.audioPreferenceOrder(),
		_catalog.audioOverrides());
}
