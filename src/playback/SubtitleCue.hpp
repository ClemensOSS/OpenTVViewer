#pragma once

#include <QColor>
#include <QImage>
#include <QRect>
#include <QSize>
#include <QString>

#include <cstdint>
#include <optional>
#include <vector>

enum class SubtitleCueType
{
	Bitmap,
	Text
};

struct SubtitleCue
{
	SubtitleCueType type {SubtitleCueType::Bitmap};
	QImage bitmap;
	QSize canvasSize;
	QRect contentBounds;
	std::vector<QRect> bitmapRegions;
	QString text;
	int teletextPage {};
	std::int64_t presentationTimestampMicroseconds {};
	int startMilliseconds {};
	int durationMilliseconds {};
};

[[nodiscard]] inline std::int64_t subtitleCueStartTimestampMicroseconds(
	const SubtitleCue& cue)
{
	return cue.presentationTimestampMicroseconds
		+ static_cast<std::int64_t>(cue.startMilliseconds) * 1000;
}

[[nodiscard]] inline bool subtitleCueHasVisibleContent(const SubtitleCue& cue)
{
	return cue.type == SubtitleCueType::Text
		? !cue.text.isEmpty()
		: !cue.bitmap.isNull() && !cue.contentBounds.isEmpty();
}

[[nodiscard]] inline bool prepareSubtitleCueForImmediateDisplay(
	SubtitleCue& cue,
	std::optional<std::int64_t> currentTimestampMicroseconds)
{
	if (!subtitleCueHasVisibleContent(cue))
	{
		return false;
	}
	if (currentTimestampMicroseconds
		&& cue.durationMilliseconds > 0
		&& cue.presentationTimestampMicroseconds > 0)
	{
		const auto cueEnd = subtitleCueStartTimestampMicroseconds(cue)
			+ static_cast<std::int64_t>(cue.durationMilliseconds) * 1000;
		if (cueEnd <= *currentTimestampMicroseconds)
		{
			return false;
		}
		cue.durationMilliseconds = static_cast<int>(
			(cueEnd - *currentTimestampMicroseconds) / 1000);
	}
	cue.startMilliseconds = 0;
	return true;
}

struct SubtitleStyle
{
	QString fontFamily;
	int textSizePixels {24};
	bool scaleTextWithVideo {true};
	QColor textColor {Qt::white};
	int textOpacity {100};
	QColor backgroundColor {Qt::black};
	int backgroundOpacity {70};
	int backgroundPadding {6};
	int lineSpacing {};
	bool separateLineBackgrounds {};
	int heightPercent {10};
	int bitmapSizePercent {100};
	bool overrideBitmapPosition {};
	bool overrideBitmapColors {};
};
