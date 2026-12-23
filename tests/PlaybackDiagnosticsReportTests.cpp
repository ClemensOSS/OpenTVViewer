#include "PlaybackDiagnosticsReport.hpp"

#include <cassert>

int main()
{
	PlaybackDiagnosticsInput input;
	input.backend.backend = "GStreamer";
	input.backend.decodedWidth = 1920;
	input.backend.decodedHeight = 1080;
	input.backend.frameRate = 50.0;
	input.backend.decodedFrames = 100;
	input.backend.renderedFrames = 99;
	input.decoderPreference.mode = HardwareDecoderMode::Software;
	input.resources.processCpu = 12.34;
	input.resources.gpu = 7;
	input.audioPid = 0x1406;
	input.audioLabel = QStringLiteral("deu");
	input.timeshiftEnabled = true;
	input.timeshiftSessionAvailable = true;
	input.timeshiftRange = {.earliestMilliseconds = 0, .liveMilliseconds = 61000,
		.retainedBytes = 3ULL * 1024 * 1024, .available = true};
	input.timeshiftStorageMode = TimeshiftStorageMode::Memory;

	auto report = playbackDiagnosticsReport(input);
	assert(report.value(QStringLiteral("backend")).toString() == QStringLiteral("GStreamer"));
	assert(report.value(QStringLiteral("decoder")).toString() == QStringLiteral("Unavailable"));
	assert(report.value(QStringLiteral("requestedDecoding")).toString() == QStringLiteral("Software only"));
	assert(report.value(QStringLiteral("resolution")).toString() == QStringLiteral("1920 × 1080"));
	assert(report.value(QStringLiteral("frameRate")).toString() == QStringLiteral("50.00 fps"));
	assert(report.value(QStringLiteral("frames")).toString() == QStringLiteral("100 decoded / 99 rendered"));
	assert(report.value(QStringLiteral("audioTrack")).toString() == QStringLiteral("deu · PID 0x1406 (5126)"));
	assert(report.value(QStringLiteral("processCpu")).toString() == QStringLiteral("12.3%"));
	assert(report.value(QStringLiteral("gpuUsage")).toString() == QStringLiteral("7% GPU"));
	assert(report.value(QStringLiteral("timeshiftState")).toString() == QStringLiteral("Live edge"));
	assert(report.value(QStringLiteral("timeshiftCache")).toString() == QStringLiteral("61 s / 3 MiB / RAM"));

	input.behindLive = true;
	assert(playbackDiagnosticsReport(input).value(QStringLiteral("timeshiftState")).toString()
		== QStringLiteral("Delayed"));
	input.timeshiftEnabled = false;
	input.audioPid = -1;
	report = playbackDiagnosticsReport(input);
	assert(report.value(QStringLiteral("timeshiftState")).toString() == QStringLiteral("Disabled"));
	assert(report.value(QStringLiteral("audioTrack")).toString() == QStringLiteral("Unavailable"));
	return 0;
}
