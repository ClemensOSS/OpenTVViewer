#pragma once

#include <QString>
#include <QVector>

#include <optional>

enum class HardwareDecoderApi
{
	Vaapi,
	Cuda
};

struct HardwareDecoderDevice
{
	QString id;
	QString label;
	HardwareDecoderApi api {HardwareDecoderApi::Vaapi};
	QString devicePath;
	int deviceIndex {-1};
	bool operator==(const HardwareDecoderDevice&) const = default;
};

enum class HardwareDecoderMode
{
	Automatic,
	Software,
	Device
};

struct HardwareDecoderPreference
{
	HardwareDecoderMode mode {HardwareDecoderMode::Automatic};
	QString requestedDeviceId;
	std::optional<HardwareDecoderDevice> device;
	bool operator==(const HardwareDecoderPreference&) const = default;
};

[[nodiscard]] QVector<HardwareDecoderDevice> detectHardwareDecoderDevices();
[[nodiscard]] std::optional<HardwareDecoderDevice> hardwareDecoderDevice(
	const QVector<HardwareDecoderDevice>& devices,
	const QString& id);
[[nodiscard]] QString hardwareDecoderApiName(HardwareDecoderApi api);
[[nodiscard]] HardwareDecoderPreference resolveHardwareDecoderPreference(
	const QVector<HardwareDecoderDevice>& devices, bool softwareOnly,
	const QString& requestedDeviceId, const QString& renderingDeviceId);
