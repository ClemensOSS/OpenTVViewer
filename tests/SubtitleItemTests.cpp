#include "SubtitleItem.hpp"

#include <QColor>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>

#include <cstdlib>
#include <iostream>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
[[noreturn]] void fail(std::string_view message)
{
	std::cerr << "FAIL: " << message << '\n';
	std::exit(EXIT_FAILURE);
}

void require(bool condition, std::string_view message)
{
	if (!condition)
	{
		fail(message);
	}
}

QImage render(
	QImage bitmap,
	SubtitleStyle style,
	std::vector<QRect> bitmapRegions = {})
{
	SubtitleItem item;
	item.setWidth(100);
	item.setHeight(100);
	item.setVideoAspectRatio(1.0);
	item.setStyle(std::move(style));
	SubtitleCue cue;
	cue.bitmap = std::move(bitmap);
	cue.canvasSize = cue.bitmap.size();
	if (bitmapRegions.empty())
	{
		bitmapRegions.push_back(cue.bitmap.rect());
	}
	for (const auto& region : bitmapRegions)
	{
		cue.contentBounds = cue.contentBounds.isNull()
			? region
			: cue.contentBounds.united(region);
	}
	cue.bitmapRegions = std::move(bitmapRegions);
	item.showCue(std::move(cue));
	QImage output {100, 100, QImage::Format_ARGB32};
	output.fill(Qt::transparent);
	QPainter painter {&output};
	item.paint(&painter);
	return output;
}

QImage renderText(
	QString text,
	SubtitleStyle style,
	const QSize& size)
{
	SubtitleItem item;
	item.setWidth(size.width());
	item.setHeight(size.height());
	item.setVideoAspectRatio(
		static_cast<qreal>(size.width()) / size.height());
	item.setStyle(std::move(style));
	SubtitleCue cue;
	cue.type = SubtitleCueType::Text;
	cue.text = std::move(text);
	item.showCue(std::move(cue));
	QImage output {size, QImage::Format_ARGB32};
	output.fill(Qt::transparent);
	QPainter painter {&output};
	item.paint(&painter);
	return output;
}

bool isColor(const QColor& actual, const QColor& expected)
{
	return actual.red() == expected.red()
		&& actual.green() == expected.green()
		&& actual.blue() == expected.blue()
		&& actual.alpha() == expected.alpha();
}

QRect visibleBounds(const QImage& image)
{
	QRect bounds;
	for (auto y = 0; y < image.height(); ++y)
	{
		for (auto x = 0; x < image.width(); ++x)
		{
			if (image.pixelColor(x, y).alpha() < 128)
			{
				continue;
			}
			const QRect pixelBounds {x, y, 1, 1};
			bounds = bounds.isNull()
				? pixelBounds
				: bounds.united(pixelBounds);
		}
	}
	return bounds;
}

void filledBroadcasterBackgroundIsReplaced()
{
	QImage bitmap {10, 10, QImage::Format_ARGB32};
	bitmap.fill(Qt::black);
	for (auto y = 3; y < 7; ++y)
	{
		for (auto x = 3; x < 7; ++x)
		{
			bitmap.setPixelColor(x, y, Qt::white);
		}
	}
	SubtitleStyle style;
	style.textColor = Qt::red;
	style.backgroundColor = Qt::blue;
	style.backgroundOpacity = 100;
	style.backgroundPadding = 10;
	style.overrideBitmapColors = true;
	const auto output = render(std::move(bitmap), style);
	require(
		isColor(output.pixelColor(5, 5), Qt::transparent),
		"transmitted DVB background was not removed");
	require(
		isColor(output.pixelColor(22, 50), Qt::blue),
		"selected DVB background and padding were not rendered");
	require(
		isColor(output.pixelColor(50, 50), Qt::red),
		"DVB glyph did not use the selected text color");
}

QImage twoLineBitmap()
{
	QImage bitmap {10, 10, QImage::Format_ARGB32};
	bitmap.fill(Qt::transparent);
	for (auto x = 2; x < 8; ++x)
	{
		bitmap.setPixelColor(x, 1, Qt::white);
		bitmap.setPixelColor(x, 2, Qt::white);
		bitmap.setPixelColor(x, 7, Qt::white);
		bitmap.setPixelColor(x, 8, Qt::white);
	}
	return bitmap;
}

void separateDvbLineBackgroundsRemainSeparate()
{
	SubtitleStyle style;
	style.textColor = Qt::red;
	style.backgroundColor = Qt::blue;
	style.backgroundOpacity = 100;
	style.backgroundPadding = 10;
	style.separateLineBackgrounds = true;
	style.overrideBitmapColors = true;
	const auto output = render(twoLineBitmap(), style);
	require(
		isColor(output.pixelColor(50, 50), Qt::transparent),
		"separate DVB line backgrounds filled the gap between lines");
}

void backgroundsFromMultipleDvbRegionsAreRemoved()
{
	QImage bitmap {20, 10, QImage::Format_ARGB32};
	bitmap.fill(Qt::transparent);
	for (auto y = 0; y < 10; ++y)
	{
		for (auto x = 0; x < 8; ++x)
		{
			bitmap.setPixelColor(x, y, Qt::black);
			bitmap.setPixelColor(x + 12, y, Qt::darkGreen);
		}
	}
	for (auto y = 3; y < 7; ++y)
	{
		for (auto x = 2; x < 6; ++x)
		{
			bitmap.setPixelColor(x, y, Qt::white);
			bitmap.setPixelColor(x + 12, y, Qt::yellow);
		}
	}
	SubtitleStyle style;
	style.textColor = Qt::red;
	style.backgroundOpacity = 0;
	style.overrideBitmapColors = true;
	const auto output = render(
		std::move(bitmap),
		style,
		{QRect {0, 0, 8, 10}, QRect {12, 0, 8, 10}});
	require(
		isColor(output.pixelColor(5, 5), Qt::transparent)
			&& isColor(output.pixelColor(65, 5), Qt::transparent),
		"one or more transmitted DVB region backgrounds remained");
	require(
		isColor(output.pixelColor(20, 50), Qt::red)
			&& isColor(output.pixelColor(80, 50), Qt::red),
		"DVB glyphs from multiple regions were not recolored");
}

void overlappingDvbBackgroundsApplyOpacityOnce()
{
	SubtitleStyle style;
	style.textColor = Qt::red;
	style.backgroundColor = Qt::blue;
	style.backgroundOpacity = 50;
	style.backgroundPadding = 24;
	style.separateLineBackgrounds = true;
	style.overrideBitmapColors = true;
	const auto output = render(twoLineBitmap(), style);
	const auto overlap = output.pixelColor(50, 50);
	require(
		overlap.blue() == 255 && overlap.alpha() == 128,
		"overlapping DVB backgrounds accumulated opacity");
}

void dvbBitmapSizeScalesAroundItsCenter()
{
	QImage bitmap {10, 10, QImage::Format_ARGB32};
	bitmap.fill(Qt::transparent);
	for (auto y = 4; y < 6; ++y)
	{
		for (auto x = 4; x < 6; ++x)
		{
			bitmap.setPixelColor(x, y, Qt::white);
		}
	}
	SubtitleStyle normalStyle;
	normalStyle.textColor = Qt::red;
	normalStyle.backgroundOpacity = 0;
	normalStyle.overrideBitmapColors = true;
	const auto normal = render(bitmap, normalStyle);
	auto largeStyle = normalStyle;
	largeStyle.bitmapSizePercent = 200;
	const auto large = render(std::move(bitmap), largeStyle);
	require(
		normal.pixelColor(35, 50).alpha() < 30
			&& large.pixelColor(35, 50).alpha() > 180,
		"DVB bitmap size did not scale around its centre");
}

void dvbHeightUsesScaledContentBounds()
{
	QImage bitmap {10, 10, QImage::Format_ARGB32};
	bitmap.fill(Qt::transparent);
	for (auto y = 4; y < 6; ++y)
	{
		for (auto x = 4; x < 6; ++x)
		{
			bitmap.setPixelColor(x, y, Qt::white);
		}
	}
	SubtitleStyle bottomStyle;
	bottomStyle.bitmapSizePercent = 50;
	bottomStyle.heightPercent = 0;
	bottomStyle.overrideBitmapPosition = true;
	const auto bottom = render(
		bitmap,
		bottomStyle);
	auto topStyle = bottomStyle;
	topStyle.heightPercent = 100;
	const auto top = render(
		std::move(bitmap),
		topStyle);
	require(
		visibleBounds(bottom) == QRect {45, 90, 10, 10},
		"0% DVB height did not align scaled content with the bottom edge");
	require(
		visibleBounds(top) == QRect {45, 0, 10, 10},
		"100% DVB height did not align scaled content with the top edge");
}

void overriddenDvbHeightUsesFinalVisibleBounds()
{
	QImage bitmap {10, 10, QImage::Format_ARGB32};
	bitmap.fill(Qt::black);
	for (auto y = 3; y < 7; ++y)
	{
		for (auto x = 3; x < 7; ++x)
		{
			bitmap.setPixelColor(x, y, Qt::white);
		}
	}
	SubtitleStyle style;
	style.textColor = Qt::red;
	style.backgroundColor = Qt::blue;
	style.backgroundOpacity = 100;
	style.backgroundPadding = 5;
	style.bitmapSizePercent = 50;
	style.heightPercent = 0;
	style.overrideBitmapPosition = true;
	style.overrideBitmapColors = true;
	const auto output = render(std::move(bitmap), style);
	require(
		visibleBounds(output) == QRect {35, 70, 30, 30},
		"overridden DVB height did not align the final background with the bottom edge");
}

void textSubtitleScalingTracksVideoHeight()
{
	SubtitleStyle scaledStyle;
	scaledStyle.textSizePixels = 72;
	scaledStyle.backgroundOpacity = 0;
	scaledStyle.heightPercent = 50;
	const auto smallScaled = renderText(
		QStringLiteral("Subtitle"),
		scaledStyle,
		{400, 200});
	const auto largeScaled = renderText(
		QStringLiteral("Subtitle"),
		scaledStyle,
		{800, 400});
	auto fixedStyle = scaledStyle;
	fixedStyle.scaleTextWithVideo = false;
	const auto smallFixed = renderText(
		QStringLiteral("Subtitle"),
		fixedStyle,
		{400, 200});
	const auto largeFixed = renderText(
		QStringLiteral("Subtitle"),
		fixedStyle,
		{800, 400});
	const auto smallScaledHeight = visibleBounds(smallScaled).height();
	const auto largeScaledHeight = visibleBounds(largeScaled).height();
	require(
		std::abs(largeScaledHeight - 2 * smallScaledHeight) <= 3,
		"scaled text subtitle size did not track video height");
	require(
		std::abs(
			visibleBounds(largeFixed).height()
				- visibleBounds(smallFixed).height()) <= 2,
		"fixed text subtitle size changed with video height");
}

void explicitTextRowsRemainSeparate()
{
	SubtitleStyle style;
	style.textSizePixels = 48;
	style.scaleTextWithVideo = false;
	style.backgroundOpacity = 0;
	style.heightPercent = 50;
	const auto singleLine = renderText(
		QStringLiteral("nochdie"),
		style,
		{400, 200});
	const auto separateRows = renderText(
		QStringLiteral("noch\ndie"),
		style,
		{400, 200});
	require(
		visibleBounds(separateRows).height()
			> visibleBounds(singleLine).height() * 3 / 2,
		"explicit subtitle row break collapsed without spacing");
}
}

int main(int argumentCount, char *arguments[])
{
	QGuiApplication application {argumentCount, arguments};
	filledBroadcasterBackgroundIsReplaced();
	separateDvbLineBackgroundsRemainSeparate();
	backgroundsFromMultipleDvbRegionsAreRemoved();
	overlappingDvbBackgroundsApplyOpacityOnce();
	dvbBitmapSizeScalesAroundItsCenter();
	dvbHeightUsesScaledContentBounds();
	overriddenDvbHeightUsesFinalVisibleBounds();
	textSubtitleScalingTracksVideoHeight();
	explicitTextRowsRemainSeparate();
	return EXIT_SUCCESS;
}
