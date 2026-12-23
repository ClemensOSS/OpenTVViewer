#include "TeletextSubtitleDecoder.hpp"
#include "TeletextPageCache.hpp"
#include "SubtitleStreamEngine.hpp"

#include <libzvbi.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <span>
#include <string_view>
#include <vector>

namespace
{
	[[noreturn]] void fail(std::string_view message)
	{
		std::cerr << "FAIL: " << message << '\n';
		std::exit(EXIT_FAILURE);
	}

	void require(bool condition, std::string_view message)
	{
		if (!condition)
		{
			fail(message);
		}
	}

	[[nodiscard]] std::uint8_t oddParity(std::uint8_t value)
	{
		value &= 0x7f;
		return std::popcount(static_cast<unsigned int>(value)) % 2 == 0
			? value | 0x80
			: value;
	}

	[[nodiscard]] std::array<std::uint8_t, 42> pageHeader(
		int magazine,
		int page)
	{
		std::array<std::uint8_t, 42> line {};
		line.fill(oddParity(' '));
		const auto address = magazine == 8 ? 0 : magazine;
		line[0] = vbi_ham8(address & 0x0f);
		line[1] = vbi_ham8((address >> 4) & 0x0f);
		line[2] = vbi_ham8(page % 10);
		line[3] = vbi_ham8((page / 10) % 10);
		line[4] = vbi_ham8(0);
		line[5] = vbi_ham8(8);
		line[6] = vbi_ham8(0);
		line[7] = vbi_ham8(8);
		line[8] = vbi_ham8(7);
		line[9] = vbi_ham8(9);
		return line;
	}

	[[nodiscard]] std::array<std::uint8_t, 42> textRow(
		int magazine,
		int row,
		std::string_view text)
	{
		std::array<std::uint8_t, 42> line {};
		line.fill(oddParity(' '));
		const auto address = row << 3 | (magazine == 8 ? 0 : magazine);
		line[0] = vbi_ham8(address & 0x0f);
		line[1] = vbi_ham8((address >> 4) & 0x0f);
		for (auto index = std::size_t {0};
			index < text.size() && index < 40;
			++index)
		{
			line[index + 2] = oddParity(
				static_cast<std::uint8_t>(text[index]));
		}
		return line;
	}

	void appendUnit(
		std::vector<std::byte>& payload,
		const std::array<std::uint8_t, 42>& line)
	{
		payload.push_back(std::byte {0x02});
		payload.push_back(std::byte {0x2c});
		payload.push_back(std::byte {0x01});
		payload.push_back(std::byte {0xe4});
		for (const auto value : line)
		{
			payload.push_back(static_cast<std::byte>(vbi_rev8(value)));
		}
	}

	[[nodiscard]] std::vector<std::byte> payload(
		std::initializer_list<std::array<std::uint8_t, 42>> lines)
	{
		std::vector<std::byte> result {std::byte {0x10}};
		for (const auto& line : lines)
		{
			appendUnit(result, line);
		}
		return result;
	}

	[[nodiscard]] std::array<std::byte, 188> transportPacket(
		int pid,
		std::span<const std::byte> subtitlePayload)
	{
		require(subtitlePayload.size() <= 175,
			"test subtitle payload is too large");
		std::array<std::byte, 188> packet;
		packet.fill(std::byte {0xff});
		packet[0] = std::byte {0x47};
		packet[1] = static_cast<std::byte>(0x40 | (pid >> 8));
		packet[2] = static_cast<std::byte>(pid);
		packet[3] = std::byte {0x10};
		packet[4] = std::byte {0x00};
		packet[5] = std::byte {0x00};
		packet[6] = std::byte {0x01};
		packet[7] = std::byte {0xbd};
		const auto pesLength = subtitlePayload.size() + 3;
		packet[8] = static_cast<std::byte>(pesLength >> 8);
		packet[9] = static_cast<std::byte>(pesLength);
		packet[10] = std::byte {0x80};
		packet[11] = std::byte {0x00};
		packet[12] = std::byte {0x00};
		std::copy(
			subtitlePayload.begin(),
			subtitlePayload.end(),
			packet.begin() + 13);
		return packet;
	}

	void testPublishesRowUpdatesWithoutWaitingForAnotherHeader()
	{
		TeletextSubtitleDecoder decoder;
		require(decoder.reset(777), "page 777 decoder reset failed");
		auto cues = decoder.decode(payload({pageHeader(7, 77)}), 1'000'000);
		require(cues.empty(), "initial empty page produced a cue");

		cues = decoder.decode(
			payload({textRow(7, 22, "In Frankreich,")}),
			1'020'000);
		require(cues.size() == 1, "row update did not immediately produce a cue");
		require(cues[0].text == QStringLiteral("In Frankreich,"),
			"row update text differs");
		require(cues[0].presentationTimestampMicroseconds == 1'020'000,
			"row update timestamp differs");

		cues = decoder.decode(payload({pageHeader(7, 77)}), 2'000'000);
		require(cues.size() == 1 && cues[0].text.isEmpty(),
			"erase-page header did not clear the subtitle");

		cues = decoder.decode(
			payload({
				textRow(7, 20, "oder Gro~britannien"),
				textRow(7, 22, "wird er deutlich fr}her eingef}hrt.")
			}),
			2'020'000);
		require(cues.size() == 1, "two-row update produced more than one cue");
		require(cues[0].text == QStringLiteral(
			"oder Großbritannien\nwird er deutlich früher eingeführt."),
			"national characters or two-row grouping differ");
	}

	void testMagazineEightPageNumber()
	{
		TeletextSubtitleDecoder decoder;
		require(decoder.reset(888), "page 888 decoder reset failed");
		const auto initialCues = decoder.decode(
			payload({pageHeader(8, 88)}),
			3'000'000);
		require(initialCues.empty(), "initial page 888 header produced a cue");
		const auto cues = decoder.decode(
			payload({textRow(8, 22, "Ondertiteling")}),
			3'020'000);
		require(cues.size() == 1, "magazine-eight row produced no cue");
		require(cues[0].teletextPage == 888,
			"magazine-eight page number differs");
		require(cues[0].text == QStringLiteral("Ondertiteling"),
			"magazine-eight text differs");
	}

	void testFullPageCacheRendersReceivedPages()
	{
		TeletextPageCache cache;
		cache.decode(payload({
			pageHeader(1, 0),
			textRow(1, 1, "OpenTVViewer page 200"),
			pageHeader(1, 1)
		}));
		const auto pages = cache.availablePages();
		require(std::ranges::find(pages, 100) != pages.end(),
			"full-page cache did not retain page 100");
		const auto updatedPages = cache.takeUpdatedPages();
		require(std::ranges::find(updatedPages, 100) != updatedPages.end(),
			"full-page cache did not report page 100 update");
		const auto image = cache.pageImage(100);
		require(!image.isNull() && image.size() == QSize {492, 250},
			"full-page cache did not render the navigation column");
		const auto transparentImage = cache.pageImage(100, 0);
		auto transparentPixels = 0;
		auto opaquePixels = 0;
		for (auto y = 0; y < transparentImage.height(); ++y)
		{
			for (auto x = 0; x < transparentImage.width(); ++x)
			{
				const auto alpha = transparentImage.pixelColor(x, y).alpha();
				transparentPixels += alpha == 0 ? 1 : 0;
				opaquePixels += alpha == 255 ? 1 : 0;
			}
		}
		require(transparentPixels > 0 && opaquePixels > 0,
			"transparent background also faded teletext glyphs");
		const auto links = cache.pageLinks(100);
		const auto headerPage = std::ranges::find(
			links,
			100,
			&TeletextPageLink::page);
		require(headerPage != links.end() && headerPage->y < 1.0 / 25.0,
			"full-page cache did not locate the header page number");
		require(std::ranges::find(links, 200, &TeletextPageLink::page)
			!= links.end(),
			"full-page cache did not detect a three-digit page link");
	}

	void testImmediateCuePreparation()
	{
		SubtitleCue cue {
			.type = SubtitleCueType::Text,
			.text = QStringLiteral("Current subtitle"),
			.presentationTimestampMicroseconds = 1'000'000,
			.startMilliseconds = 200,
			.durationMilliseconds = 2'000
		};
		require(prepareSubtitleCueForImmediateDisplay(cue, 1'700'000),
			"active cue was rejected");
		require(cue.startMilliseconds == 0,
			"immediate cue retained its start delay");
		require(cue.durationMilliseconds == 1'500,
			"immediate cue remaining duration differs");

		cue.presentationTimestampMicroseconds = 1'000'000;
		cue.startMilliseconds = 0;
		cue.durationMilliseconds = 500;
		require(!prepareSubtitleCueForImmediateDisplay(cue, 1'700'000),
			"expired cue was accepted");
	}

	void testContinuouslyDecodedStreamActivatesImmediately()
	{
		const PlaybackSubtitleSelection selection {
			.pid = 777,
			.teletext = true,
			.teletextPage = 777
		};
		const PlaybackServiceSelection service {
			.serviceId = 1,
			.subtitleStreams = {selection}
		};
		SubtitleStreamEngine engine;
		engine.reset(service);
		const auto subtitlePayload = payload({
			pageHeader(7, 77),
			textRow(7, 22, "Decoded while disabled")
		});
		const auto packet = transportPacket(777, subtitlePayload);
		const auto update = engine.push(packet, 4'000'000);
		require(update.selectedCues.empty(),
			"disabled stream returned a presentation cue");
		require(update.newlyAvailableStreams == std::vector {selection},
			"visible disabled stream was not reported as available");
		const auto repeatedUpdate = engine.push(packet, 4'000'000);
		require(repeatedUpdate.newlyAvailableStreams.empty(),
			"available stream was reported more than once");
		const auto activation = engine.select(selection, 4'000'000);
		require(activation.ready,
			"continuously decoded stream was not ready");
		require(activation.currentCue.has_value(),
			"activation did not return the current cue");
		require(activation.currentCue->text
				== QStringLiteral("Decoded while disabled"),
			"activation returned different text");
	}

	void testLateMetadataBootstrapsBeforeSelection()
	{
		const PlaybackSubtitleSelection selection {
			.pid = 778,
			.teletext = true,
			.teletextPage = 777
		};
		SubtitleStreamEngine engine;
		engine.reset(PlaybackServiceSelection {.serviceId = 1});
		const auto subtitlePayload = payload({
			pageHeader(7, 77),
			textRow(7, 22, "Metadata arrived later")
		});
		const auto packet = transportPacket(778, subtitlePayload);
		const auto update = engine.push(packet, 5'000'000);
		require(update.selectedCues.empty(),
			"unknown stream returned a presentation cue");
		require(update.newlyAvailableStreams.empty(),
			"unknown stream was reported as available");
		const auto newlyAvailable =
			engine.setStreams(std::span {&selection, 1});
		require(newlyAvailable == std::vector {selection},
			"bootstrapped visible stream was not reported as available");
		const auto activation = engine.select(selection, 5'000'000);
		require(activation.ready,
			"late-discovered stream was not ready");
		require(activation.currentCue.has_value(),
			"late-discovered stream lost its buffered state");
		require(activation.currentCue->text
				== QStringLiteral("Metadata arrived later"),
			"late-discovered stream returned different text");
	}
}

int main()
{
	testPublishesRowUpdatesWithoutWaitingForAnotherHeader();
	testMagazineEightPageNumber();
	testFullPageCacheRendersReceivedPages();
	testImmediateCuePreparation();
	testContinuouslyDecodedStreamActivatesImmediately();
	testLateMetadataBootstrapsBeforeSelection();
	std::cout << "Teletext subtitle decoder tests passed\n";
	return EXIT_SUCCESS;
}
