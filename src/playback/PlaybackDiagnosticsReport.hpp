#pragma once

#include "HardwareDecoderDevice.hpp"
#include "PlaybackBackendTypes.hpp"
#include "PlaybackResourceMonitor.hpp"
#include "TimeshiftBuffer.hpp"

#include <QString>
#include <QVariantMap>

// What the diagnostics overlay reports about a window's playback.
struct PlaybackDiagnosticsInput
{
	PlaybackDiagnostics backend;
	QString windowSystem;
	HardwareDecoderPreference decoderPreference;
	PlaybackResourceUsage resources;
	int audioPid {-1};
	QString audioLabel;
	bool timeshiftEnabled {};
	bool timeshiftSessionAvailable {};
	TimeshiftRange timeshiftRange;
	bool behindLive {};
	TimeshiftStorageMode timeshiftStorageMode {};
};

// The overlay's rows as text, under the keys the overlay reads.
[[nodiscard]] QVariantMap playbackDiagnosticsReport(const PlaybackDiagnosticsInput& input);
