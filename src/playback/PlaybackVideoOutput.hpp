#pragma once

#include "SubtitleCue.hpp"

#include <QObject>
#include <QPointer>
#include <QSharedPointer>
#include <QUrl>
#include <functional>

class FfmpegVideoItem;
class SubtitleItem;
class QQmlEngine;
class QQuickItem;
class QQuickItemGrabResult;

class PlaybackVideoOutput final : public QObject
{
	Q_OBJECT
	Q_PROPERTY(bool toneMappingEnabled READ toneMappingEnabled NOTIFY toneMappingChanged)
	Q_PROPERTY(QUrl seekPreviewSource READ seekPreviewSource NOTIFY seekPreviewChanged)

public:
	enum class Renderer
	{
		GStreamer,
		FFmpeg
	};

	explicit PlaybackVideoOutput(
		QQmlEngine& engine,
		QObject *parent = nullptr);
	~PlaybackVideoOutput() override;

	[[nodiscard]] bool ready() const;
	[[nodiscard]] QQuickItem *gstreamerItem() const;
	[[nodiscard]] FfmpegVideoItem *ffmpegItem() const;
	[[nodiscard]] SubtitleItem *subtitleItem() const;
	void requestUpdate();
	void beginSeekPreview(std::function<void()> ready);
	void finishSeekPreview();
	void cancelSeekPreview();
	QUrl seekPreviewSource() const { return _seekPreviewSource; }
	void setRenderer(Renderer renderer);
	void setSubtitleStyle(SubtitleStyle style);
	void setVideoAspectRatio(qreal aspectRatio);
	Q_INVOKABLE void setSubtitlesSuppressed(bool suppressed);
	Q_INVOKABLE bool toggleToneMapping();
	bool toneMappingEnabled() const { return _toneMappingEnabled; }

	Q_INVOKABLE void attachSurface(QQuickItem *surface);
	Q_INVOKABLE void detachSurface(QQuickItem *surface);

signals:
	void toneMappingChanged();
	void surfaceChanged();
	void seekPreviewChanged();

private:
	void resizeItems();
	void releaseItems();

	QQmlEngine& _engine;
	QPointer<QQuickItem> _surface;
	QPointer<QQuickItem> _gstreamerItem;
	QPointer<FfmpegVideoItem> _ffmpegItem;
	QPointer<SubtitleItem> _subtitleItem;
	SubtitleStyle _subtitleStyle;
	qreal _videoAspectRatio {16.0 / 9.0};
	bool _subtitlesSuppressed {};
	bool _toneMappingEnabled {true};
	Renderer _renderer {Renderer::FFmpeg};
	QSharedPointer<QQuickItemGrabResult> _seekGrab;
	QUrl _seekPreviewSource;
	std::function<void()> _seekContinuation;
	QMetaObject::Connection _seekSwapConnection;
	quint64 _seekPreviewRevision {};
	bool _seekCapturing {};
};
