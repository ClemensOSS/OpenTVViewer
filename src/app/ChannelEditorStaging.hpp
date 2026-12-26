#pragma once

#include "SubtitleTrackSelection.hpp"

#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <algorithm>
#include <optional>

// What the Channel Editor has changed but not applied, besides the edited
// channel list itself, and the applied state it started from, so Restore
// and Discard can return to it.
struct ChannelEditorStaging
{
	// Favourite changes, keyed by list id (DefaultBouquetId).
	QHash<QString, QStringList> favouriteAdditions;
	QHash<QString, QSet<QString>> favouriteRemovals;
	// An absent pack keeps installed files. An empty replacement clears them.
	std::optional<QHash<QString, QString>> primaryPiconImports;
	std::optional<QHash<QString, QString>> secondaryPiconImports;
	QHash<QString, QString> primaryPiconAssignments;
	QHash<QString, QString> secondaryPiconAssignments;

	// The applied state when editing started.
	QHash<QString, QString> originalAudioOverrides;
	QHash<QString, SubtitlePreference> originalSubtitlePreferences;
	QHash<QString, QUrl> originalPrimaryPicons;
	QHash<QString, QUrl> originalSecondaryPicons;

	[[nodiscard]] bool hasFavouriteChanges() const
	{
		return std::ranges::any_of(favouriteAdditions, [](const auto& list) { return !list.isEmpty(); })
			|| std::ranges::any_of(favouriteRemovals, [](const auto& set) { return !set.isEmpty(); });
	}

	[[nodiscard]] bool hasPiconChanges() const
	{
		return primaryPiconImports.has_value() || secondaryPiconImports.has_value()
			|| !primaryPiconAssignments.isEmpty() || !secondaryPiconAssignments.isEmpty();
	}

	void clearFavouriteChanges()
	{
		favouriteAdditions.clear();
		favouriteRemovals.clear();
	}

	void clearPiconChanges()
	{
		primaryPiconImports.reset();
		secondaryPiconImports.reset();
		primaryPiconAssignments.clear();
		secondaryPiconAssignments.clear();
	}

	// Takes the applied state as the new starting point, without changes.
	void start(
		const QHash<QString, QString>& audioOverrides,
		const QHash<QString, SubtitlePreference>& subtitlePreferences,
		const QHash<QString, QUrl>& primaryPicons,
		const QHash<QString, QUrl>& secondaryPicons)
	{
		originalAudioOverrides = audioOverrides;
		originalSubtitlePreferences = subtitlePreferences;
		originalPrimaryPicons = primaryPicons;
		originalSecondaryPicons = secondaryPicons;
		clearPiconChanges();
	}

	// Forgets everything when editing ends.
	void clear()
	{
		*this = {};
	}
};
