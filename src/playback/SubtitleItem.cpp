#include "SubtitleItem.hpp"

#include <QFont>
#include <QHash>
#include <QPainter>
#include <QPainterPath>
#include <QTextLayout>
#include <QTextOption>
#include <QThread>
#include <QTimer>

#include <algorithm>
#include <memory>
#include <utility>
#include <vector>

namespace
{
constexpr qreal ReferenceVideoHeight = 1080.0;

struct AccessibleBitmap
{
	QImage image;
	std::vector<QRect> lineBounds;
};

struct TextLayoutGroup
{
	std::vector<std::unique_ptr<QTextLayout>> paragraphs;
	qreal height {};
	int lineCount {};
};

TextLayoutGroup layoutSubtitleText(
	const QString& text,
	const QFont& font,
	qreal maximumWidth,
	int lineSpacing)
{
	TextLayoutGroup result;
	QTextOption textOption;
	textOption.setWrapMode(QTextOption::WordWrap);
	for (const auto& paragraph : text.split(QLatin1Char {'\n'}))
	{
		if (paragraph.isEmpty())
		{
			continue;
		}
		auto textLayout = std::make_unique<QTextLayout>(paragraph, font);
		textLayout->setTextOption(textOption);
		textLayout->beginLayout();
		while (true)
		{
			auto line = textLayout->createLine();
			if (!line.isValid())
			{
				break;
			}
			line.setLineWidth(maximumWidth);
			if (result.lineCount > 0)
			{
				result.height += lineSpacing;
			}
			const auto lineX = std::max(
				0.0,
				(maximumWidth - line.naturalTextWidth()) / 2.0);
			line.setPosition({lineX, result.height});
			result.height += line.height();
			++result.lineCount;
		}
		textLayout->endLayout();
		result.paragraphs.push_back(std::move(textLayout));
	}
	return result;
}

QRect visiblePixelBounds(const QImage& image, const QRect& searchBounds)
{
	const auto bounds = searchBounds.intersected(image.rect());
	QRect result;
	for (auto y = bounds.top(); y <= bounds.bottom(); ++y)
	{
		const auto *line = reinterpret_cast<const QRgb *>(
			image.constScanLine(y));
		for (auto x = bounds.left(); x <= bounds.right(); ++x)
		{
			if (qAlpha(line[x]) == 0)
			{
				continue;
			}
			const QRect pixelBounds {x, y, 1, 1};
			result = result.isNull()
				? pixelBounds
				: result.united(pixelBounds);
		}
	}
	return result;
}

void drawSubtitleBackground(
	QPainter *painter,
	const std::vector<QRectF>& lineBounds,
	const SubtitleStyle& style)
{
	if (lineBounds.empty())
	{
		return;
	}
	const auto padding = static_cast<qreal>(style.backgroundPadding);
	const auto cornerRadius = std::min(6.0, padding);
	QPainterPath path;
	path.setFillRule(Qt::WindingFill);
	if (style.separateLineBackgrounds)
	{
		for (const auto& bounds : lineBounds)
		{
			path.addRoundedRect(
				bounds.adjusted(-padding, -padding, padding, padding),
				cornerRadius,
				cornerRadius);
		}
	}
	else
	{
		auto combinedBounds = lineBounds.front();
		for (auto index = std::size_t {1}; index < lineBounds.size(); ++index)
		{
			combinedBounds = combinedBounds.united(lineBounds[index]);
		}
		path.addRoundedRect(
			combinedBounds.adjusted(-padding, -padding, padding, padding),
			cornerRadius,
			cornerRadius);
	}
	QColor backgroundColor {style.backgroundColor};
	backgroundColor.setAlphaF(style.backgroundOpacity / 100.0);
	painter->fillPath(path, backgroundColor);
}

AccessibleBitmap createAccessibleBitmap(
	const SubtitleCue& cue,
	const SubtitleStyle& style)
{
	AccessibleBitmap result {
		.image = cue.bitmap.convertToFormat(QImage::Format_ARGB32),
		.lineBounds = {}
	};
	const auto contentBounds = cue.contentBounds.intersected(
		result.image.rect());
	const auto regions = cue.bitmapRegions.empty()
		? std::vector<QRect> {contentBounds}
		: cue.bitmapRegions;
	for (const auto& sourceRegion : regions)
	{
		const auto region = sourceRegion.intersected(result.image.rect());
		if (region.isEmpty())
		{
			continue;
		}
		QHash<QRgb, int> opaqueColorCounts;
		QRect visibleBounds;
		for (auto y = region.top(); y <= region.bottom(); ++y)
		{
			const auto *line = reinterpret_cast<const QRgb *>(
				result.image.constScanLine(y));
			for (auto x = region.left(); x <= region.right(); ++x)
			{
				if (qAlpha(line[x]) == 0)
				{
					continue;
				}
				++opaqueColorCounts[line[x]];
				const QRect pixelBounds {x, y, 1, 1};
				visibleBounds = visibleBounds.isNull()
					? pixelBounds
					: visibleBounds.united(pixelBounds);
			}
		}
		if (opaqueColorCounts.size() < 2 || visibleBounds.isEmpty())
		{
			continue;
		}
		QHash<QRgb, int> edgeColorCounts;
		auto edgePixelCount = 0;
		auto addEdgePixel = [&](int x, int y)
		{
			const auto *line = reinterpret_cast<const QRgb *>(
				result.image.constScanLine(y));
			if (qAlpha(line[x]) == 0)
			{
				return;
			}
			++edgeColorCounts[line[x]];
			++edgePixelCount;
		};
		for (auto x = visibleBounds.left(); x <= visibleBounds.right(); ++x)
		{
			addEdgePixel(x, visibleBounds.top());
			if (visibleBounds.height() > 1)
			{
				addEdgePixel(x, visibleBounds.bottom());
			}
		}
		for (auto y = visibleBounds.top() + 1;
			y < visibleBounds.bottom();
			++y)
		{
			addEdgePixel(visibleBounds.left(), y);
			if (visibleBounds.width() > 1)
			{
				addEdgePixel(visibleBounds.right(), y);
			}
		}
		QRgb backgroundColor {};
		auto backgroundColorCount = 0;
		for (auto iterator = edgeColorCounts.cbegin();
			iterator != edgeColorCounts.cend();
			++iterator)
		{
			if (iterator.value() > backgroundColorCount)
			{
				backgroundColor = iterator.key();
				backgroundColorCount = iterator.value();
			}
		}
		if (qAlpha(backgroundColor) == 0
			|| backgroundColorCount * 100 < edgePixelCount * 40)
		{
			continue;
		}
		for (auto y = region.top(); y <= region.bottom(); ++y)
		{
			auto *line = reinterpret_cast<QRgb *>(result.image.scanLine(y));
			for (auto x = region.left(); x <= region.right(); ++x)
			{
				if (line[x] == backgroundColor)
				{
					line[x] = qRgba(0, 0, 0, 0);
				}
			}
		}
	}
	auto textColor = style.textColor;
	textColor.setAlphaF(style.textOpacity / 100.0);
	for (auto y = contentBounds.top(); y <= contentBounds.bottom(); ++y)
	{
		auto *line = reinterpret_cast<QRgb *>(result.image.scanLine(y));
		for (auto x = contentBounds.left(); x <= contentBounds.right(); ++x)
		{
			const auto pixel = line[x];
			if (qAlpha(pixel) == 0)
			{
				continue;
			}
			line[x] = qRgba(
				textColor.red(),
				textColor.green(),
				textColor.blue(),
				qAlpha(pixel) * textColor.alpha() / 255);
		}
	}

	auto lineTop = -1;
	auto lineBottom = -1;
	auto lineLeft = contentBounds.right() + 1;
	auto lineRight = contentBounds.left() - 1;
	auto emptyRowCount = 0;
	auto finishLine = [&]()
	{
		if (lineTop < 0)
		{
			return;
		}
		result.lineBounds.emplace_back(
			lineLeft,
			lineTop,
			lineRight - lineLeft + 1,
			lineBottom - lineTop + 1);
		lineTop = -1;
		lineBottom = -1;
		lineLeft = contentBounds.right() + 1;
		lineRight = contentBounds.left() - 1;
		emptyRowCount = 0;
	};
	for (auto y = contentBounds.top(); y <= contentBounds.bottom(); ++y)
	{
		const auto *line = reinterpret_cast<const QRgb *>(
			result.image.constScanLine(y));
		auto rowLeft = contentBounds.right() + 1;
		auto rowRight = contentBounds.left() - 1;
		for (auto x = contentBounds.left(); x <= contentBounds.right(); ++x)
		{
			if (qAlpha(line[x]) == 0)
			{
				continue;
			}
			rowLeft = std::min(rowLeft, x);
			rowRight = std::max(rowRight, x);
		}
		if (rowRight < rowLeft)
		{
			if (lineTop >= 0 && ++emptyRowCount > 2)
			{
				finishLine();
			}
			continue;
		}
		emptyRowCount = 0;
		if (lineTop < 0)
		{
			lineTop = y;
		}
		lineBottom = y;
		lineLeft = std::min(lineLeft, rowLeft);
		lineRight = std::max(lineRight, rowRight);
	}
	finishLine();
	return result;
}
}

SubtitleItem::SubtitleItem(QQuickItem *parent)
	: QQuickPaintedItem(parent)
{
	setAntialiasing(true);
	setAcceptedMouseButtons(Qt::NoButton);
}

void SubtitleItem::paint(QPainter *painter)
{
	if (!_visibleCue)
	{
		return;
	}
	painter->setRenderHint(QPainter::Antialiasing);
	painter->setRenderHint(QPainter::SmoothPixmapTransform);

	if (_cue.type == SubtitleCueType::Text)
	{
		if (_cue.text.isEmpty())
		{
			return;
		}
		const auto target = videoRect();
		auto renderStyle = _style;
		if (renderStyle.scaleTextWithVideo)
		{
			const auto scale = target.height() / ReferenceVideoHeight;
			renderStyle.textSizePixels = std::max(
				1,
				qRound(renderStyle.textSizePixels * scale));
			renderStyle.backgroundPadding = std::max(
				0,
				qRound(renderStyle.backgroundPadding * scale));
			renderStyle.lineSpacing = qRound(
				renderStyle.lineSpacing * scale);
		}
		QFont font {renderStyle.fontFamily};
		if (renderStyle.fontFamily.isEmpty())
		{
			font = QFont {};
		}
		font.setPixelSize(renderStyle.textSizePixels);
		font.setWeight(QFont::DemiBold);
		painter->setFont(font);
		const auto padding = static_cast<qreal>(
			renderStyle.backgroundPadding);
		const auto horizontalMargin = target.width() * 0.08 + padding;
		const auto maximumWidth = std::max(
			1.0,
			target.width() - 2.0 * horizontalMargin);
		auto textLayouts = layoutSubtitleText(
			_cue.text,
			font,
			maximumWidth,
			renderStyle.lineSpacing);
		const auto topY = target.top() + padding;
		const auto bottomY = target.bottom() - padding - textLayouts.height;
		const auto heightRatio = renderStyle.heightPercent / 100.0;
		const auto textY = bottomY + (topY - bottomY) * heightRatio;
		const QPointF textOrigin {target.left() + horizontalMargin, textY};
		std::vector<QRectF> lineBounds;
		lineBounds.reserve(static_cast<std::size_t>(textLayouts.lineCount));
		for (const auto& textLayout : textLayouts.paragraphs)
		{
			for (auto index = 0; index < textLayout->lineCount(); ++index)
			{
				lineBounds.push_back(textLayout->lineAt(index)
					.naturalTextRect().translated(textOrigin));
			}
		}
		drawSubtitleBackground(painter, lineBounds, renderStyle);
		auto textColor = renderStyle.textColor;
		textColor.setAlphaF(renderStyle.textOpacity / 100.0);
		painter->setPen(textColor);
		for (const auto& textLayout : textLayouts.paragraphs)
		{
			textLayout->draw(painter, textOrigin);
		}
		return;
	}

	if (_cue.bitmap.isNull() || !_cue.canvasSize.isValid())
	{
		return;
	}
	const auto target = videoRect();
	AccessibleBitmap accessibleBitmap;
	QRect visibleContentBounds;
	if (_style.overrideBitmapColors)
	{
		accessibleBitmap = createAccessibleBitmap(_cue, _style);
		for (const auto& lineBounds : accessibleBitmap.lineBounds)
		{
			visibleContentBounds = visibleContentBounds.isNull()
				? lineBounds
				: visibleContentBounds.united(lineBounds);
		}
	}
	else
	{
		visibleContentBounds = visiblePixelBounds(
			_cue.bitmap,
			_cue.contentBounds);
	}
	if (visibleContentBounds.isEmpty())
	{
		visibleContentBounds = _cue.contentBounds;
	}
	auto positionedTarget = target;
	if (_style.bitmapSizePercent != 100)
	{
		const auto contentCenter = mappedRect(
			_cue.contentBounds,
			_cue.canvasSize,
			positionedTarget).center();
		const auto scale = _style.bitmapSizePercent / 100.0;
		const auto scaledWidth = positionedTarget.width() * scale;
		const auto scaledHeight = positionedTarget.height() * scale;
		const auto normalizedContentCenterX =
			(_cue.contentBounds.left() + _cue.contentBounds.width() / 2.0)
				/ _cue.canvasSize.width();
		const auto normalizedContentCenterY =
			(_cue.contentBounds.top() + _cue.contentBounds.height() / 2.0)
				/ _cue.canvasSize.height();
		positionedTarget = {
			contentCenter.x() - normalizedContentCenterX * scaledWidth,
			contentCenter.y() - normalizedContentCenterY * scaledHeight,
			scaledWidth,
			 scaledHeight
		};
	}
	if (_style.overrideBitmapPosition)
	{
		const auto mappedContent = mappedRect(
			visibleContentBounds,
			_cue.canvasSize,
			positionedTarget);
		auto positionedContent = mappedContent;
		if (_style.overrideBitmapColors)
		{
			const auto padding = static_cast<qreal>(
				_style.backgroundPadding);
			positionedContent.adjust(
				-padding,
				-padding,
				padding,
				padding);
		}
		const auto contentX =
			target.center().x() - positionedContent.width() / 2.0;
		const auto topY = target.top();
		const auto bottomY = target.bottom() - positionedContent.height();
		const auto heightRatio = _style.heightPercent / 100.0;
		const auto contentY = bottomY + (topY - bottomY) * heightRatio;
		const QPointF bitmapOffset {
			contentX - positionedContent.left(),
			contentY - positionedContent.top()
		};
		positionedTarget.translate(bitmapOffset);
	}
	if (!_style.overrideBitmapColors)
	{
		painter->drawImage(positionedTarget, _cue.bitmap);
		return;
	}
	std::vector<QRectF> mappedLineBounds;
	mappedLineBounds.reserve(accessibleBitmap.lineBounds.size());
	for (const auto& lineBounds : accessibleBitmap.lineBounds)
	{
		mappedLineBounds.push_back(mappedRect(
			lineBounds,
			_cue.canvasSize,
			positionedTarget));
	}
	drawSubtitleBackground(painter, mappedLineBounds, _style);
	painter->drawImage(positionedTarget, accessibleBitmap.image);
}

void SubtitleItem::setStyle(SubtitleStyle style)
{
	_style = std::move(style);
	update();
}

void SubtitleItem::setVideoAspectRatio(qreal aspectRatio)
{
	if (aspectRatio <= 0.0 || qFuzzyCompare(_videoAspectRatio, aspectRatio))
	{
		return;
	}
	_videoAspectRatio = aspectRatio;
	update();
}

void SubtitleItem::showCue(SubtitleCue cue)
{
	if (QThread::currentThread() != thread())
	{
		QMetaObject::invokeMethod(
			this,
			[this, cue = std::move(cue)]() mutable
			{
				showCue(std::move(cue));
			},
			Qt::QueuedConnection);
		return;
	}
	_cue = std::move(cue);
	_visibleCue = subtitleCueHasVisibleContent(_cue);
	const auto revision = ++_cueRevision;
	update();
	if (_visibleCue && _cue.durationMilliseconds > 0)
	{
		QTimer::singleShot(
			_cue.durationMilliseconds,
			Qt::PreciseTimer,
			this,
			[this, revision]()
			{
				if (revision == _cueRevision)
				{
					clearCue();
				}
			});
	}
}

void SubtitleItem::clearCue()
{
	if (QThread::currentThread() != thread())
	{
		QMetaObject::invokeMethod(
			this,
			[this]()
			{
				clearCue();
			},
			Qt::QueuedConnection);
		return;
	}
	++_cueRevision;
	_visibleCue = false;
	_cue = {};
	update();
}

QRectF SubtitleItem::videoRect() const
{
	auto target = boundingRect();
	const auto sourceRatio = _videoAspectRatio;
	const auto targetRatio = target.width() / target.height();
	if (targetRatio > sourceRatio)
	{
		const auto targetWidth = target.height() * sourceRatio;
		target.setLeft(target.left() + (target.width() - targetWidth) / 2.0);
		target.setWidth(targetWidth);
	}
	else
	{
		const auto targetHeight = target.width() / sourceRatio;
		target.setTop(target.top() + (target.height() - targetHeight) / 2.0);
		target.setHeight(targetHeight);
	}
	return target;
}

QRectF SubtitleItem::mappedRect(
	const QRect& sourceRect,
	const QSize& sourceSize,
	const QRectF& targetRect) const
{
	return {
		targetRect.left()
			+ sourceRect.left() * targetRect.width() / sourceSize.width(),
		targetRect.top()
			+ sourceRect.top() * targetRect.height() / sourceSize.height(),
		sourceRect.width() * targetRect.width() / sourceSize.width(),
		sourceRect.height() * targetRect.height() / sourceSize.height()
	};
}
