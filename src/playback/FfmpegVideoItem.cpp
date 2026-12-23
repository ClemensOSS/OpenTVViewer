#include "FfmpegVideoItem.hpp"
#ifdef OPENTV_HAS_GPU_VIDEO
#include "FfmpegGpuVideoItem.hpp"
#endif

#include <QPainter>
#include <QThread>

#include <utility>

FfmpegVideoItem::FfmpegVideoItem(QQuickItem *parent)
	: QQuickPaintedItem(parent)
{
	setAntialiasing(false);
	setOpaquePainting(true);
#ifdef OPENTV_HAS_GPU_VIDEO
	_gpuItem = new FfmpegGpuVideoItem(_frameQueue, this);
	const auto resize = [this]()
	{
		_gpuItem->setSize(size());
	};
	connect(this, &QQuickItem::widthChanged, this, resize);
	connect(this, &QQuickItem::heightChanged, this, resize);
#endif
	_presentationTimer.setInterval(5);
	_presentationTimer.setTimerType(Qt::PreciseTimer);
	connect(&_presentationTimer, &QTimer::timeout,
		this, &FfmpegVideoItem::presentPendingFrames);
	_presentationTimer.start();
}

std::shared_ptr<VideoFrameQueue> FfmpegVideoItem::frameQueue() const
{
	return _frameQueue;
}

void FfmpegVideoItem::setToneMappingEnabled(bool enabled)
{
#ifdef OPENTV_HAS_GPU_VIDEO
	_gpuItem->setToneMappingEnabled(enabled);
#else
	Q_UNUSED(enabled);
#endif
}

void FfmpegVideoItem::presentPendingFrames()
{
	auto ready = _frameQueue->takeDue(std::chrono::steady_clock::now());
#ifdef OPENTV_HAS_GPU_VIDEO
	if (ready.nativeFrame && ready.active())
	{
		if (!_frame.isNull())
		{
			_frame = {};
			_framePendingPaint = false;
			update();
		}
		_gpuItem->setFrame(std::move(ready));
		return;
	}
	if (!ready.image.isNull())
	{
		_gpuItem->setFrame({});
	}
	else if (_gpuItem->frame().nativeFrame && !_gpuItem->frame().active())
	{
		_gpuItem->setFrame({});
	}
#endif
	if (!ready.image.isNull() && ready.active())
	{
		setFrame(std::move(ready.image), ready.displayAspectRatio);
	}
}

void FfmpegVideoItem::paint(QPainter *painter)
{
	painter->fillRect(boundingRect(), Qt::black);
	if (_frame.isNull())
	{
		return;
	}

	auto target = boundingRect();
	const auto sourceRatio = _displayAspectRatio > 0.0
		? _displayAspectRatio
		: static_cast<qreal>(_frame.width()) / _frame.height();
	const auto targetRatio = target.width() / target.height();
	if (targetRatio > sourceRatio)
	{
		const auto width = target.height() * sourceRatio;
		target.setLeft(target.left() + (target.width() - width) / 2.0);
		target.setWidth(width);
	}
	else
	{
		const auto height = target.width() / sourceRatio;
		target.setTop(target.top() + (target.height() - height) / 2.0);
		target.setHeight(height);
	}
	painter->setRenderHint(QPainter::SmoothPixmapTransform);
	painter->drawImage(target, _frame);
	if (_framePendingPaint)
	{
		_frameQueue->recordRenderedFrame();
		_framePendingPaint = false;
	}
}

void FfmpegVideoItem::setFrame(QImage frame, qreal displayAspectRatio)
{
	if (QThread::currentThread() != thread())
	{
		QMetaObject::invokeMethod(
			this,
			[this,
			 frame = std::move(frame),
			 displayAspectRatio]() mutable
			{
				setFrame(std::move(frame), displayAspectRatio);
			},
			Qt::QueuedConnection);
		return;
	}
	_frame = std::move(frame);
	_framePendingPaint = true;
	_displayAspectRatio = displayAspectRatio;
	update();
}

void FfmpegVideoItem::clearFrame()
{
	_frameQueue->clear();
	if (QThread::currentThread() != thread())
	{
		QMetaObject::invokeMethod(
			this,
			[this]()
			{
#ifdef OPENTV_HAS_GPU_VIDEO
				_gpuItem->setFrame({});
#endif
				_frame = {};
				_displayAspectRatio = 0.0;
				update();
			},
			Qt::QueuedConnection);
		return;
	}
#ifdef OPENTV_HAS_GPU_VIDEO
	_gpuItem->setFrame({});
#endif
	if (_frame.isNull())
	{
		return;
	}
	_frame = {};
	_displayAspectRatio = 0.0;
	update();
}
