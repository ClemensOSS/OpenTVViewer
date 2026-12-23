#include "opentv/dvb/SatelliteCable.hpp"

#include <charconv>

namespace
{
	struct IntermediateFrequency
	{
		unsigned int frequencyKhz {};
		bool highBand {};
	};

	[[nodiscard]] IntermediateFrequency intermediateFrequency(
		unsigned int frequencyKhz,
		const opentv::UniversalLnb& lnb)
	{
		const auto highBand = frequencyKhz >= lnb.switchKhz;
		const auto oscillatorKhz = highBand
			? lnb.highOscillatorKhz
			: lnb.lowOscillatorKhz;
		return {
			.frequencyKhz = frequencyKhz > oscillatorKhz
				? frequencyKhz - oscillatorKhz
				: oscillatorKhz - frequencyKhz,
			.highBand = highBand
		};
	}

	[[nodiscard]] opentv::SatelliteTuningPlan invalid(std::string error)
	{
		opentv::SatelliteTuningPlan plan;
		plan.error = std::move(error);
		return plan;
	}

	// EN 50494: the converter mixes with an oscillator in 4 MHz steps;
	// T selects it, rounded to the nearest step like Enigma2 does.
	[[nodiscard]] opentv::SatelliteTuningPlan planUnicable(
		const IntermediateFrequency& intermediate,
		bool horizontal,
		const opentv::SatelliteRouting& routing)
	{
		constexpr unsigned int stepKhz = 4000;
		constexpr unsigned int offsetSteps = 350;
		const auto mixKhz = intermediate.frequencyKhz + routing.userBandFrequencyKhz;
		const auto steps = (mixKhz + stepKhz / 2) / stepKhz;
		if (steps < offsetSteps || steps - offsetSteps > 1023)
		{
			return invalid("The transponder is outside the Unicable tuning range");
		}
		const auto word = steps - offsetSteps;
		opentv::SatelliteTuningPlan plan;
		plan.valid = true;
		plan.frontendFrequencyKhz = steps * stepKhz - intermediate.frequencyKhz;
		plan.singleCable = true;
		const auto data1 = static_cast<std::uint8_t>(
			(static_cast<unsigned int>(routing.userBand) & 0x07U) << 5U
			| (static_cast<unsigned int>(routing.input) & 0x01U) << 4U
			| (horizontal ? 1U : 0U) << 3U
			| (intermediate.highBand ? 1U : 0U) << 2U
			| ((word >> 8U) & 0x03U));
		const auto data2 = static_cast<std::uint8_t>(word & 0xffU);
		plan.command = {0xe0, 0x10, static_cast<std::uint8_t>(routing.pin ? 0x5c : 0x5a),
			data1, data2};
		if (routing.pin)
		{
			plan.command.push_back(*routing.pin);
		}
		return plan;
	}

	// EN 50607: T is the intermediate frequency in 1 MHz steps.
	[[nodiscard]] opentv::SatelliteTuningPlan planJess(
		const IntermediateFrequency& intermediate,
		bool horizontal,
		const opentv::SatelliteRouting& routing)
	{
		constexpr unsigned int stepKhz = 1000;
		constexpr unsigned int offsetSteps = 100;
		const auto steps = (intermediate.frequencyKhz + stepKhz / 2) / stepKhz;
		if (steps < offsetSteps || steps - offsetSteps > 2047)
		{
			return invalid("The transponder is outside the JESS tuning range");
		}
		const auto word = steps - offsetSteps;
		opentv::SatelliteTuningPlan plan;
		plan.valid = true;
		plan.frontendFrequencyKhz = routing.userBandFrequencyKhz
			+ steps * stepKhz - intermediate.frequencyKhz;
		plan.singleCable = true;
		const auto data1 = static_cast<std::uint8_t>(
			(static_cast<unsigned int>(routing.userBand) & 0x1fU) << 3U
			| ((word >> 8U) & 0x07U));
		const auto data2 = static_cast<std::uint8_t>(word & 0xffU);
		const auto data3 = static_cast<std::uint8_t>(
			(static_cast<unsigned int>(routing.input) & 0x3fU) << 2U
			| (horizontal ? 1U : 0U) << 1U
			| (intermediate.highBand ? 1U : 0U));
		plan.command = {static_cast<std::uint8_t>(routing.pin ? 0x71 : 0x70),
			data1, data2, data3};
		if (routing.pin)
		{
			plan.command.push_back(*routing.pin);
		}
		return plan;
	}
}

bool opentv::horizontalPolarization(int polarization)
{
	return polarization == 0 || polarization == 3;
}

int opentv::maximumSatelliteInput(SatelliteDistribution distribution)
{
	switch (distribution)
	{
		case SatelliteDistribution::Unicable: return 1;
		case SatelliteDistribution::Jess: return 63;
		case SatelliteDistribution::Diseqc: break;
	}
	return 3;
}

int opentv::maximumUserBand(SatelliteDistribution distribution)
{
	switch (distribution)
	{
		case SatelliteDistribution::Unicable: return 7;
		case SatelliteDistribution::Jess: return 31;
		case SatelliteDistribution::Diseqc: break;
	}
	return -1;
}

opentv::SatelliteTuningPlan opentv::planSatelliteTuning(
	unsigned int frequencyKhz,
	int polarization,
	const SatelliteRouting& routing)
{
	const auto horizontal = horizontalPolarization(polarization);
	const auto intermediate = intermediateFrequency(frequencyKhz, routing.lnb);
	const auto maximumInput = maximumSatelliteInput(routing.distribution);
	const auto minimumInput = routing.distribution == SatelliteDistribution::Diseqc ? -1 : 0;
	if (routing.input < minimumInput || routing.input > maximumInput)
	{
		return invalid("Invalid satellite input");
	}

	SatelliteTuningPlan plan;
	if (routing.distribution == SatelliteDistribution::Diseqc)
	{
		plan.valid = true;
		plan.frontendFrequencyKhz = intermediate.frequencyKhz;
		plan.voltage = horizontal ? LnbVoltage::Volt18 : LnbVoltage::Volt13;
		plan.tone = intermediate.highBand;
		if (routing.input >= 0)
		{
			// DiSEqC 1.0 committed switch: write port group N0.
			plan.command = {0xe0, 0x10, 0x38, static_cast<std::uint8_t>(
				0xf0U
				| static_cast<unsigned int>(routing.input) << 2U
				| (horizontal ? 0x02U : 0U)
				| (intermediate.highBand ? 0x01U : 0U))};
		}
	}
	else
	{
		if (routing.userBand < 0 || routing.userBand > maximumUserBand(routing.distribution))
		{
			return invalid("Invalid user band");
		}
		if (routing.userBandFrequencyKhz < MinimumUserBandFrequencyKhz
			|| routing.userBandFrequencyKhz > MaximumUserBandFrequencyKhz)
		{
			return invalid("Invalid user band frequency");
		}
		plan = routing.distribution == SatelliteDistribution::Unicable
			? planUnicable(intermediate, horizontal, routing)
			: planJess(intermediate, horizontal, routing);
		plan.voltage = LnbVoltage::Volt13;
		plan.tone = false;
	}
	plan.horizontal = horizontal;
	plan.highBand = intermediate.highBand;
	return plan;
}

std::optional<opentv::LnbState> opentv::sharedCableState(
	unsigned int frequencyKhz,
	int polarization,
	const SatelliteRouting& routing)
{
	if (routing.distribution != SatelliteDistribution::Diseqc)
	{
		return std::nullopt;
	}
	return LnbState {
		.input = routing.input,
		.horizontal = horizontalPolarization(polarization),
		.highBand = intermediateFrequency(frequencyKhz, routing.lnb).highBand
	};
}

std::optional<int> opentv::parseSatelliteInput(
	std::string_view value,
	SatelliteDistribution distribution)
{
	std::optional<int> input;
	if (value == "Direct")
	{
		input = distribution == SatelliteDistribution::Diseqc ? -1 : 0;
	}
	else if (value.size() == 1 && value.front() >= 'A' && value.front() <= 'D')
	{
		input = value.front() - 'A';
	}
	else
	{
		int number = 0;
		const auto* const end = value.data() + value.size();
		const auto [pointer, error] = std::from_chars(value.data(), end, number);
		if (error == std::errc {} && pointer == end && !value.empty() && number >= 1)
		{
			input = number - 1;
		}
	}
	if (!input || *input > maximumSatelliteInput(distribution))
	{
		return std::nullopt;
	}
	return input;
}

std::string opentv::describeRouting(const SatelliteRouting& routing)
{
	if (routing.distribution == SatelliteDistribution::Diseqc)
	{
		return routing.input < 0
			? std::string {"direct LNB"}
			: std::string {"DiSEqC "} + static_cast<char>('A' + routing.input);
	}
	const auto unicable = routing.distribution == SatelliteDistribution::Unicable;
	auto description = std::string {unicable ? "Unicable position " : "JESS position "}
		+ (unicable
			? std::string(1, static_cast<char>('A' + routing.input))
			: std::to_string(routing.input + 1))
		+ ", user band " + std::to_string(routing.userBand + 1)
		+ " at " + std::to_string(routing.userBandFrequencyKhz / 1000) + " MHz";
	if (routing.pin)
	{
		description += " with PIN";
	}
	return description;
}
