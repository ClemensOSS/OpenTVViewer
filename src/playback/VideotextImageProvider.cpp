#include "VideotextImageProvider.hpp"

#include <QMutexLocker>

#include <utility>

VideotextImageProvider::VideotextImageProvider()
	: QQuickImageProvider(QQuickImageProvider::Image)
{
}

QImage VideotextImageProvider::requestImage(
	const QString& id,
	QSize *size,
	const QSize& requestedSize)
{
	const auto viewerId = id.section(QLatin1Char {'/'}, 0, 0).toInt();
	QMutexLocker lock {&_mutex};
	const auto image = _images.value(viewerId);
	if (size != nullptr)
	{
		*size = image.size();
	}
	if (!image.isNull() && requestedSize.isValid())
	{
		return image.scaled(
			requestedSize,
			Qt::KeepAspectRatio,
			Qt::FastTransformation);
	}
	return image;
}

void VideotextImageProvider::setImage(int viewerId, QImage image)
{
	QMutexLocker lock {&_mutex};
	_images.insert(viewerId, std::move(image));
}

void VideotextImageProvider::removeImage(int viewerId)
{
	QMutexLocker lock {&_mutex};
	_images.remove(viewerId);
}
