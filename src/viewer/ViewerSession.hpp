#pragma once

#include <QObject>
#include <QString>
#include <QVariantMap>

class AppController;
class TunerPool;

// The channel shown by one viewer window. Channel data, favourites and
// settings stay shared in AppController; each window selects its own channel
// and can only switch to channels a tuner can receive for it.
class ViewerSession final : public QObject
{
	Q_OBJECT
	Q_PROPERTY(int viewerId READ viewerId CONSTANT)
	Q_PROPERTY(QString activeChannelIdentity READ activeChannelIdentity NOTIFY activeChannelChanged)
	Q_PROPERTY(QString activeChannelName READ activeChannelName NOTIFY activeChannelChanged)
	Q_PROPERTY(int activeChannelNumber READ activeChannelNumber NOTIFY activeChannelChanged)
	Q_PROPERTY(QVariantMap currentProgramme READ currentProgramme NOTIFY programmeGuideChanged)
	Q_PROPERTY(QVariantMap nextProgramme READ nextProgramme NOTIFY programmeGuideChanged)
	// The bouquet + and − step through, or empty for the Favourites list;
	// set by the channel pane.
	Q_PROPERTY(QString stepBouquetId READ stepBouquetId WRITE setStepBouquetId NOTIFY stepBouquetIdChanged)
	// Changes whenever channelAvailable() may return a different result.
	Q_PROPERTY(int availabilityRevision READ availabilityRevision NOTIFY availabilityChanged)

public:
	ViewerSession(
		AppController& appController,
		TunerPool& tunerPool,
		int viewerId,
		QObject *parent = nullptr);

	[[nodiscard]] int viewerId() const;
	[[nodiscard]] QString activeChannelIdentity() const;
	[[nodiscard]] QString activeChannelName() const;
	[[nodiscard]] int activeChannelNumber() const;
	[[nodiscard]] QVariantMap currentProgramme() const;
	[[nodiscard]] QVariantMap nextProgramme() const;
	[[nodiscard]] int availabilityRevision() const;
	[[nodiscard]] QString stepBouquetId() const;
	void setStepBouquetId(const QString& bouquetId);

	// Switches to a channel unless no tuner can receive it for this window.
	Q_INVOKABLE bool selectChannel(const QString& identity);
	Q_INVOKABLE bool selectFavouriteChannelNumber(int number);
	// Steps through the step bouquet, skipping channels no tuner can
	// receive.
	Q_INVOKABLE bool selectAdjacentFavourite(int offset);
	// True if a tuner is idle, already receives the channel's transponder,
	// or is used only by this window.
	Q_INVOKABLE bool channelAvailable(const QString& identity) const;
	// The channel a new window should start with when opened from a window
	// showing `identity`: the first receivable favourite after it, wrapping
	// to the start of the favourites, or `identity` itself.
	[[nodiscard]] QString startChannelAfter(const QString& identity) const;
	// Sets the channel without availability checks, for a new window.
	void setActiveChannel(const QString& identity);

signals:
	void activeChannelChanged();
	// The active channel was selected again, for example to leave file
	// playback for the channel that was playing before.
	void activeChannelReselected();
	void programmeGuideChanged();
	void availabilityChanged();
	void stepBouquetIdChanged();
	// A message for an on-screen notice.
	void notice(const QString& message);

private:
	AppController& _appController;
	TunerPool& _tunerPool;
	const int _viewerId;
	QString _activeChannelIdentity;
	QString _activeChannelName;
	int _availabilityRevision {};
	QString _stepBouquetId;
};
