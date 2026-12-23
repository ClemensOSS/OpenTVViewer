#include "TeletextPageCache.hpp"

#include "TeletextSlicer.hpp"

#ifdef OPENTV_HAS_ZVBI
#include <libzvbi.h>

#include <algorithm>
#include <map>
#include <set>
#include <vector>
#endif

#ifdef OPENTV_HAS_ZVBI
namespace
{
	constexpr auto TeletextColorCount = 40U;
}
#endif

class TeletextPageCache::Impl final
{
public:
#ifdef OPENTV_HAS_ZVBI
	Impl()
	{
		resetDecoder();
	}

	~Impl()
	{
		if (_decoder != nullptr)
		{
			vbi_decoder_delete(_decoder);
		}
	}

	void clear()
	{
		_pages.clear();
		_subpages.clear();
		_updatedPages.clear();
		resetDecoder();
	}

	void decode(std::span<const std::byte> payload)
	{
		if (_decoder == nullptr || payload.empty())
		{
			return;
		}
		std::vector<vbi_sliced> slices;
		for (auto offset = std::size_t {1}; offset + 2 <= payload.size();)
		{
			const auto unitSize =
				std::to_integer<std::uint8_t>(payload[offset + 1]);
			const auto nextOffset = offset + 2 + unitSize;
			if (nextOffset > payload.size())
			{
				break;
			}
			if (const auto slice = teletext::slicedLine(payload, offset))
			{
				slices.push_back(*slice);
			}
			offset = nextOffset;
		}
		if (!slices.empty())
		{
			vbi_decode(
				_decoder,
				slices.data(),
				static_cast<int>(slices.size()),
				0.0);
		}
	}

	[[nodiscard]] std::vector<int> availablePages() const
	{
		return {_pages.begin(), _pages.end()};
	}

	[[nodiscard]] std::vector<int> takeUpdatedPages()
	{
		std::vector<int> pages {_updatedPages.begin(), _updatedPages.end()};
		_updatedPages.clear();
		return pages;
	}

	[[nodiscard]] QImage pageImage(int pageNumber, int backgroundOpacity)
	{
		if (_decoder == nullptr || pageNumber < 100 || pageNumber > 899)
		{
			return {};
		}
		vbi_page page {};
		if (!vbi_fetch_vt_page(
			_decoder,
			&page,
			teletext::encodedPageNumber(pageNumber),
			_subpages.contains(pageNumber)
				? _subpages.at(pageNumber)
				: VBI_ANY_SUBNO,
			VBI_WST_LEVEL_3p5,
			25,
			TRUE))
		{
			return {};
		}
		QImage image {
			page.columns * 12,
			page.rows * 10,
			QImage::Format_RGBA8888
		};
		vbi_draw_vt_page(
			&page,
			VBI_PIXFMT_RGBA32_LE,
			image.bits(),
			FALSE,
			TRUE);
		backgroundOpacity = std::clamp(backgroundOpacity, 0, 100);
		if (backgroundOpacity < 100)
		{
			for (auto y = 0; y < image.height(); ++y)
			{
				auto *line = image.scanLine(y);
				for (auto x = 0; x < image.width(); ++x)
				{
					const auto& character = page.text[
						(y / 10) * page.columns + x / 12];
					if (character.background >= TeletextColorCount)
					{
						continue;
					}
					const auto background = page.color_map[
						character.background];
					auto *pixel = line + x * 4;
					if (pixel[0] == (background & 0xffU)
						&& pixel[1] == ((background >> 8) & 0xffU)
						&& pixel[2] == ((background >> 16) & 0xffU))
					{
						pixel[3] = static_cast<uchar>(
							pixel[3] * backgroundOpacity / 100);
					}
				}
			}
		}
		vbi_unref_page(&page);
		return image;
	}

	[[nodiscard]] std::vector<TeletextPageLink> pageLinks(int pageNumber)
	{
		std::vector<TeletextPageLink> links;
		if (_decoder == nullptr || pageNumber < 100 || pageNumber > 899)
		{
			return links;
		}
		vbi_page page {};
		if (!vbi_fetch_vt_page(
			_decoder,
			&page,
			teletext::encodedPageNumber(pageNumber),
			_subpages.contains(pageNumber)
				? _subpages.at(pageNumber)
				: VBI_ANY_SUBNO,
			VBI_WST_LEVEL_3p5,
			25,
			TRUE))
		{
			return links;
		}
		const auto isDigit = [](unsigned int character)
		{
			return character >= '0' && character <= '9';
		};
		for (auto row = 0; row < page.rows; ++row)
		{
			for (auto column = 0; column + 2 < page.columns; ++column)
			{
				const auto first = page.text[
					row * page.columns + column].unicode;
				const auto second = page.text[
					row * page.columns + column + 1].unicode;
				const auto third = page.text[
					row * page.columns + column + 2].unicode;
				if (first < '1' || first > '8'
					|| !isDigit(second)
					|| !isDigit(third)
					|| (column > 0 && isDigit(page.text[
						row * page.columns + column - 1].unicode))
					|| (column + 3 < page.columns && isDigit(page.text[
						row * page.columns + column + 3].unicode)))
				{
					continue;
				}
				links.push_back({
					.page = static_cast<int>((first - '0') * 100
						+ (second - '0') * 10
						+ third - '0'),
					.x = static_cast<double>(column) / page.columns,
					.y = static_cast<double>(row) / page.rows,
					.width = 3.0 / page.columns,
					.height = 1.0 / page.rows
				});
				column += 2;
			}
		}
		vbi_unref_page(&page);
		return links;
	}

private:
	static void handleEvent(vbi_event *event, void *userData)
	{
		if (event->type != VBI_EVENT_TTX_PAGE)
		{
			return;
		}
		auto *owner = static_cast<Impl *>(userData);
		const auto page = teletext::decimalPageNumber(event->ev.ttx_page.pgno);
		if (page < 100 || page > 899)
		{
			return;
		}
		owner->_pages.insert(page);
		owner->_subpages[page] = event->ev.ttx_page.subno;
		owner->_updatedPages.insert(page);
	}

	void resetDecoder()
	{
		if (_decoder != nullptr)
		{
			vbi_decoder_delete(_decoder);
		}
		_decoder = vbi_decoder_new();
		if (_decoder != nullptr)
		{
			vbi_event_handler_register(
				_decoder,
				VBI_EVENT_TTX_PAGE,
				handleEvent,
				this);
		}
	}

	vbi_decoder *_decoder {};
	std::set<int> _pages;
	std::map<int, int> _subpages;
	std::set<int> _updatedPages;
#else
public:
	void clear() {}
	void decode(std::span<const std::byte>) {}
	[[nodiscard]] std::vector<int> availablePages() const { return {}; }
	[[nodiscard]] std::vector<int> takeUpdatedPages() { return {}; }
	[[nodiscard]] QImage pageImage(int, int) { return {}; }
	[[nodiscard]] std::vector<TeletextPageLink> pageLinks(int) { return {}; }
#endif
};

TeletextPageCache::TeletextPageCache()
	: _impl(std::make_unique<Impl>())
{
}

TeletextPageCache::~TeletextPageCache() = default;

void TeletextPageCache::clear()
{
	_impl->clear();
}

void TeletextPageCache::decode(std::span<const std::byte> payload)
{
	_impl->decode(payload);
}

std::vector<int> TeletextPageCache::availablePages() const
{
	return _impl->availablePages();
}

std::vector<int> TeletextPageCache::takeUpdatedPages()
{
	return _impl->takeUpdatedPages();
}

QImage TeletextPageCache::pageImage(int page, int backgroundOpacity)
{
	return _impl->pageImage(page, backgroundOpacity);
}

std::vector<TeletextPageLink> TeletextPageCache::pageLinks(int page)
{
	return _impl->pageLinks(page);
}
