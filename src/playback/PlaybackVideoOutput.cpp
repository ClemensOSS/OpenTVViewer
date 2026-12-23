#include "PlaybackVideoOutput.hpp"

#include <QQuickItemGrabResult>
#include <QTimer>

#include "../app/Logging.hpp"
#include "FfmpegVideoItem.hpp"
#include "SubtitleItem.hpp"

#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>

#include <utility>

PlaybackVideoOutput::PlaybackVideoOutput(
	QQmlEngine& engine,
	QObject *parent)
	: QObject(parent),
	  _engine(engine)
{
}

PlaybackVideoOutput::~PlaybackVideoOutput()
{
	releaseItems();
}

bool PlaybackVideoOutput::ready() const
{
	return _surface != nullptr
		&& _surface->window() != nullptr
		&& (_renderer == Renderer::FFmpeg
			? _ffmpegItem != nullptr
			: _gstreamerItem != nullptr);
}

QQuickItem *PlaybackVideoOutput::gstreamerItem() const
{
	return _gstreamerItem;
}

FfmpegVideoItem *PlaybackVideoOutput::ffmpegItem() const
{
	return _ffmpegItem;
}

SubtitleItem *PlaybackVideoOutput::subtitleItem() const
{
	return _subtitleItem;
}

bool PlaybackVideoOutput::toggleToneMapping()
{
	const auto available = _renderer == Renderer::FFmpeg
		? _ffmpegItem && _ffmpegItem->frameQueue()->gpuAvailable()
		: !qEnvironmentVariableIsSet("OPENTV_GSTREAMER_LEGACY_COLOR");
	if (!available)
	{
		return false;
	}
	_toneMappingEnabled = !_toneMappingEnabled;
	if (_ffmpegItem)
	{
		_ffmpegItem->setToneMappingEnabled(_toneMappingEnabled);
	}
	emit toneMappingChanged();
	return true;
}

void PlaybackVideoOutput::requestUpdate()
{
	if (_surface != nullptr && _surface->window() != nullptr)
	{
		_surface->window()->update();
	}
}

void PlaybackVideoOutput::beginSeekPreview(std::function<void()> ready)
{
	disconnect(_seekSwapConnection);
	_seekContinuation = std::move(ready);
	if (_seekCapturing)
	{
		return;
	}
	const auto revision = ++_seekPreviewRevision;
	const auto complete = [this, revision]()
	{
		if (revision != _seekPreviewRevision || !_seekContinuation)
		{
			return;
		}
		_seekCapturing = false;
		auto continuation = std::move(_seekContinuation);
		_seekContinuation = {};
		continuation();
	};
	if (!_seekPreviewSource.isEmpty())
	{
		complete();
		return;
	}
	auto* item = _renderer == Renderer::GStreamer
		? _gstreamerItem.data() : static_cast<QQuickItem*>(_ffmpegItem.data());
	if (!item || !item->window() || !item->window()->isVisible())
	{
		complete();
		return;
	}
	_seekGrab = item->grabToImage();
	if (!_seekGrab)
	{
		complete();
		return;
	}
	_seekCapturing = true;
	connect(_seekGrab.data(), &QQuickItemGrabResult::ready, this,
		[this, revision, complete]()
		{
			if (revision != _seekPreviewRevision || !_seekCapturing)
			{
				return;
			}
			if (!_seekGrab->image().isNull())
			{
				_seekPreviewSource = _seekGrab->url();
				emit seekPreviewChanged();
			}
			complete();
		}, Qt::SingleShotConnection);
	// A minimized/lost rendering surface must never hold up a seek.
	QTimer::singleShot(150, this, complete);
}

void PlaybackVideoOutput::finishSeekPreview()
{
	if (_seekPreviewSource.isEmpty() || !_surface || !_surface->window())
	{
		return;
	}
	disconnect(_seekSwapConnection);
	const auto revision = _seekPreviewRevision;
	_seekSwapConnection = connect(_surface->window(), &QQuickWindow::frameSwapped,
		this, [this, revision, remaining = 2]() mutable
		{
			if (revision != _seekPreviewRevision)
			{
				return;
			}
			if (--remaining == 0)
			{
				cancelSeekPreview();
			}
			requestUpdate();
		}, Qt::QueuedConnection);
	requestUpdate();
}

void PlaybackVideoOutput::cancelSeekPreview()
{
	++_seekPreviewRevision;
	disconnect(_seekSwapConnection);
	_seekCapturing = false;
	_seekContinuation = {};
	_seekPreviewSource = QUrl {};
	emit seekPreviewChanged();
	_seekGrab.clear();
}

void PlaybackVideoOutput::setRenderer(Renderer renderer)
{
	if (_renderer != renderer)
	{
		cancelSeekPreview();
	}
	_renderer = renderer;
	if (_gstreamerItem != nullptr)
	{
		_gstreamerItem->setVisible(renderer == Renderer::GStreamer);
	}
	if (_ffmpegItem != nullptr)
	{
		_ffmpegItem->setVisible(renderer == Renderer::FFmpeg);
	}
}

void PlaybackVideoOutput::setSubtitleStyle(SubtitleStyle style)
{
	_subtitleStyle = std::move(style);
	if (_subtitleItem != nullptr)
	{
		_subtitleItem->setStyle(_subtitleStyle);
	}
}

void PlaybackVideoOutput::setVideoAspectRatio(qreal aspectRatio)
{
	if (aspectRatio <= 0.0)
	{
		return;
	}
	_videoAspectRatio = aspectRatio;
	if (_subtitleItem != nullptr)
	{
		_subtitleItem->setVideoAspectRatio(_videoAspectRatio);
	}
}

void PlaybackVideoOutput::setSubtitlesSuppressed(bool suppressed)
{
	_subtitlesSuppressed = suppressed;
	if (_subtitleItem != nullptr)
	{
		_subtitleItem->setVisible(!suppressed);
	}
}

void PlaybackVideoOutput::attachSurface(QQuickItem *surface)
{
	if (_surface == surface && _ffmpegItem != nullptr)
	{
		return;
	}
	releaseItems();
	if (surface == nullptr)
	{
		emit surfaceChanged();
		return;
	}
	_surface = surface;
	qCInfo(playbackVideoLog)
		<< "Attaching video surface" << surface->size();

#ifdef OPENTV_HAS_GSTREAMER
	QQmlComponent videoComponent(&_engine);
	videoComponent.setData(
		QByteArrayLiteral(
			"import QtQuick\n"
			"import org.freedesktop.gstreamer.Qt6GLVideoItem 1.0\n"
			"GstGLQt6VideoItem { }\n"),
		QUrl {});
	auto *videoObject = videoComponent.createWithInitialProperties({
		{QStringLiteral("parent"), QVariant::fromValue(surface)}
	});
	_gstreamerItem = qobject_cast<QQuickItem *>(videoObject);
	if (_gstreamerItem == nullptr)
	{
		qCCritical(playbackVideoLog).noquote()
			<< "Unable to create the GStreamer video item:"
			<< videoComponent.errorString();
		delete videoObject;
	}
	else
	{
		videoObject->setParent(surface);
	}
#else
	_gstreamerItem = new QQuickItem(surface);
#endif

	_ffmpegItem = new FfmpegVideoItem(surface);
	_ffmpegItem->setToneMappingEnabled(_toneMappingEnabled);
	_subtitleItem = new SubtitleItem(surface);
	_subtitleItem->setZ(1.0);
	_subtitleItem->setVisible(!_subtitlesSuppressed);
	_subtitleItem->setStyle(_subtitleStyle);
	_subtitleItem->setVideoAspectRatio(_videoAspectRatio);
	connect(
		surface,
		&QQuickItem::widthChanged,
		this,
		&PlaybackVideoOutput::resizeItems);
	connect(
		surface,
		&QQuickItem::heightChanged,
		this,
		&PlaybackVideoOutput::resizeItems);
	connect(
		surface,
		&QQuickItem::windowChanged,
		this,
		[this]()
		{
			emit surfaceChanged();
		});
	resizeItems();
	setRenderer(_renderer);
	emit surfaceChanged();
}

void PlaybackVideoOutput::detachSurface(QQuickItem *surface)
{
	if (_surface != surface)
	{
		return;
	}
	releaseItems();
	qCInfo(playbackVideoLog) << "Detached video surface";
	emit surfaceChanged();
}

void PlaybackVideoOutput::resizeItems()
{
	if (_surface == nullptr)
	{
		return;
	}
	if (_gstreamerItem != nullptr)
	{
		_gstreamerItem->setSize(_surface->size());
	}
	if (_ffmpegItem != nullptr)
	{
		_ffmpegItem->setSize(_surface->size());
	}
	if (_subtitleItem != nullptr)
	{
		_subtitleItem->setSize(_surface->size());
	}
}

void PlaybackVideoOutput::releaseItems()
{
	cancelSeekPreview();
	if (_surface != nullptr)
	{
		disconnect(_surface, nullptr, this, nullptr);
	}
	delete _ffmpegItem;
	_ffmpegItem = nullptr;
	delete _subtitleItem;
	_subtitleItem = nullptr;
	delete _gstreamerItem;
	_gstreamerItem = nullptr;
	_surface = nullptr;
}
