#include "VideotextSession.hpp"

#include <QVariantMap>

#include <algorithm>
#include <utility>

VideotextSession::VideotextSession(std::function<void(Update)> publish)
	: _publish(std::move(publish))
{
}

void VideotextSession::configure(const QVector<ChannelStream>& streams, bool reset)
{
	if (reset)
	{
		_streams.clear();
		_pages.clear();
		_page = 100;
		publish(QImage {});
	}
	for (const auto& stream : streams)
	{
		if (stream.kind.compare(QStringLiteral("teletext"), Qt::CaseInsensitive) != 0
			|| std::ranges::find(_streams, stream.pid, &Stream::pid) != _streams.end())
		{
			continue;
		}
		Stream state {.pid = stream.pid, .extractor = {}};
		state.extractor.reset(stream.pid);
		_streams.push_back(std::move(state));
	}
}

void VideotextSession::process(std::span<const std::byte> transportStream)
{
	for (auto& stream : _streams)
	{
		for (const auto& packet : stream.extractor.push(transportStream))
		{
			_pages.decode(packet.payload);
		}
	}
	const auto updatedPages = _pages.takeUpdatedPages();
	if (updatedPages.empty())
	{
		return;
	}
	if (_renderingEnabled && std::ranges::find(updatedPages, _page) != updatedPages.end())
	{
		publishSelectedPage();
	}
	else if (!_publishedAvailable)
	{
		publish(std::nullopt);
	}
}

void VideotextSession::selectPage(int page)
{
	if (page < 100 || page > 899)
	{
		return;
	}
	_page = page;
	if (_renderingEnabled)
	{
		publishSelectedPage();
	}
	else
	{
		publish(std::nullopt);
	}
}

void VideotextSession::setRenderingEnabled(bool enabled)
{
	if (_renderingEnabled == enabled)
	{
		return;
	}
	_renderingEnabled = enabled;
	if (enabled)
	{
		publishSelectedPage();
	}
}

void VideotextSession::setBackgroundOpacity(int opacity)
{
	if (_backgroundOpacity == opacity)
	{
		return;
	}
	_backgroundOpacity = opacity;
	if (_renderingEnabled)
	{
		publishSelectedPage();
	}
}

void VideotextSession::publishSelectedPage()
{
	publish(_pages.pageImage(_page, _backgroundOpacity));
}

void VideotextSession::publish(std::optional<QImage> image)
{
	_publishedAvailable = !_pages.availablePages().empty();
	std::optional<QVariantList> links;
	if (image.has_value())
	{
		links.emplace();
		for (const auto& link : _pages.pageLinks(_page))
		{
			links->push_back(QVariantMap {
				{QStringLiteral("page"), link.page},
				{QStringLiteral("x"), link.x},
				{QStringLiteral("y"), link.y},
				{QStringLiteral("width"), link.width},
				{QStringLiteral("height"), link.height}
			});
		}
	}
	_publish(Update {
		.image = std::move(image),
		.page = _page,
		.available = _publishedAvailable,
		.links = std::move(links)
	});
}
