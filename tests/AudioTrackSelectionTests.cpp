#include "AudioTrackSelection.hpp"

#include <cassert>

int main()
{
	const QVector<ChannelStream> streams {
		{
			.pid = 101,
			.streamType = 0x04,
			.kind = QStringLiteral("audio"),
			.description = QStringLiteral("MPEG-2 audio"),
			.language = QStringLiteral("deu")
		},
		{
			.pid = 102,
			.streamType = 0x06,
			.kind = QStringLiteral("audio"),
			.description = QStringLiteral("AC-3 audio"),
			.language = QStringLiteral("eng")
		},
		{
			.pid = 103,
			.streamType = 0x06,
			.kind = QStringLiteral("audio"),
			.description = QStringLiteral("AC-3 audio"),
			.language = QStringLiteral("deu")
		}
	};

	assert(audioCodecKey(streams[0]) == QStringLiteral("mpeg"));
	assert(audioCodecKey(streams[1]) == QStringLiteral("ac3"));
	assert(audioTrackLabel(streams[2]) == QStringLiteral("deu · AC-3"));
	assert(audioPreferenceKeys(streams[2]).contains(
		QStringLiteral("language:deu")));
	assert(audioPreferenceKeys(streams[2]).contains(
		QStringLiteral("codec:ac3")));
	assert(audioPreferenceLabel(QStringLiteral("fallback:any"))
		== QStringLiteral("(Broadcaster preference)"));

	const auto *preferAc3 = selectAudioStream(
		streams,
		{QStringLiteral("codec:ac3"), QStringLiteral("language:deu")});
	assert(preferAc3 != nullptr);
	assert(preferAc3->pid == 102);

	const auto *preferGerman = selectAudioStream(
		streams,
		{QStringLiteral("language:deu"), QStringLiteral("codec:ac3")});
	assert(preferGerman != nullptr);
	assert(preferGerman->pid == 101);

	const auto *broadcasterOrder = selectAudioStream(
		streams,
		{QStringLiteral("fallback:any"), QStringLiteral("codec:ac3")});
	assert(broadcasterOrder != nullptr);
	assert(broadcasterOrder->pid == 101);

	const auto override = audioTrackKey(streams[2]);
	const auto *overridden = selectAudioStream(
		streams,
		{QStringLiteral("language:eng")},
		override);
	assert(overridden != nullptr);
	assert(overridden->pid == 103);

	const auto options = audioTrackOptions(
		streams,
		{QStringLiteral("codec:ac3")},
		{});
	assert(options.size() == 4);
	assert(options.front().toMap().value(QStringLiteral("label")).toString()
		== QStringLiteral("Auto (eng · AC-3)"));
	return 0;
}
