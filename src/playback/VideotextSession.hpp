#pragma once

#include "TeletextPageCache.hpp"
#include "TransportStreamSubtitleExtractor.hpp"
#include "../app/ChannelStream.hpp"

#include <QImage>
#include <QVariantList>
#include <QVector>

#include <cstddef>
#include <functional>
#include <optional>
#include <span>
#include <vector>

// The videotext (teletext) of the playing service: collects pages from its
// teletext streams and renders the selected one. Runs on the playback worker;
// changes are reported through the update callback.
class VideotextSession final
{
public:
	struct Update
	{
		// The selected page's picture, or none when only availability changed.
		std::optional<QImage> image;
		int page {100};
		bool available {};
		// Links on the page, with the picture.
		std::optional<QVariantList> links;
	};

	explicit VideotextSession(std::function<void(Update)> publish);

	// Adds the teletext streams of a service; reset forgets all pages first.
	void configure(const QVector<ChannelStream>& streams, bool reset);
	void process(std::span<const std::byte> transportStream);
	void selectPage(int page);
	void setRenderingEnabled(bool enabled);
	void setBackgroundOpacity(int opacity);

private:
	struct Stream
	{
		int pid {-1};
		TransportStreamSubtitleExtractor extractor;
	};

	void publish(std::optional<QImage> image);
	void publishSelectedPage();

	std::function<void(Update)> _publish;
	std::vector<Stream> _streams;
	TeletextPageCache _pages;
	int _page {100};
	int _backgroundOpacity {100};
	bool _renderingEnabled {};
	bool _publishedAvailable {};
};
