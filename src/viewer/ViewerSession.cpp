#include "ViewerSession.hpp"

#include "../app/AppController.hpp"
#include "../playback/TunerCandidates.hpp"
#include "../playback/TunerPool.hpp"

#include <filesystem>
#include <vector>

ViewerSession::ViewerSession(
	AppController& appController,
	TunerPool& tunerPool,
	int viewerId,
	QObject *parent)
	: QObject(parent),
	  _appController(appController),
	  _tunerPool(tunerPool),
	  _viewerId(viewerId)
{
	const auto refreshAvailability = [this]()
	{
		++_availabilityRevision;
		emit availabilityChanged();
	};
	connect(&tunerPool, &TunerPool::changed, this, refreshAvailability);
	connect(&appController, &AppController::tunerConfigurationChanged,
		this, refreshAvailability);
	connect(&appController, &AppController::settingsChanged,
		this, refreshAvailability);
	connect(&appController, &AppController::programmeGuideChanged,
		this, &ViewerSession::programmeGuideChanged);
	connect(&appController, &AppController::programmeGuideUpdated, this,
		[this](const QStringList& identities)
		{
			if (identities.contains(_activeChannelIdentity))
			{
				emit programmeGuideChanged();
			}
		});
	// Channel names can change when metadata or the channel list is updated.
	connect(&appController, &AppController::favouriteMenuEntriesChanged, this,
		[this]()
		{
			const auto entry = _appController.channel(_activeChannelIdentity);
			if (entry.has_value() && entry->name != _activeChannelName)
			{
				_activeChannelName = entry->name;
				emit activeChannelChanged();
			}
		});
}

int ViewerSession::viewerId() const
{
	return _viewerId;
}

QString ViewerSession::activeChannelIdentity() const
{
	return _activeChannelIdentity;
}

QString ViewerSession::activeChannelName() const
{
	return _activeChannelName;
}

int ViewerSession::activeChannelNumber() const
{
	const auto index = _appController.availableFavouriteChannelIds().indexOf(
		_activeChannelIdentity);
	return index >= 0 ? index + 1 : 0;
}

QVariantMap ViewerSession::currentProgramme() const
{
	return _appController.programme(_activeChannelIdentity, false);
}

QVariantMap ViewerSession::nextProgramme() const
{
	return _appController.programme(_activeChannelIdentity, true);
}

int ViewerSession::availabilityRevision() const
{
	return _availabilityRevision;
}

void ViewerSession::setActiveChannel(const QString& identity)
{
	const auto entry = _appController.channel(identity);
	if (!entry.has_value() || identity == _activeChannelIdentity)
	{
		return;
	}
	_activeChannelIdentity = identity;
	_activeChannelName = entry->name;
	// Keeps the shared remembered channel and the programme cache current.
	_appController.selectChannel(identity);
	emit activeChannelChanged();
	emit programmeGuideChanged();
}

bool ViewerSession::selectChannel(const QString& identity)
{
	if (identity == _activeChannelIdentity)
	{
		emit activeChannelReselected();
		return true;
	}
	if (!_appController.channel(identity).has_value())
	{
		return false;
	}
	// A channel without a free tuner is selected too; playback waits for a
	// tuner and starts on its own.
	setActiveChannel(identity);
	return true;
}

bool ViewerSession::selectFavouriteChannelNumber(int number)
{
	const auto favourites = _appController.availableFavouriteChannelIds();
	const auto index = number - _appController.programmeOverlayNumberBase();
	if (index < 0 || index >= favourites.size())
	{
		return false;
	}
	return selectChannel(favourites[index]);
}

QString ViewerSession::stepBouquetId() const
{
	return _stepBouquetId;
}

void ViewerSession::setStepBouquetId(const QString& bouquetId)
{
	if (_stepBouquetId == bouquetId)
	{
		return;
	}
	_stepBouquetId = bouquetId;
	emit stepBouquetIdChanged();
}

bool ViewerSession::selectAdjacentFavourite(int offset)
{
	const auto favourites = _appController.availableBouquetChannelIds(_stepBouquetId);
	if (offset == 0 || favourites.isEmpty())
	{
		return false;
	}
	const auto step = offset > 0 ? 1 : -1;
	const auto count = static_cast<int>(favourites.size());
	auto index = static_cast<int>(favourites.indexOf(_activeChannelIdentity));
	if (index < 0)
	{
		index = step > 0 ? -1 : count;
	}
	for (int attempt = 0; attempt < count; ++attempt)
	{
		index += step;
		if (index < 0 || index >= count)
		{
			if (!_appController.programmeOverlayLooping())
			{
				return false;
			}
			index = (index + count) % count;
		}
		if (favourites[index] != _activeChannelIdentity)
		{
			return selectChannel(favourites[index]);
		}
	}
	return false;
}

bool ViewerSession::channelAvailable(const QString& identity) const
{
	const auto entry = _appController.channel(identity);
	if (!entry.has_value())
	{
		return false;
	}
	// A stream channel needs no tuner; its receiver decides.
	if (isStreamChannel(*entry))
	{
		return true;
	}
	const auto candidates = tunerCandidates(_appController, *entry);
	return !candidates.empty()
		&& _tunerPool.available(transponderOf(*entry), candidates, _viewerId);
}

QString ViewerSession::startChannelAfter(const QString& identity) const
{
	const auto favourites = _appController.availableFavouriteChannelIds();
	const auto count = static_cast<int>(favourites.size());
	const auto start = static_cast<int>(favourites.indexOf(identity));
	for (int offset = 1; offset <= count; ++offset)
	{
		const auto& candidate = favourites[(start + offset + count) % count];
		if (candidate != identity && channelAvailable(candidate))
		{
			return candidate;
		}
	}
	return identity;
}
