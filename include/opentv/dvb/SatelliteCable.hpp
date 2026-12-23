#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace opentv
{
	// How a tuner's cable carries satellite signals.
	enum class SatelliteDistribution
	{
		// A universal LNB, directly or through a DiSEqC 1.0 switch; the
		// tuner selects polarisation and band with voltage and tone.
		Diseqc,
		// Single-cable distribution after EN 50494 (Unicable I, SCR).
		Unicable,
		// Single-cable distribution after EN 50607 (JESS, Unicable II).
		Jess
	};

	struct UniversalLnb
	{
		unsigned int lowOscillatorKhz {9750000};
		unsigned int highOscillatorKhz {10600000};
		unsigned int switchKhz {11700000};

		bool operator==(const UniversalLnb&) const = default;
	};

	// How a tuner reaches one satellite.
	struct SatelliteRouting
	{
		SatelliteDistribution distribution {SatelliteDistribution::Diseqc};
		// DiSEqC: -1 without a switch, 0–3 for switch inputs A–D.
		// Unicable: position 0–1 (A, B). JESS: position 0–63.
		int input {-1};
		// Unicable and JESS: the user band, 0-based (Unicable 0–7, JESS 0–31),
		// and its centre frequency.
		int userBand {};
		unsigned int userBandFrequencyKhz {};
		std::optional<std::uint8_t> pin;
		UniversalLnb lnb;

		bool operator==(const SatelliteRouting&) const = default;
	};

	enum class LnbVoltage
	{
		Off,
		Volt13,
		Volt18
	};

	// The LNB and switch state a tuner needs on a cable it shares with other
	// tuners through a splitter. Tuners on one cable can only work at the
	// same time while they need the same state.
	struct LnbState
	{
		int input {-1};
		bool horizontal {};
		bool highBand {};

		bool operator==(const LnbState&) const = default;
	};

	// What tuning one transponder through a routing takes.
	struct SatelliteTuningPlan
	{
		bool valid {};
		std::string error;
		// The frequency the frontend tunes, after the LNB or the single-cable
		// converter.
		unsigned int frontendFrequencyKhz {};
		// The cable state while receiving. For single-cable distributions the
		// voltage is the idle 13 V and the tone stays off.
		LnbVoltage voltage {LnbVoltage::Volt13};
		bool tone {};
		bool horizontal {};
		bool highBand {};
		// A DiSEqC switch command, or the single-cable channel-change
		// command; empty when nothing is sent.
		std::vector<std::uint8_t> command;
		// The command is a single-cable command: it is sent at 18 V, after
		// which the cable returns to 13 V.
		bool singleCable {};
	};

	// Enigma2 polarisation: 0 horizontal, 1 vertical, 2 circular left,
	// 3 circular right. Horizontal and circular right use 18 V.
	[[nodiscard]] bool horizontalPolarization(int polarization);

	[[nodiscard]] SatelliteTuningPlan planSatelliteTuning(
		unsigned int frequencyKhz,
		int polarization,
		const SatelliteRouting& routing);

	// The state a tuner needs on a shared cable, or none when tuners on the
	// cable work independently (single-cable distributions).
	[[nodiscard]] std::optional<LnbState> sharedCableState(
		unsigned int frequencyKhz,
		int polarization,
		const SatelliteRouting& routing);

	// Reads a stored satellite input ("Direct", "A"–"D", "1"–"64") for a
	// distribution; none for "Disabled" and values the distribution cannot
	// use. Letters and numbers are both accepted, so a changed distribution
	// keeps working inputs.
	[[nodiscard]] std::optional<int> parseSatelliteInput(
		std::string_view value,
		SatelliteDistribution distribution);

	// A short English description for logs, such as "DiSEqC A" or
	// "Unicable position A, user band 3 at 1680 MHz".
	[[nodiscard]] std::string describeRouting(const SatelliteRouting& routing);

	// The highest input, user band and the user-band frequency range of a
	// distribution.
	[[nodiscard]] int maximumSatelliteInput(SatelliteDistribution distribution);
	[[nodiscard]] int maximumUserBand(SatelliteDistribution distribution);
	inline constexpr unsigned int MinimumUserBandFrequencyKhz {950000};
	inline constexpr unsigned int MaximumUserBandFrequencyKhz {2200000};
}
