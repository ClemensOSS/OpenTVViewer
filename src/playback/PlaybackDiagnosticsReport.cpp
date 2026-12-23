#include "PlaybackDiagnosticsReport.hpp"

#include <QCoreApplication>

QVariantMap playbackDiagnosticsReport(const PlaybackDiagnosticsInput& input)
{
	const auto text = [](const std::string& value)
	{
		return value.empty()
			? QCoreApplication::translate("PlaybackController", "Unavailable")
			: QString::fromStdString(value);
	};
	const auto& resourceUsage = input.resources;
	const auto processCpu = resourceUsage.processCpu.has_value()
		? QStringLiteral("%1%").arg(
			*resourceUsage.processCpu,
			0,
			'f',
			1)
		: QCoreApplication::translate("PlaybackController", "Unavailable");
	QString gpuUsage = QCoreApplication::translate("PlaybackController", "Unavailable");
	if (resourceUsage.gpu.has_value())
	{
		gpuUsage = QStringLiteral("%1% GPU").arg(*resourceUsage.gpu);
		if (resourceUsage.videoDecoder.has_value())
		{
			gpuUsage += QStringLiteral(" / %1% video decode")
				.arg(*resourceUsage.videoDecoder);
		}
	}
	const auto audioTrack = input.audioPid >= 0
		? QStringLiteral("%1 · PID 0x%2 (%3)")
			.arg(input.audioLabel)
			.arg(input.audioPid, 4, 16, QLatin1Char {'0'})
			.arg(input.audioPid)
		: QCoreApplication::translate("PlaybackController", "Unavailable");
	const auto audioTiming = QStringLiteral(
		"%1 PTS jumps (last %2 ms) / %3 discontinuities / "
		"%4 gaps / %5 corrupt")
		.arg(input.backend.audioTimestampJumps)
		.arg(
			input.backend.lastAudioTimestampJumpMilliseconds,
			0,
			'f',
			1)
		.arg(input.backend.audioDiscontinuities)
		.arg(input.backend.audioGapBuffers)
		.arg(input.backend.audioCorruptedBuffers);
	const auto& timeshiftRange = input.timeshiftRange;
	const auto timeshiftState = !input.timeshiftEnabled
		? QCoreApplication::translate("PlaybackController", "Disabled")
		: !input.timeshiftSessionAvailable
			? QCoreApplication::translate("PlaybackController", "Unavailable")
			: !timeshiftRange.available
				? QCoreApplication::translate("PlaybackController", "Buffering")
				: input.behindLive
					? QCoreApplication::translate("PlaybackController", "Delayed")
					: QCoreApplication::translate("PlaybackController", "Live edge");
	const auto timeshiftCache = timeshiftRange.available
		? QStringLiteral("%1 s / %2 MiB / %3")
			.arg(
				(timeshiftRange.liveMilliseconds
					- timeshiftRange.earliestMilliseconds) / 1000)
			.arg(timeshiftRange.retainedBytes / (1024ULL * 1024ULL))
			.arg(
				input.timeshiftStorageMode
					== TimeshiftStorageMode::Memory
						? QCoreApplication::translate("PlaybackController", "RAM")
						: QCoreApplication::translate("PlaybackController", "File"))
		: QCoreApplication::translate("PlaybackController", "Unavailable");
	return QVariantMap {
		{QStringLiteral("backend"), text(input.backend.backend)},
		{QStringLiteral("windowSystem"), input.windowSystem},
		{
			QStringLiteral("requestedDecoding"),
			input.decoderPreference.mode == HardwareDecoderMode::Software
				? QCoreApplication::translate("PlaybackController", "Software only")
				: input.decoderPreference.mode
					== HardwareDecoderMode::Automatic
						? QCoreApplication::translate("PlaybackController", "Automatic")
						: input.decoderPreference.device.has_value()
							? input.decoderPreference.device->label
							: QCoreApplication::translate("PlaybackController", 
								"Unavailable device; software fallback")
		},
		{
			QStringLiteral("hardwareDecoding"),
			input.backend.hardwareDecodingKnown
				? (input.backend.hardwareDecoding
					? QCoreApplication::translate("PlaybackController", "Active")
					: QCoreApplication::translate("PlaybackController", "Not active"))
				: QCoreApplication::translate("PlaybackController", "Managed internally")
		},
		{QStringLiteral("decoder"), text(input.backend.decoder)},
		{QStringLiteral("device"), text(input.backend.decodingDevice)},
		{QStringLiteral("codec"), text(input.backend.codec)},
		{QStringLiteral("profile"), text(input.backend.profile)},
		{
			QStringLiteral("resolution"),
			input.backend.decodedWidth > 0
				&& input.backend.decodedHeight > 0
				? QStringLiteral("%1 × %2")
					.arg(input.backend.decodedWidth)
					.arg(input.backend.decodedHeight)
				: QCoreApplication::translate("PlaybackController", "Unavailable")
		},
		{
			QStringLiteral("frameRate"),
			input.backend.frameRate > 0.0
				? QStringLiteral("%1 fps").arg(
					input.backend.frameRate,
					0,
					'f',
					2)
				: QCoreApplication::translate("PlaybackController", "Unavailable")
		},
		{QStringLiteral("scanType"), text(input.backend.scanType)},
		{QStringLiteral("pixelFormat"), text(input.backend.pixelFormat)},
		{QStringLiteral("colorSpace"), text(input.backend.colorSpace)},
		{QStringLiteral("colorRange"), text(input.backend.colorRange)},
		{QStringLiteral("renderingPath"), text(input.backend.renderingPath)},
		{
			QStringLiteral("frames"),
			QStringLiteral("%1 decoded / %2 rendered")
				.arg(input.backend.decodedFrames)
				.arg(input.backend.renderedFrames)
		},
		{QStringLiteral("audioTrack"), audioTrack},
		{QStringLiteral("audioCodec"), text(input.backend.audioCodec)},
		{QStringLiteral("audioDecoder"), text(input.backend.audioDecoder)},
		{QStringLiteral("audioFormat"), text(input.backend.audioFormat)},
		{QStringLiteral("audioOutput"), text(input.backend.audioOutput)},
		{
			QStringLiteral("audioSinkStatistics"),
			text(input.backend.audioSinkStatistics)
		},
		{
			QStringLiteral("audioFrames"),
			input.backend.decodedAudioFrames > 0
				? QString::number(input.backend.decodedAudioFrames)
				: QCoreApplication::translate("PlaybackController", "Unavailable")
		},
		{QStringLiteral("audioTiming"), audioTiming},
		{
			QStringLiteral("inputQueueStatistics"),
			text(input.backend.inputQueueStatistics)
		},
		{
			QStringLiteral("videoQueueStatistics"),
			text(input.backend.videoQueueStatistics)
		},
		{
			QStringLiteral("audioQueueStatistics"),
			text(input.backend.audioQueueStatistics)
		},
		{QStringLiteral("timeshiftState"), timeshiftState},
		{QStringLiteral("timeshiftCache"), timeshiftCache},
		{QStringLiteral("processCpu"), processCpu},
		{QStringLiteral("gpuUsage"), gpuUsage}
	};
}
