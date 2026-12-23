#include "FfmpegGpuVideoItem.hpp"
#include "PlaceboRenderer.hpp"

#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QOpenGLFunctions>
#include <QQuickOpenGLUtils>
#include <QLoggingCategory>

extern "C"
{
#include <libavutil/frame.h>
}

namespace
{
	class GpuRenderer final : public QQuickFramebufferObject::Renderer
	{
	public:
		~GpuRenderer() override
		{
			if (_queue)
			{
				_queue->setGpuAvailable(false);
			}
		}

		void synchronize(QQuickFramebufferObject *item) override
		{
			auto *video = static_cast<FfmpegGpuVideoItem *>(item);
			_queue = video->queue();
			if (_frame.nativeFrame != video->frame().nativeFrame)
			{
				_newFrame = true;
			}
			_frame = video->frame();
			_toneMappingEnabled = video->toneMappingEnabled();
		}

		void render() override
		{
			auto *functions = QOpenGLContext::currentContext()->functions();
			functions->glClearColor(0, 0, 0, 0);
			functions->glClear(GL_COLOR_BUFFER_BIT);
			if (!_attempted)
			{
				_attempted = true;
				_ready = _renderer.initialize(qEnvironmentVariableIsSet("OPENTV_GPU_ALLOW_SOFTWARE"));
				_queue->setGpuAvailable(_ready);
			}
			if (_ready && _frame.nativeFrame && _frame.active())
			{
				const auto size = framebufferObject()->size();
				if (_renderer.render(*_frame.nativeFrame, framebufferObject()->handle(),
					size.width(), size.height(), _frame.displayAspectRatio, _toneMappingEnabled))
				{
					_queue->setHardwareImported(_frame.nativeFrame->hw_frames_ctx != nullptr);
					if (_newFrame)
					{
						_queue->recordRenderedFrame();
						_newFrame = false;
					}
				}
				else if (_frame.nativeFrame->hw_frames_ctx)
				{
					qWarning("GPU video frame import failed; falling back to native-plane upload");
					_queue->disableHardwareImport();
					_queue->setHardwareImported(false);
					_queue->clear();
					_frame = {};
				}
				else
				{
					qWarning("GPU video rendering failed; falling back to the CPU renderer");
					_queue->setGpuAvailable(false);
					_queue->clear();
					_ready = false;
					_frame = {};
				}
			}
			QQuickOpenGLUtils::resetOpenGLState();
		}

	private:
		PlaceboRenderer _renderer;
		std::shared_ptr<VideoFrameQueue> _queue;
		VideoFrameQueue::Frame _frame;
		bool _attempted {};
		bool _ready {};
		bool _newFrame {};
		bool _toneMappingEnabled {true};
	};
}

FfmpegGpuVideoItem::FfmpegGpuVideoItem(std::shared_ptr<VideoFrameQueue> queue,
	QQuickItem *parent)
	: QQuickFramebufferObject(parent), _queue(std::move(queue))
{
	setMirrorVertically(false);
}

QQuickFramebufferObject::Renderer *FfmpegGpuVideoItem::createRenderer() const
{
	return new GpuRenderer;
}

void FfmpegGpuVideoItem::setFrame(VideoFrameQueue::Frame frame)
{
	_frame = std::move(frame);
	update();
}

void FfmpegGpuVideoItem::setToneMappingEnabled(bool enabled)
{
	_toneMappingEnabled = enabled;
	update();
}

const VideoFrameQueue::Frame& FfmpegGpuVideoItem::frame() const
{
	return _frame;
}

std::shared_ptr<VideoFrameQueue> FfmpegGpuVideoItem::queue() const
{
	return _queue;
}
