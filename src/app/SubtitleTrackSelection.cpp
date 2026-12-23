#include "SubtitleTrackSelection.hpp"

#include <QCoreApplication>

#include <algorithm>
#include <limits>

namespace
{
	[[nodiscard]] QString normalized(QString value)
	{
		return value.trimmed().toLower();
	}

	[[nodiscard]] QString translate(const char *text)
	{
		return QCoreApplication::translate("SubtitleTrackSelection", text);
	}

	[[nodiscard]] bool hardOfHearing(const ChannelStream& stream)
	{
		return (isDvbSubtitleStream(stream)
				&& stream.subtitleType >= 0x20
				&& stream.subtitleType <= 0x24)
			|| (isTeletextSubtitleStream(stream)
				&& stream.teletextType == 0x05);
	}

	[[nodiscard]] QString streamFormat(const ChannelStream& stream)
	{
		if (isDvbSubtitleStream(stream))
		{
			return QStringLiteral("dvb");
		}
		if (isTeletextSubtitleStream(stream))
		{
			return QStringLiteral("teletext");
		}
		return {};
	}

	[[nodiscard]] int teletextPageNumber(int magazine, int page)
	{
		magazine = magazine == 0 ? 8 : magazine;
		return magazine * 100
			+ ((page >> 4) & 0x0f) * 10
			+ (page & 0x0f);
	}
}

bool isDvbSubtitleStream(const ChannelStream& stream)
{
	return stream.kind.compare(
		QStringLiteral("subtitle"),
		Qt::CaseInsensitive) == 0;
}

bool isTeletextSubtitleStream(const ChannelStream& stream)
{
	return stream.kind.compare(
		QStringLiteral("teletext"),
		Qt::CaseInsensitive) == 0
		&& (stream.teletextType == 0x02 || stream.teletextType == 0x05);
}

QString subtitleTrackLabel(const ChannelStream& stream)
{
	QStringList parts;
	const auto language = normalized(stream.language);
	if (!language.isEmpty())
	{
		parts.push_back(language);
	}
	if (isTeletextSubtitleStream(stream))
	{
		parts.push_back(translate("Teletext subtitles"));
		parts.push_back(translate("page %1").arg(teletextPageNumber(
			stream.teletextMagazine,
			stream.teletextPage)));
	}
	else if (isDvbSubtitleStream(stream))
	{
		parts.push_back(translate("DVB subtitles"));
	}
	else
	{
		return {};
	}
	if (hardOfHearing(stream))
	{
		parts.push_back(translate("hard of hearing"));
	}
	return parts.join(QStringLiteral(" · "));
}

SubtitlePreference subtitlePreferenceForStream(const ChannelStream& stream)
{
	return {
		.format = streamFormat(stream),
		.language = normalized(stream.language),
		.hardOfHearing = hardOfHearing(stream),
		.pid = stream.pid,
		.subtitleType = stream.subtitleType,
		.compositionPageId = stream.compositionPageId,
		.ancillaryPageId = stream.ancillaryPageId,
		.teletextType = stream.teletextType,
		.teletextMagazine = stream.teletextMagazine,
		.teletextPage = stream.teletextPage
	};
}

QString subtitlePreferenceLabel(const SubtitlePreference& preference)
{
	if (preference.format == QStringLiteral("off"))
	{
		return translate("Off");
	}
	QStringList parts;
	if (!preference.language.isEmpty())
	{
		parts.push_back(preference.language);
	}
	parts.push_back(preference.format == QStringLiteral("teletext")
		? translate("Teletext subtitles")
		: translate("DVB subtitles"));
	if (preference.format == QStringLiteral("teletext"))
	{
		parts.push_back(translate("page %1").arg(teletextPageNumber(
			preference.teletextMagazine,
			preference.teletextPage)));
	}
	if (preference.hardOfHearing)
	{
		parts.push_back(translate("hard of hearing"));
	}
	return parts.join(QStringLiteral(" · "));
}

const ChannelStream *selectPreferredSubtitleStream(
	const QVector<ChannelStream>& streams,
	const QString& preferenceMode)
{
	if (preferenceMode == QStringLiteral("off"))
	{
		return nullptr;
	}
	const auto preferTeletext =
		preferenceMode == QStringLiteral("preferTeletext");
	const auto primary = std::ranges::find_if(
		streams,
		[preferTeletext](const ChannelStream& stream)
		{
			return preferTeletext
				? isTeletextSubtitleStream(stream)
				: isDvbSubtitleStream(stream);
		});
	if (primary != streams.end())
	{
		return &*primary;
	}
	const auto fallback = std::ranges::find_if(
		streams,
		[preferTeletext](const ChannelStream& stream)
		{
			return preferTeletext
				? isDvbSubtitleStream(stream)
				: isTeletextSubtitleStream(stream);
		});
	return fallback == streams.end() ? nullptr : &*fallback;
}

const ChannelStream *selectRememberedSubtitleStream(
	const QVector<ChannelStream>& streams,
	const SubtitlePreference& preference)
{
	if (preference.format == QStringLiteral("off"))
	{
		return nullptr;
	}
	const ChannelStream *best {};
	auto bestScore = std::numeric_limits<int>::min();
	for (const auto& stream : streams)
	{
		if (streamFormat(stream) != preference.format
			|| hardOfHearing(stream) != preference.hardOfHearing
			|| (!preference.language.isEmpty()
				&& normalized(stream.language) != preference.language))
		{
			continue;
		}
		auto score = stream.pid == preference.pid ? 100 : 0;
		if (preference.format == QStringLiteral("teletext"))
		{
			score += stream.teletextMagazine == preference.teletextMagazine
				&& stream.teletextPage == preference.teletextPage
				? 50
				: 0;
		}
		else
		{
			score += stream.compositionPageId == preference.compositionPageId
				&& stream.ancillaryPageId == preference.ancillaryPageId
				? 50
				: 0;
		}
		if (score > bestScore)
		{
			best = &stream;
			bestScore = score;
		}
	}
	return best;
}
