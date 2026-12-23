#pragma once

#include "AppController.hpp"
#include "Channel.hpp"
#include "TunerPool.hpp"

#include <vector>

// The tuners that can receive a channel, in tuner order, with the request
// each would use. Reads the application's settings, so call it on the GUI
// thread.
[[nodiscard]] inline std::vector<TunerCandidate> tunerCandidates(
	const AppController& appController,
	const ChannelEntry& channel)
{
	std::vector<TunerCandidate> candidates;
	const auto adapters = appController.adapters();
	for (int tunerIndex = 0; tunerIndex < adapters.size(); ++tunerIndex)
	{
		const auto tuner = adapters[tunerIndex].toMap();
		const auto routing = appController.satelliteRouting(tunerIndex, channel.satellitePosition);
		if (!appController.tunerEnabled(tunerIndex)
			|| !tuner.value(QStringLiteral("accessible")).toBool()
			|| !routing)
		{
			continue;
		}
		candidates.push_back(TunerCandidate {
			.index = tunerIndex,
			.name = tuner.value(QStringLiteral("displayName")).toString(),
			.request = {
				.frontendPath = tuner.value(QStringLiteral("path")).toString().toStdString(),
				.frequencyKhz = channel.frequencyKhz,
				.symbolRate = channel.symbolRate,
				.polarization = channel.polarization,
				.fec = channel.fec,
				.system = channel.system,
				.modulation = channel.modulation,
				.routing = *routing,
				.passive = false,
				.cancelled = {}
			},
			.cableGroup = appController.tunerCableGroup(tunerIndex).toStdString(),
			.cableState = opentv::sharedCableState(
				channel.frequencyKhz, channel.polarization, *routing)
		});
	}
	return candidates;
}
