#pragma once

#include <QHash>
#include <QImage>
#include <QMutex>
#include <QQuickImageProvider>

class VideotextImageProvider final : public QQuickImageProvider
{
public:
	VideotextImageProvider();

	[[nodiscard]] QImage requestImage(
		const QString& id,
		QSize *size,
		const QSize& requestedSize) override;
	// Images are kept per viewer window; QML requests
	// "image://videotext/<viewerId>/<revision>".
	void setImage(int viewerId, QImage image);
	void removeImage(int viewerId);

private:
	QMutex _mutex;
	QHash<int, QImage> _images;
};
