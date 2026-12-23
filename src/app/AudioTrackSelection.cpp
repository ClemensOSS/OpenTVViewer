#include "AudioTrackSelection.hpp"

#include <QCoreApplication>
#include <QSet>
#include <QVariantMap>

#include <algorithm>

namespace
{
	[[nodiscard]] QString normalized(QString value)
	{
		return value.trimmed().toLower();
	}

	[[nodiscard]] QString translate(const char *text)
	{
		return QCoreApplication::translate("AudioTrackSelection", text);
	}

	[[nodiscard]] bool isAudio(const ChannelStream& stream)
	{
		return stream.kind.compare(
			QStringLiteral("audio"),
			Qt::CaseInsensitive) == 0;
	}

	[[nodiscard]] QString codecKeyFromDescription(const QString& description)
	{
		const auto value = normalized(description);
		if (value.contains(QStringLiteral("e-ac-3"))
			|| value.contains(QStringLiteral("eac3")))
		{
			return QStringLiteral("eac3");
		}
		if (value.contains(QStringLiteral("ac-3"))
			|| value.contains(QStringLiteral("ac3")))
		{
			return QStringLiteral("ac3");
		}
		if (value.contains(QStringLiteral("aac")))
		{
			return QStringLiteral("aac");
		}
		if (value.contains(QStringLiteral("dts")))
		{
			return QStringLiteral("dts");
		}
		if (value.contains(QStringLiteral("mpeg")))
		{
			return QStringLiteral("mpeg");
		}
		return {};
	}

	[[nodiscard]] QString codecLabel(const QString& key)
	{
		if (key == QStringLiteral("ac3"))
		{
			return QStringLiteral("AC-3");
		}
		if (key == QStringLiteral("eac3"))
		{
			return QStringLiteral("E-AC-3");
		}
		if (key == QStringLiteral("aac"))
		{
			return QStringLiteral("AAC");
		}
		if (key == QStringLiteral("dts"))
		{
			return QStringLiteral("DTS");
		}
		if (key == QStringLiteral("mpeg"))
		{
			return QStringLiteral("MPEG audio");
		}
		return key.toUpper();
	}
}

QString audioCodecKey(const ChannelStream& stream)
{
	const auto describedCodec = codecKeyFromDescription(stream.description);
	if (!describedCodec.isEmpty())
	{
		return describedCodec;
	}
	switch (stream.streamType)
	{
		case 0x03:
		case 0x04:
			return QStringLiteral("mpeg");
		case 0x0f:
		case 0x11:
			return QStringLiteral("aac");
		case 0x81:
			return QStringLiteral("ac3");
		case 0x87:
			return QStringLiteral("eac3");
		default:
			return QStringLiteral("type-%1").arg(
				stream.streamType,
				2,
				16,
				QLatin1Char {'0'});
	}
}

QString audioCodecLabel(const ChannelStream& stream)
{
	const auto key = audioCodecKey(stream);
	if (key.startsWith(QStringLiteral("type-")))
	{
		const auto description = stream.description.trimmed();
		return description.isEmpty()
			? translate("Stream type 0x%1").arg(
				stream.streamType,
				2,
				16,
				QLatin1Char {'0'})
			: description;
	}
	return codecLabel(key);
}

QString audioTrackKey(const ChannelStream& stream)
{
	return QStringLiteral("%1\x1f%2")
		.arg(
			normalized(stream.language),
			audioCodecKey(stream));
}

QString audioTrackLabel(const ChannelStream& stream)
{
	QStringList parts;
	const auto language = stream.language.trimmed();
	if (!language.isEmpty())
	{
		parts.push_back(language.toLower());
	}
	parts.push_back(audioCodecLabel(stream));
	return parts.join(QStringLiteral(" · "));
}

QStringList audioPreferenceKeys(const ChannelStream& stream)
{
	if (!isAudio(stream))
	{
		return {};
	}
	QStringList keys;
	const auto language = normalized(stream.language);
	if (!language.isEmpty())
	{
		keys.push_back(QStringLiteral("language:%1").arg(language));
	}
	keys.push_back(QStringLiteral("codec:%1").arg(audioCodecKey(stream)));
	return keys;
}

QString audioPreferenceLabel(const QString& key)
{
	if (key == QStringLiteral("fallback:any"))
	{
		return translate("(Broadcaster preference)");
	}
	const auto separator = key.indexOf(QLatin1Char {':'});
	if (separator < 0)
	{
		return key;
	}
	const auto category = key.left(separator);
	const auto value = key.mid(separator + 1);
	return category == QStringLiteral("codec")
		? codecLabel(value)
		: value;
}

QString audioPreferenceCategory(const QString& key)
{
	if (key == QStringLiteral("fallback:any"))
	{
		return translate("Fallback");
	}
	if (key.startsWith(QStringLiteral("language:")))
	{
		return translate("Language");
	}
	if (key.startsWith(QStringLiteral("codec:")))
	{
		return translate("Format");
	}
	return translate("Other");
}

bool audioStreamMatchesPreference(
	const ChannelStream& stream,
	const QString& preference)
{
	return audioPreferenceKeys(stream).contains(preference);
}

const ChannelStream *selectAudioStream(
	const QVector<ChannelStream>& streams,
	const QStringList& preferences,
	const QString& channelOverride)
{
	if (!channelOverride.isEmpty())
	{
		const auto overridden = std::ranges::find_if(
			streams,
			[&channelOverride](const ChannelStream& stream)
			{
				return isAudio(stream)
					&& audioTrackKey(stream) == channelOverride;
			});
		if (overridden != streams.end())
		{
			return &*overridden;
		}
	}

	for (const auto& preference : preferences)
	{
		if (preference == QStringLiteral("fallback:any"))
		{
			break;
		}
		const auto preferred = std::ranges::find_if(
			streams,
			[&preference](const ChannelStream& stream)
			{
				return isAudio(stream)
					&& audioStreamMatchesPreference(stream, preference);
			});
		if (preferred != streams.end())
		{
			return &*preferred;
		}
	}

	const auto firstAudio = std::ranges::find_if(streams, isAudio);
	return firstAudio == streams.end() ? nullptr : &*firstAudio;
}

QVariantList audioTrackOptions(
	const QVector<ChannelStream>& streams,
	const QStringList& preferences,
	const QString& channelOverride)
{
	const auto *automatic = selectAudioStream(streams, preferences);
	QVariantList options {
		QVariantMap {
			{QStringLiteral("value"), QString {}},
			{QStringLiteral("label"), automatic == nullptr
				? translate("Auto (unknown)")
				: translate("Auto (%1)").arg(audioTrackLabel(*automatic))}
		}
	};
	QSet<QString> seenKeys;
	for (const auto& stream : streams)
	{
		if (!isAudio(stream))
		{
			continue;
		}
		const auto key = audioTrackKey(stream);
		if (seenKeys.contains(key))
		{
			continue;
		}
		seenKeys.insert(key);
		options.push_back(QVariantMap {
			{QStringLiteral("value"), key},
			{QStringLiteral("label"), audioTrackLabel(stream)}
		});
	}
	if (!channelOverride.isEmpty() && !seenKeys.contains(channelOverride))
	{
		const auto automaticLabel =
			options.front().toMap().value(QStringLiteral("label")).toString();
		options.push_back(QVariantMap {
			{QStringLiteral("value"), channelOverride},
			{QStringLiteral("label"),
				translate("Unavailable override · %1").arg(automaticLabel)}
		});
	}
	return options;
}
