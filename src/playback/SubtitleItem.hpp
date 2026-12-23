#pragma once

#include "SubtitleCue.hpp"

#include <QQuickPaintedItem>

class SubtitleItem final : public QQuickPaintedItem
{
	Q_OBJECT

public:
	explicit SubtitleItem(QQuickItem *parent = nullptr);

	void paint(QPainter *painter) override;
	void setStyle(SubtitleStyle style);
	void setVideoAspectRatio(qreal aspectRatio);
	void showCue(SubtitleCue cue);
	void clearCue();

private:
	[[nodiscard]] QRectF videoRect() const;
	[[nodiscard]] QRectF mappedRect(
		const QRect& sourceRect,
		const QSize& sourceSize,
		const QRectF& targetRect) const;

	SubtitleStyle _style;
	SubtitleCue _cue;
	qulonglong _cueRevision {};
	qreal _videoAspectRatio {16.0 / 9.0};
	bool _visibleCue {};
};
