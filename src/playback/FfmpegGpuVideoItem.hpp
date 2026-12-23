#pragma once

#include "VideoFrameQueue.hpp"

#include <QQuickFramebufferObject>

class FfmpegGpuVideoItem final : public QQuickFramebufferObject
{
	Q_OBJECT
public:
	FfmpegGpuVideoItem(std::shared_ptr<VideoFrameQueue> queue, QQuickItem *parent);
	Renderer *createRenderer() const override;
	void setFrame(VideoFrameQueue::Frame frame);
	const VideoFrameQueue::Frame& frame() const;
	std::shared_ptr<VideoFrameQueue> queue() const;
	void setToneMappingEnabled(bool enabled);
	bool toneMappingEnabled() const { return _toneMappingEnabled; }

private:
	std::shared_ptr<VideoFrameQueue> _queue;
	VideoFrameQueue::Frame _frame;
	bool _toneMappingEnabled {true};
};
