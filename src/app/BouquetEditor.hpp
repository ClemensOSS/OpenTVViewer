#pragma once

#include "Bouquet.hpp"

#include <QAbstractItemModel>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QVector>

class AppController;
class ChannelCatalog;
class ChannelListModel;

// The Bouquet Editor's staged favourites and bouquets. It shows them as one
// list of lists: the favourites first, then the bouquets with their names
// and icons. Changes stay staged until Apply; Restore returns to the applied
// lists. The Channel Editor's applied favourite changes are merged into the
// staged favourites here, and the channel pane stages bouquet membership
// here. Exposed to QML as controller.bouquetEditor.
class BouquetEditor final : public QObject
{
	Q_OBJECT
	// The channels of the current list.
	Q_PROPERTY(QAbstractItemModel *model READ model CONSTANT)
	// Channels to choose for a bouquet: the staged Favourites in their
	// order, or every channel by name.
	Q_PROPERTY(QAbstractItemModel *channelPickerModel READ channelPickerModel CONSTANT)
	Q_PROPERTY(bool pickerShowsAllChannels READ pickerShowsAllChannels WRITE setPickerShowsAllChannels NOTIFY pickerShowsAllChannelsChanged)
	// The number of channels in the staged Favourites.
	Q_PROPERTY(int favouriteCount READ favouriteCount NOTIFY bouquetsChanged)
	// Changes with every staged change, for bindings on membership.
	Q_PROPERTY(int revision READ revision NOTIFY bouquetsChanged)
	// {id, favourites, name, displayName, icon (URL), symbol, count} for the staged
	// favourites (index 0) and each staged bouquet.
	Q_PROPERTY(QVariantList bouquets READ bouquets NOTIFY bouquetsChanged)
	Q_PROPERTY(int currentBouquet READ currentBouquet WRITE setCurrentBouquet NOTIFY currentBouquetChanged)
	Q_PROPERTY(bool hasPendingChanges READ hasPendingChanges NOTIFY pendingChangesChanged)
	Q_PROPERTY(bool editing READ editing NOTIFY pendingChangesChanged)

public:
	BouquetEditor(AppController& appController, ChannelCatalog& catalog, QObject *parent = nullptr);

	[[nodiscard]] QAbstractItemModel *model() const;
	[[nodiscard]] ChannelListModel& listModel() const;
	[[nodiscard]] QAbstractItemModel *channelPickerModel() const;
	[[nodiscard]] ChannelListModel& pickerListModel() const;
	[[nodiscard]] int revision() const;
	[[nodiscard]] bool pickerShowsAllChannels() const;
	void setPickerShowsAllChannels(bool allChannels);
	[[nodiscard]] int favouriteCount() const;
	[[nodiscard]] QVariantList bouquets() const;
	[[nodiscard]] int currentBouquet() const;
	void setCurrentBouquet(int index);
	[[nodiscard]] bool hasPendingChanges() const;
	[[nodiscard]] bool editing() const;

	Q_INVOKABLE void begin();
	Q_INVOKABLE bool apply();
	Q_INVOKABLE void restore();
	Q_INVOKABLE void discard();

	// Lists by index: 0 is the favourites, which cannot be renamed, moved,
	// removed or given an icon. Each returns false when nothing changed.
	Q_INVOKABLE int addBouquet(const QString& name);
	Q_INVOKABLE bool renameBouquet(int index, const QString& name);
	Q_INVOKABLE bool removeBouquet(int index);
	Q_INVOKABLE bool moveBouquet(int index, int targetIndex);
	// A PNG or SVG file; copied into the data folder on Apply.
	Q_INVOKABLE bool setBouquetIcon(int index, const QUrl& file);
	// A symbol drawn as text instead of an image: at most
	// MaximumSymbolLength characters.
	Q_INVOKABLE bool setBouquetSymbol(int index, const QString& symbol);
	Q_INVOKABLE bool clearBouquetIcon(int index);

	// Channels of the current list, by row of the model.
	Q_INVOKABLE bool move(int visibleRow, int targetRow);
	Q_INVOKABLE bool remove(int visibleRow);
	// Membership of any channel in any list.
	Q_INVOKABLE bool bouquetContains(int index, const QString& identity) const;
	Q_INVOKABLE bool setChannelInBouquet(int index, const QString& identity, bool member);
	// Fills the channel picker; its list then stays put while channels are
	// picked, so they do not move under the pointer.
	Q_INVOKABLE void preparePicker();
	// The channel's 0-based place in the staged Favourites list, or -1.
	Q_INVOKABLE int favouriteNumber(const QString& identity) const;

	// Shows the current staged list, or the applied one when not editing.
	void rebuildModel();
	// The Channel Editor applied changes, by list id (DefaultBouquetId for
	// the favourites).
	void mergeChannelEditorChanges(
		const QHash<QString, QStringList>& additions,
		const QHash<QString, QSet<QString>>& removals);
	// Follow the applied lists, or relink only the moved channels in a pending edit.
	void followCatalog(const QHash<QString, QString>& identityReplacements = {});

	// The bouquet's name as shown, also when it has none.
	[[nodiscard]] static QString displayName(const Bouquet& bouquet);
	// The URL of a stored or staged icon file, or empty.
	[[nodiscard]] static QUrl iconUrl(const QString& dataDirectory, const QString& icon);
	// The text of a symbol icon, or empty.
	[[nodiscard]] static QString iconSymbol(const QString& icon);
	static constexpr int MaximumSymbolLength = 3;

signals:
	void bouquetsChanged();
	void pickerShowsAllChannelsChanged();
	void currentBouquetChanged();
	void pendingChangesChanged();
	// The staged bouquets were saved.
	void applied();

private:
	void changed(const QString& status);
	void updatePending();
	// Starts editing if needed.
	void ensureEditing();
	[[nodiscard]] int listCount() const;
	// The channels of a list by index, staged or applied.
	[[nodiscard]] const QStringList *listChannels(int index) const;
	[[nodiscard]] QStringList *stagedListChannels(int index);
	// Copies staged icon files into the data folder, and removes icon files
	// no bouquet uses. Returns an error message, empty on success.
	[[nodiscard]] QString storeIcons(QVector<Bouquet>& bouquets) const;
	void removeUnusedIcons() const;
	[[nodiscard]] QStringList stagedFavourites() const;
	void rebuildPicker(const QStringList& favourites);

	AppController& _appController;
	ChannelCatalog& _catalog;
	ChannelListModel *_model {};
	ChannelListModel *_pickerModel {};
	int _revision {};
	bool _pickerShowsAllChannels {};
	QStringList _favourites;
	QVector<Bouquet> _bouquets;
	int _currentBouquet {};
	bool _editing {};
	bool _pending {};
};
