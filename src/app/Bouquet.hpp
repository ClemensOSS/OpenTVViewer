#pragma once

#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QUuid>
#include <QVector>

// A named, ordered list of channels, independent of the favourites list.
// A channel may be in several bouquets.
struct Bouquet
{
	// Stable within the favourites file; names the icon file.
	QString id;
	QString name;
	// Path relative to the data folder, a built-in or own symbol as
	// BouquetSymbolPrefix followed by its text, or empty.
	QString icon;
	QStringList channels;

	friend bool operator==(const Bouquet&, const Bouquet&) = default;
};

// The id that stands for the favourites list where bouquets and the
// favourites are handled alike, as in the Bouquet Editor. No bouquet has it.
inline const QString DefaultBouquetId {QStringLiteral("favourites")};

// Marks an icon that is a symbol drawn as text instead of an image file.
inline const QString BouquetSymbolPrefix {QStringLiteral("symbol:")};

// All bouquets' channels in bouquet order, each once at its first place.
[[nodiscard]] inline QStringList combinedBouquetChannels(const QVector<Bouquet>& bouquets)
{
	QStringList combined;
	QSet<QString> seen;
	for (const auto& bouquet : bouquets)
	{
		for (const auto& identity : bouquet.channels)
		{
			if (!seen.contains(identity))
			{
				seen.insert(identity);
				combined.push_back(identity);
			}
		}
	}
	return combined;
}

// A stream source can still refer to a deleted bouquet. Never recycle its id.
[[nodiscard]] inline QString newBouquetId()
{
	return QUuid::createUuid().toString(QUuid::Id128);
}
