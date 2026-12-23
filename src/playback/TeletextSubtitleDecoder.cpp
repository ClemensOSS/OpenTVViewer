#include "TeletextSubtitleDecoder.hpp"
#include "TeletextSlicer.hpp"

#ifdef OPENTV_HAS_ZVBI
#include <QStringList>

#include <libzvbi.h>

#include <array>
#include <optional>
#include <utility>

namespace
{
	constexpr auto MaximumTeletextRows = std::size_t {32};

	[[nodiscard]] bool subtitleHeader(
		const vbi_sliced& slice,
		int& pageNumber)
	{
		const auto magazineAndRow = vbi_unham16p(slice.data);
		const auto page = vbi_unham16p(slice.data + 2);
		const auto flags1 = vbi_unham16p(slice.data + 6);
		const auto flags2 = vbi_unham16p(slice.data + 8);
		if (magazineAndRow < 0 || magazineAndRow >> 3 != 0
			|| page < 0 || flags1 < 0 || flags2 < 0)
		{
			return false;
		}
		pageNumber = ((magazineAndRow & 7) << 8) | page;
		return !(flags1 & 0x40) && (flags1 & 0x80) && (flags2 & 0x01);
	}

	[[nodiscard]] bool erasedPage(const vbi_sliced& header)
	{
		const auto flags = vbi_unham8(header.data[5]);
		return flags >= 0 && (flags & 0x08);
	}

	void selectNextPage(vbi_sliced& header)
	{
		const auto page = vbi_unham16p(header.data + 2);
		if (page < 0)
		{
			return;
		}
		const auto nextPage = ((page >> 4) * 10 + (page & 0x0f) + 1) % 100;
		header.data[2] = vbi_ham8(nextPage % 10);
		header.data[3] = vbi_ham8(nextPage / 10);
	}

	[[nodiscard]] QString pageText(vbi_page& page)
	{
		std::array<char, 8192> buffer {};
		const auto size = vbi_print_page_region(
			&page,
			buffer.data(),
			static_cast<int>(buffer.size() - 1),
			"UTF-8",
			TRUE,
			FALSE,
			0,
			1,
			page.columns,
			page.rows - 1);
		if (size <= 0)
		{
			return {};
		}
		const auto pageContent = QString::fromUtf8(buffer.data(), size);
		QStringList subtitleLines;
		for (const auto& line : pageContent.split(QLatin1Char {'\n'}))
		{
			const auto text = line.trimmed();
			if (!text.isEmpty())
			{
				subtitleLines.push_back(text);
			}
		}
		return subtitleLines.join(QLatin1Char {'\n'});
	}

	struct SnapshotContext
	{
		vbi_decoder *decoder {};
		int pageNumber {};
		QString text;
	};

	void capturePage(vbi_event *event, void *userData)
	{
		auto *context = static_cast<SnapshotContext *>(userData);
		if (event->type != VBI_EVENT_TTX_PAGE
			|| event->ev.ttx_page.pgno != context->pageNumber)
		{
			return;
		}
		vbi_page page {};
		if (!vbi_fetch_vt_page(
				context->decoder,
				&page,
				event->ev.ttx_page.pgno,
				event->ev.ttx_page.subno,
				VBI_WST_LEVEL_3p5,
				25,
				TRUE))
		{
			return;
		}
		const auto text = pageText(page);
		vbi_unref_page(&page);
		if (!text.isEmpty())
		{
			context->text = text;
		}
	}
}

class TeletextSubtitleDecoder::Impl final
{
public:
	~Impl()
	{
		clear();
	}

	[[nodiscard]] bool reset(int page)
	{
		clear();
		if (page != 0 && (page < 100 || page > 899))
		{
			return false;
		}
		_page = page;
		_selectedPageNumber = page > 0
			? teletext::encodedPageNumber(page)
			: -1;
		return true;
	}

	[[nodiscard]] std::vector<SubtitleCue> decode(
		std::span<const std::byte> payload,
		std::int64_t presentationTimestampMicroseconds)
	{
		if (payload.empty())
		{
			return {};
		}
		bool pageCleared = false;
		bool pageUpdated = false;
		for (auto offset = std::size_t {1}; offset + 2 <= payload.size();)
		{
			const auto unitSize = std::to_integer<std::uint8_t>(payload[offset + 1]);
			const auto nextOffset = offset + 2 + unitSize;
			if (nextOffset > payload.size())
			{
				break;
			}
			if (const auto slice = teletext::slicedLine(payload, offset))
			{
				const auto magazineAndRow = vbi_unham16p(slice->data);
				if (magazineAndRow >= 0)
				{
					const auto magazine = magazineAndRow & 7;
					const auto row = magazineAndRow >> 3;
					if (row == 0)
					{
						processHeader(
							*slice,
							magazine,
							pageCleared);
					}
					else if (row < static_cast<int>(MaximumTeletextRows)
						&& _currentPages[static_cast<std::size_t>(magazine)]
							== _selectedPageNumber)
					{
						_rows[static_cast<std::size_t>(row)] = *slice;
						_hasRows[static_cast<std::size_t>(row)] = true;
						pageUpdated = true;
					}
				}
			}
			offset = nextOffset;
		}

		if (pageUpdated && _header)
		{
			return updateText(
				renderPage(),
				presentationTimestampMicroseconds);
		}
		if (pageCleared && !_lastText.isEmpty())
		{
			return updateText({}, presentationTimestampMicroseconds);
		}
		return {};
	}

	void clear()
	{
		_page = 0;
		_detectedPage = 0;
		_selectedPageNumber = -1;
		_currentPages.fill(-1);
		_header.reset();
		_hasRows.fill(false);
		_lastText.clear();
	}

private:
	void processHeader(
		const vbi_sliced& header,
		int magazine,
		bool& pageCleared)
	{
		const auto page = vbi_unham16p(header.data + 2);
		if (page < 0)
		{
			return;
		}
		const auto pageNumber = (magazine << 8) | page;
		_currentPages[static_cast<std::size_t>(magazine)] = pageNumber;
		int ignoredPageNumber = 0;
		const auto isSubtitle = subtitleHeader(header, ignoredPageNumber);
		if (_selectedPageNumber < 0 && isSubtitle)
		{
			_selectedPageNumber = pageNumber;
			_detectedPage = teletext::decimalPageNumber(pageNumber);
		}
		if (pageNumber != _selectedPageNumber)
		{
			return;
		}
		_header = header;
		if (erasedPage(header))
		{
			_hasRows.fill(false);
			pageCleared = true;
		}
	}

	[[nodiscard]] QString renderPage() const
	{
		auto *decoder = vbi_decoder_new();
		if (decoder == nullptr)
		{
			return {};
		}
		if (!_header)
		{
			vbi_decoder_delete(decoder);
			return {};
		}
		SnapshotContext context {
			.decoder = decoder,
			.pageNumber = (_selectedPageNumber & 0x700) == 0
				? _selectedPageNumber | 0x800
				: _selectedPageNumber,
			.text = {}
		};
		if (!vbi_event_handler_register(
				decoder,
				VBI_EVENT_TTX_PAGE,
				capturePage,
				&context))
		{
			vbi_decoder_delete(decoder);
			return {};
		}
		auto header = *_header;
		vbi_decode(decoder, &header, 1, 0.0);
		for (auto row = std::size_t {1}; row < _rows.size(); ++row)
		{
			if (_hasRows[row])
			{
				auto slice = _rows[row];
				vbi_decode(decoder, &slice, 1, 0.0);
			}
		}
		header = *_header;
		selectNextPage(header);
		vbi_decode(decoder, &header, 1, 0.0);
		vbi_decoder_delete(decoder);
		return context.text;
	}

	[[nodiscard]] std::vector<SubtitleCue> updateText(
		QString text,
		std::int64_t presentationTimestampMicroseconds)
	{
		if (text == _lastText)
		{
			return {};
		}
		_lastText = std::move(text);
		return {{
			.type = SubtitleCueType::Text,
			.bitmap = {},
			.canvasSize = {},
			.contentBounds = {},
			.text = _lastText,
			.teletextPage = _page > 0 ? _page : _detectedPage,
			.presentationTimestampMicroseconds =
				presentationTimestampMicroseconds,
			.startMilliseconds = 0,
			.durationMilliseconds = 30'000
		}};
	}

	int _page {};
	int _detectedPage {};
	int _selectedPageNumber {-1};
	std::array<int, 8> _currentPages {};
	std::optional<vbi_sliced> _header;
	std::array<vbi_sliced, MaximumTeletextRows> _rows {};
	std::array<bool, MaximumTeletextRows> _hasRows {};
	QString _lastText;
};

#else

class TeletextSubtitleDecoder::Impl final
{
};

#endif

TeletextSubtitleDecoder::TeletextSubtitleDecoder()
	: _impl(std::make_unique<Impl>())
{
}

TeletextSubtitleDecoder::~TeletextSubtitleDecoder() = default;

bool TeletextSubtitleDecoder::reset(int page)
{
#ifdef OPENTV_HAS_ZVBI
	return _impl->reset(page);
#else
	Q_UNUSED(page)
	return false;
#endif
}

std::vector<SubtitleCue> TeletextSubtitleDecoder::decode(
	std::span<const std::byte> payload,
	std::int64_t presentationTimestampMicroseconds)
{
#ifdef OPENTV_HAS_ZVBI
	return _impl->decode(payload, presentationTimestampMicroseconds);
#else
	Q_UNUSED(payload)
	Q_UNUSED(presentationTimestampMicroseconds)
	return {};
#endif
}

void TeletextSubtitleDecoder::clear()
{
#ifdef OPENTV_HAS_ZVBI
	_impl->clear();
#endif
}
