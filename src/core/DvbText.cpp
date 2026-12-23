#include "opentv/core/DvbText.hpp"

#include <iconv.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdint>
#include <string_view>
#include <vector>

namespace
{
	struct EncodingSelection
	{
		std::string encoding {"ISO_6937"};
		std::size_t offset {};
		bool allowLatinFallback {};
	};

	struct DecodedText
	{
		std::string text;
		int errors {};
	};

	[[nodiscard]] std::uint8_t toInteger(std::byte value)
	{
		return std::to_integer<std::uint8_t>(value);
	}

	[[nodiscard]] EncodingSelection selectEncoding(
		std::span<const std::byte> data)
	{
		if (data.empty() || toInteger(data.front()) >= 0x20U)
		{
			return {.allowLatinFallback = true};
		}

		static constexpr std::array<std::string_view, 16> Iso8859Selectors {
			"",
			"ISO-8859-5",
			"ISO-8859-6",
			"ISO-8859-7",
			"ISO-8859-8",
			"ISO-8859-9",
			"ISO-8859-10",
			"ISO-8859-11",
			"",
			"ISO-8859-13",
			"ISO-8859-14",
			"ISO-8859-15",
			"",
			"",
			"",
			""
		};
		const auto selector = toInteger(data.front());
		if (selector < Iso8859Selectors.size()
			&& !Iso8859Selectors[selector].empty())
		{
			return {
				.encoding = std::string(Iso8859Selectors[selector]),
				.offset = 1
			};
		}
		if (selector == 0x10U
			&& data.size() >= 3
			&& data[1] == std::byte {0})
		{
			const auto part = toInteger(data[2]);
			if (part >= 1 && part <= 16 && part != 12)
			{
				return {
					.encoding = "ISO-8859-" + std::to_string(part),
					.offset = 3
				};
			}
		}
		switch (selector)
		{
			case 0x11:
				return {.encoding = "UTF-16BE", .offset = 1};
			case 0x12:
				return {.encoding = "EUC-KR", .offset = 1};
			case 0x13:
				return {.encoding = "GB2312", .offset = 1};
			case 0x14:
				return {.encoding = "BIG5", .offset = 1};
			case 0x15:
				return {.encoding = "UTF-8", .offset = 1};
			default:
				return {.offset = 1};
		}
	}

	void appendReplacement(
		std::vector<char>& output,
		std::size_t& offset)
	{
		output[offset++] = static_cast<char>(0xef);
		output[offset++] = static_cast<char>(0xbf);
		output[offset++] = static_cast<char>(0xbd);
	}

	[[nodiscard]] DecodedText convertToUtf8(
		std::span<const std::byte> data,
		const std::string& encoding)
	{
		auto converter = iconv_open("UTF-8", encoding.c_str());
		if (converter == reinterpret_cast<iconv_t>(-1))
		{
			return {};
		}

		std::vector<char> input;
		input.reserve(data.size());
		for (const auto value : data)
		{
			input.push_back(static_cast<char>(toInteger(value)));
		}
		auto inputPointer = input.data();
		auto inputRemaining = input.size();
		std::vector<char> output(
			std::max<std::size_t>(32, data.size() * 4 + 4));
		auto outputOffset = std::size_t {};
		auto errors = 0;
		while (inputRemaining > 0)
		{
			auto outputPointer = output.data() + outputOffset;
			auto outputRemaining = output.size() - outputOffset;
			const auto result = iconv(
				converter,
				&inputPointer,
				&inputRemaining,
				&outputPointer,
				&outputRemaining);
			outputOffset = output.size() - outputRemaining;
			if (result != static_cast<std::size_t>(-1))
			{
				continue;
			}
			if (errno == E2BIG)
			{
				output.resize(output.size() * 2);
				continue;
			}
			if (outputOffset + 3 > output.size())
			{
				output.resize(output.size() * 2);
			}
			appendReplacement(output, outputOffset);
			++errors;
			++inputPointer;
			--inputRemaining;
			iconv(converter, nullptr, nullptr, nullptr, nullptr);
		}
		iconv_close(converter);
		return {
			.text = std::string(output.data(), outputOffset),
			.errors = errors
		};
	}

	[[nodiscard]] int suspiciousDefaultCharacterCount(
		std::string_view text)
	{
		static constexpr std::array<std::string_view, 6> SuspiciousCharacters {
			"\xc2\xa9",       // © from an unlabelled Latin Ó
			"\xc3\xa6",       // æ from an unlabelled Latin ñ
			"\xe2\x84\xa6",   // Ω from an unlabelled Latin à
			"\xe2\x80\x9c",   // “ from an unlabelled Latin ª
			"\xc2\xb9",       // ¹ from an unlabelled Latin Ñ
			"\xc3\xbe"        // þ from an unlabelled Latin ü
		};
		auto count = 0;
		for (const auto character : SuspiciousCharacters)
		{
			auto offset = std::size_t {};
			while ((offset = text.find(character, offset)) != std::string_view::npos)
			{
				++count;
				offset += character.size();
			}
		}
		return count;
	}

	void appendSpace(std::string& output)
	{
		if (!output.empty() && output.back() != ' ')
		{
			output.push_back(' ');
		}
	}

	[[nodiscard]] std::string removeDvbControls(std::string_view text)
	{
		std::string output;
		output.reserve(text.size());
		for (auto index = std::size_t {}; index < text.size();)
		{
			const auto value = static_cast<std::uint8_t>(text[index]);
			if (value < 0x20U || value == 0x7fU)
			{
				if (value == 0x0aU)
				{
					appendSpace(output);
				}
				++index;
				continue;
			}
			if (value == 0xc2U
				&& index + 1 < text.size())
			{
				const auto control =
					static_cast<std::uint8_t>(text[index + 1]);
				if (control >= 0x80U && control <= 0x9fU)
				{
					if (control == 0x8aU)
					{
						appendSpace(output);
					}
					index += 2;
					continue;
				}
			}
			output.push_back(text[index]);
			++index;
		}
		return output;
	}
}

std::string opentv::decodeDvbText(std::span<const std::byte> data)
{
	if (data.empty())
	{
		return {};
	}
	const auto selection = selectEncoding(data);
	if (selection.offset >= data.size())
	{
		return {};
	}
	const auto encodedText = data.subspan(selection.offset);
	auto decoded = convertToUtf8(encodedText, selection.encoding);
	if (selection.allowLatinFallback)
	{
		auto latinFallback = convertToUtf8(encodedText, "ISO-8859-15");
		const auto decodedSuspiciousCharacters =
			suspiciousDefaultCharacterCount(decoded.text);
		const auto fallbackSuspiciousCharacters =
			suspiciousDefaultCharacterCount(latinFallback.text);
		if (latinFallback.errors < decoded.errors
			|| (latinFallback.errors == decoded.errors
				&& fallbackSuspiciousCharacters
					< decodedSuspiciousCharacters))
		{
			decoded = std::move(latinFallback);
		}
	}
	return removeDvbControls(decoded.text);
}
