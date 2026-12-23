#include "opentv/dvb/SatelliteCable.hpp"

#include <cassert>
#include <cstdint>
#include <vector>

namespace
{
	using Bytes = std::vector<std::uint8_t>;
	constexpr int Horizontal = 0;
	constexpr int Vertical = 1;

	void testDiseqc()
	{
		// Low band horizontal through switch input A.
		auto plan = opentv::planSatelliteTuning(11362000, Horizontal, {.input = 0});
		assert(plan.valid);
		assert(plan.frontendFrequencyKhz == 1612000);
		assert(plan.voltage == opentv::LnbVoltage::Volt18);
		assert(!plan.tone);
		assert(!plan.singleCable);
		assert((plan.command == Bytes {0xe0, 0x10, 0x38, 0xf2}));

		// High band vertical through input B.
		plan = opentv::planSatelliteTuning(12187500, Vertical, {.input = 1});
		assert(plan.valid);
		assert(plan.frontendFrequencyKhz == 1587500);
		assert(plan.voltage == opentv::LnbVoltage::Volt13);
		assert(plan.tone);
		assert((plan.command == Bytes {0xe0, 0x10, 0x38, 0xf5}));

		// Without a switch nothing is sent.
		plan = opentv::planSatelliteTuning(11362000, Horizontal, {});
		assert(plan.valid && plan.command.empty());

		assert(!opentv::planSatelliteTuning(11362000, Horizontal, {.input = 4}).valid);
	}

	void testUnicable()
	{
		// IF 1612 MHz + user band 1210 MHz = 2822 MHz, rounded to 2824 MHz:
		// T = 706 - 350 = 356.
		auto plan = opentv::planSatelliteTuning(11362000, Horizontal, {
			.distribution = opentv::SatelliteDistribution::Unicable,
			.input = 0,
			.userBand = 0,
			.userBandFrequencyKhz = 1210000,
			.pin = {},
			.lnb = {}
		});
		assert(plan.valid);
		assert(plan.singleCable);
		assert(plan.voltage == opentv::LnbVoltage::Volt13 && !plan.tone);
		assert(plan.frontendFrequencyKhz == 1212000);
		assert((plan.command == Bytes {0xe0, 0x10, 0x5a, 0x09, 0x64}));

		// High band vertical, position B, user band 3 with a PIN:
		// 1587.5 + 1680 = 3267.5 MHz, rounded to 3268 MHz: T = 817 - 350 = 467.
		plan = opentv::planSatelliteTuning(12187500, Vertical, {
			.distribution = opentv::SatelliteDistribution::Unicable,
			.input = 1,
			.userBand = 2,
			.userBandFrequencyKhz = 1680000,
			.pin = std::uint8_t {0x2a},
			.lnb = {}
		});
		assert(plan.valid);
		assert(plan.frontendFrequencyKhz == 1680500);
		assert((plan.command == Bytes {0xe0, 0x10, 0x5c, 0x55, 0xd3, 0x2a}));

		const opentv::SatelliteRouting unicable {
			.distribution = opentv::SatelliteDistribution::Unicable,
			.input = 0,
			.userBand = 0,
			.userBandFrequencyKhz = 1210000,
			.pin = {},
			.lnb = {}
		};
		auto invalid = unicable;
		invalid.userBand = 8;
		assert(!opentv::planSatelliteTuning(11362000, Horizontal, invalid).valid);
		invalid = unicable;
		invalid.input = 2;
		assert(!opentv::planSatelliteTuning(11362000, Horizontal, invalid).valid);
		invalid = unicable;
		invalid.userBandFrequencyKhz = 900000;
		assert(!opentv::planSatelliteTuning(11362000, Horizontal, invalid).valid);
		assert(!opentv::sharedCableState(11362000, Horizontal, unicable).has_value());
	}

	void testJess()
	{
		// T = 1612 - 100 = 1512 (0x5e8).
		auto plan = opentv::planSatelliteTuning(11362000, Horizontal, {
			.distribution = opentv::SatelliteDistribution::Jess,
			.input = 0,
			.userBand = 4,
			.userBandFrequencyKhz = 1050000,
			.pin = {},
			.lnb = {}
		});
		assert(plan.valid);
		assert(plan.singleCable);
		assert(plan.frontendFrequencyKhz == 1050000);
		assert((plan.command == Bytes {0x70, 0x25, 0xe8, 0x02}));

		// IF 1587.5 MHz rounds to 1588 MHz: T = 1488 (0x5d0); the frontend
		// tunes 0.5 MHz above the user band.
		plan = opentv::planSatelliteTuning(12187500, Vertical, {
			.distribution = opentv::SatelliteDistribution::Jess,
			.input = 3,
			.userBand = 31,
			.userBandFrequencyKhz = 1050000,
			.pin = std::uint8_t {7},
			.lnb = {}
		});
		assert(plan.valid);
		assert(plan.frontendFrequencyKhz == 1050500);
		assert((plan.command == Bytes {0x71, 0xfd, 0xd0, 0x0d, 0x07}));

		assert(!opentv::planSatelliteTuning(11362000, Horizontal, {
			.distribution = opentv::SatelliteDistribution::Jess,
			.input = 0,
			.userBand = 32,
			.userBandFrequencyKhz = 1050000,
			.pin = {},
			.lnb = {}
		}).valid);
	}

	void testSharedCableState()
	{
		const auto low = opentv::sharedCableState(11362000, Horizontal, {.input = 1});
		const auto otherTransponder = opentv::sharedCableState(11494000, Horizontal, {.input = 1});
		const auto high = opentv::sharedCableState(12187500, Horizontal, {.input = 1});
		const auto vertical = opentv::sharedCableState(11362000, Vertical, {.input = 1});
		const auto otherInput = opentv::sharedCableState(11362000, Horizontal, {.input = 0});
		assert(low && otherTransponder && high && vertical && otherInput);
		assert(*low == *otherTransponder);
		assert(!(*low == *high));
		assert(!(*low == *vertical));
		assert(!(*low == *otherInput));
	}

	void testParseSatelliteInput()
	{
		using opentv::SatelliteDistribution;
		using opentv::parseSatelliteInput;
		assert(parseSatelliteInput("Direct", SatelliteDistribution::Diseqc) == -1);
		assert(parseSatelliteInput("D", SatelliteDistribution::Diseqc) == 3);
		assert(parseSatelliteInput("4", SatelliteDistribution::Diseqc) == 3);
		assert(!parseSatelliteInput("5", SatelliteDistribution::Diseqc));
		assert(!parseSatelliteInput("Disabled", SatelliteDistribution::Diseqc));
		assert(parseSatelliteInput("Direct", SatelliteDistribution::Unicable) == 0);
		assert(parseSatelliteInput("B", SatelliteDistribution::Unicable) == 1);
		assert(!parseSatelliteInput("C", SatelliteDistribution::Unicable));
		assert(parseSatelliteInput("C", SatelliteDistribution::Jess) == 2);
		assert(parseSatelliteInput("64", SatelliteDistribution::Jess) == 63);
		assert(!parseSatelliteInput("65", SatelliteDistribution::Jess));
		assert(!parseSatelliteInput("0", SatelliteDistribution::Jess));
		assert(!parseSatelliteInput("", SatelliteDistribution::Jess));
		assert(!parseSatelliteInput("1x", SatelliteDistribution::Jess));
	}
}

int main()
{
	testDiseqc();
	testUnicable();
	testJess();
	testSharedCableState();
	testParseSatelliteInput();
	return 0;
}
