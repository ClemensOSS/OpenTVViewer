#pragma once

#include "VideoFrameQueue.hpp"

#include <QQuickPaintedItem>
#include <QTimer>

class FfmpegGpuVideoItem;

class FfmpegVideoItem final : public QQuickPaintedItem
{
	Q_OBJECT

public:
	explicit FfmpegVideoItem(QQuickItem *parent = nullptr);

	void paint(QPainter *painter) override;
	void setFrame(QImage frame, qreal displayAspectRatio);
	void clearFrame();
	void setToneMappingEnabled(bool enabled);
	std::shared_ptr<VideoFrameQueue> frameQueue() const;

private:
	void presentPendingFrames();
	const std::shared_ptr<VideoFrameQueue> _frameQueue {
		std::make_shared<VideoFrameQueue>()
	};
	QTimer _presentationTimer;
	QImage _frame;
	qreal _displayAspectRatio {};
	bool _framePendingPaint {};
#ifdef OPENTV_HAS_GPU_VIDEO
	FfmpegGpuVideoItem *_gpuItem {};
#endif
};
