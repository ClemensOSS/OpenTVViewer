#include "HardwareDecoderDevice.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QLibrary>
#include <QRegularExpression>
#include <QTextStream>

#include <algorithm>

namespace
{
	struct PciDeviceName
	{
		QString vendor;
		QString device;
	};

	[[nodiscard]] QHash<QString, int> cudaDeviceIndices()
	{
		using CudaResult = int;
		using CudaDevice = int;
		using Initialize = CudaResult (*)(unsigned int);
		using DeviceCount = CudaResult (*)(int *);
		using DeviceGet = CudaResult (*)(CudaDevice *, int);
		using DevicePciBusId = CudaResult (*)(
			char *,
			int,
			CudaDevice);

		QLibrary cudaLibrary {QStringLiteral("libcuda.so.1")};
		if (!cudaLibrary.load())
		{
			return {};
		}
		const auto initialize = reinterpret_cast<Initialize>(
			cudaLibrary.resolve("cuInit"));
		const auto deviceCount = reinterpret_cast<DeviceCount>(
			cudaLibrary.resolve("cuDeviceGetCount"));
		const auto deviceGet = reinterpret_cast<DeviceGet>(
			cudaLibrary.resolve("cuDeviceGet"));
		const auto devicePciBusId = reinterpret_cast<DevicePciBusId>(
			cudaLibrary.resolve("cuDeviceGetPCIBusId"));
		int count = 0;
		if (initialize == nullptr
			|| deviceCount == nullptr
			|| deviceGet == nullptr
			|| devicePciBusId == nullptr
			|| initialize(0) != 0
			|| deviceCount(&count) != 0)
		{
			return {};
		}
		QHash<QString, int> indices;
		for (auto index = 0; index < count; ++index)
		{
			CudaDevice device = 0;
			char pciBusId[32] {};
			if (deviceGet(&device, index) == 0
				&& devicePciBusId(
					pciBusId,
					static_cast<int>(sizeof(pciBusId)),
					device) == 0)
			{
				indices.insert(
					QString::fromLatin1(pciBusId).toLower(),
					index);
			}
		}
		return indices;
	}

	[[nodiscard]] QString readTextFile(const QString& path)
	{
		QFile file {path};
		if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
		{
			return {};
		}
		return QString::fromUtf8(file.readAll()).trimmed();
	}

	[[nodiscard]] PciDeviceName pciDeviceName(
		quint16 vendorId,
		quint16 deviceId)
	{
		const QStringList databasePaths {
			QStringLiteral("/usr/share/misc/pci.ids"),
			QStringLiteral("/usr/share/hwdata/pci.ids")
		};
		const auto vendorPrefix = QString::number(vendorId, 16)
			.rightJustified(4, QLatin1Char {'0'}) + QStringLiteral("  ");
		const auto devicePrefix = QLatin1Char {'\t'}
			+ QString::number(deviceId, 16)
				.rightJustified(4, QLatin1Char {'0'})
			+ QStringLiteral("  ");
		for (const auto& path : databasePaths)
		{
			QFile file {path};
			if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
			{
				continue;
			}
			PciDeviceName result;
			bool inVendor = false;
			QTextStream input {&file};
			while (!input.atEnd())
			{
				const auto line = input.readLine();
				if (!inVendor)
				{
					if (line.startsWith(vendorPrefix))
					{
						result.vendor = line.mid(vendorPrefix.size()).trimmed();
						inVendor = true;
					}
					continue;
				}
				if (line.startsWith(QLatin1Char {'#'})
					|| line.trimmed().isEmpty())
				{
					continue;
				}
				if (!line.startsWith(QLatin1Char {'\t'}))
				{
					break;
				}
				if (line.startsWith(devicePrefix))
				{
					result.device = line.mid(devicePrefix.size()).trimmed();
					return result;
				}
			}
			if (!result.vendor.isEmpty())
			{
				return result;
			}
		}
		return {};
	}

	[[nodiscard]] QString conciseVendorName(
		quint16 vendorId,
		const QString& databaseName)
	{
		switch (vendorId)
		{
			case 0x1002: return QStringLiteral("AMD");
			case 0x10de: return QStringLiteral("NVIDIA");
			case 0x8086: return QStringLiteral("Intel");
			default:
				return databaseName.isEmpty()
					? QStringLiteral("GPU")
					: databaseName;
		}
	}

	[[nodiscard]] QString pciDisplayAddress(const QString& address)
	{
		return address.startsWith(QStringLiteral("0000:"))
			? address.mid(5)
			: address;
	}
}

QVector<HardwareDecoderDevice> detectHardwareDecoderDevices()
{
#ifndef Q_OS_LINUX
	return {};
#else
	QVector<HardwareDecoderDevice> devices;
	const QDir byPath {QStringLiteral("/dev/dri/by-path")};
	const QRegularExpression renderNodePattern {
		QStringLiteral("^pci-([0-9a-fA-F:.]+)-render$")
	};
	const auto entries = byPath.entryInfoList(
		{QStringLiteral("pci-*-render")},
		QDir::Files | QDir::System | QDir::NoDotAndDotDot,
		QDir::Name);
	for (const auto& entry : entries)
	{
		const auto match = renderNodePattern.match(entry.fileName());
		if (!match.hasMatch())
		{
			continue;
		}
		const auto pciAddress = match.captured(1).toLower();
		const auto sysfsPath = QStringLiteral("/sys/bus/pci/devices/")
			+ pciAddress;
		bool vendorValid = false;
		bool deviceValid = false;
		const auto vendorId = readTextFile(sysfsPath + QStringLiteral("/vendor"))
			.toUShort(&vendorValid, 0);
		const auto deviceId = readTextFile(sysfsPath + QStringLiteral("/device"))
			.toUShort(&deviceValid, 0);
		if (!vendorValid || !deviceValid)
		{
			continue;
		}
		const auto names = pciDeviceName(vendorId, deviceId);
		const auto vendor = conciseVendorName(vendorId, names.vendor);
		const auto device = names.device.isEmpty()
			? QStringLiteral("GPU %1").arg(
				deviceId,
				4,
				16,
				QLatin1Char {'0'})
			: names.device;
		const auto api = vendorId == 0x10de
			? HardwareDecoderApi::Cuda
			: HardwareDecoderApi::Vaapi;
		const auto canonicalPath = entry.canonicalFilePath();
		devices.push_back({
			.id = QStringLiteral("pci:") + pciAddress,
			.label = QStringLiteral("%1 %2 (%3) — %4")
				.arg(
					vendor,
					device,
					pciDisplayAddress(pciAddress),
					hardwareDecoderApiName(api)),
			.api = api,
			.devicePath = canonicalPath.isEmpty()
				? entry.absoluteFilePath()
				: canonicalPath
		});
	}
	std::ranges::sort(
		devices,
		[](const HardwareDecoderDevice& left,
			const HardwareDecoderDevice& right)
		{
			return left.id < right.id;
		});
	const auto cudaIndices = cudaDeviceIndices();
	int cudaDeviceIndex = 0;
	for (auto& device : devices)
	{
		if (device.api == HardwareDecoderApi::Cuda)
		{
			const auto pciAddress = device.id.mid(4);
			device.deviceIndex = cudaIndices.value(
				pciAddress,
				cudaDeviceIndex);
			++cudaDeviceIndex;
		}
	}
	return devices;
#endif
}

std::optional<HardwareDecoderDevice> hardwareDecoderDevice(
	const QVector<HardwareDecoderDevice>& devices,
	const QString& id)
{
	const auto found = std::ranges::find(
		devices,
		id,
		&HardwareDecoderDevice::id);
	if (found == devices.end())
	{
		return std::nullopt;
	}
	return *found;
}

QString hardwareDecoderApiName(HardwareDecoderApi api)
{
	return api == HardwareDecoderApi::Cuda
		? QStringLiteral("NVDEC")
		: QStringLiteral("VA-API");
}

HardwareDecoderPreference resolveHardwareDecoderPreference(
	const QVector<HardwareDecoderDevice>& devices, bool softwareOnly,
	const QString& requestedDeviceId, const QString& renderingDeviceId)
{
	if (softwareOnly)
	{
		return {.mode = HardwareDecoderMode::Software};
	}
	const auto automatic = requestedDeviceId == QStringLiteral("automatic");
	const auto selectedId = automatic ? renderingDeviceId : requestedDeviceId;
	const auto device = hardwareDecoderDevice(devices, selectedId);
	if (automatic && !device)
	{
		return {};
	}
	// Resolve automatic selection centrally so both backends use the renderer's
	// exact device. An explicit selection remains authoritative, even if absent.
	return {.mode = HardwareDecoderMode::Device, .requestedDeviceId = selectedId, .device = device};
}
