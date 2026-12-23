#include "TunerSettings.hpp"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QHash>
#include <QSet>
#include <QSettings>

#include <array>
#include <functional>

namespace
{
	using OptionLookup = std::function<QVariant(int, const QString&)>;

	const QString Own {QStringLiteral("own")};
	const QString Shared {QStringLiteral("shared")};
	const QString Same {QStringLiteral("same")};
	const QString Diseqc {QStringLiteral("diseqc")};
	const QString Unicable {QStringLiteral("unicable")};
	const QString Jess {QStringLiteral("jess")};

	const QStringList ScanInputs {
		QStringLiteral("horizontalLow"),
		QStringLiteral("verticalLow"),
		QStringLiteral("horizontalHigh"),
		QStringLiteral("verticalHigh")
	};

	[[nodiscard]] QString tr(const char *text)
	{
		return QCoreApplication::translate("TunerSettings", text);
	}

	[[nodiscard]] opentv::SatelliteDistribution distributionFromName(const QString& name)
	{
		if (name == Unicable)
		{
			return opentv::SatelliteDistribution::Unicable;
		}
		if (name == Jess)
		{
			return opentv::SatelliteDistribution::Jess;
		}
		return opentv::SatelliteDistribution::Diseqc;
	}

	// The tuner whose setup applies, given how options are looked up.
	[[nodiscard]] int setupTunerOf(const OptionLookup& option, int tunerIndex, int count)
	{
		if (option(tunerIndex, TunerSettings::Connection).toString() == Own)
		{
			return tunerIndex;
		}
		const auto followed = option(tunerIndex, TunerSettings::ConnectionTuner).toInt();
		if (followed < 0 || followed >= count || followed == tunerIndex
			|| option(followed, TunerSettings::Connection).toString() != Own)
		{
			return tunerIndex;
		}
		return followed;
	}

	[[nodiscard]] int cableOwnerOf(const OptionLookup& option, int tunerIndex, int count)
	{
		return option(tunerIndex, TunerSettings::Connection).toString() == Shared
			? setupTunerOf(option, tunerIndex, count)
			: tunerIndex;
	}

	[[nodiscard]] QString scanInputName(bool horizontal, bool highBand)
	{
		return ScanInputs[(highBand ? 2 : 0) + (horizontal ? 0 : 1)];
	}
}

TunerSettings::TunerSettings(QSettings& settings)
	: _settings(settings)
{
}

void TunerSettings::setFrontends(QStringList frontendPaths)
{
	_frontendPaths = std::move(frontendPaths);
	_settingsIds.clear();
	for (const auto& path : _frontendPaths)
	{
		_settingsIds.push_back(QString::fromLatin1(QCryptographicHash::hash(
			path.toUtf8(),
			QCryptographicHash::Sha256).toHex().first(16)));
	}
}

int TunerSettings::count() const
{
	return static_cast<int>(_settingsIds.size());
}

QString TunerSettings::settingsId(int tunerIndex) const
{
	return tunerIndex >= 0 && tunerIndex < count() ? _settingsIds[tunerIndex] : QString {};
}

QString TunerSettings::key(int tunerIndex, const QString& name) const
{
	return QStringLiteral("tuners/%1/%2").arg(settingsId(tunerIndex), name);
}

bool TunerSettings::enabled(int tunerIndex) const
{
	return !settingsId(tunerIndex).isEmpty()
		&& _settings.value(key(tunerIndex, QStringLiteral("enabled")), true).toBool();
}

QVariant TunerSettings::storedOption(int tunerIndex, const QString& name) const
{
	return settingsId(tunerIndex).isEmpty()
		? QVariant {}
		: _settings.value(key(tunerIndex, name));
}

QString TunerSettings::connection(int tunerIndex) const
{
	const auto value = storedOption(tunerIndex, Connection).toString();
	return value == Shared || value == Same ? value : Own;
}

int TunerSettings::connectionTuner(int tunerIndex) const
{
	const auto id = storedOption(tunerIndex, ConnectionTuner).toString();
	return id.isEmpty() ? -1 : static_cast<int>(_settingsIds.indexOf(id));
}

QString TunerSettings::distribution(int tunerIndex) const
{
	const auto value = storedOption(tunerIndex, Distribution).toString();
	return value == Unicable || value == Jess ? value : Diseqc;
}

int TunerSettings::userBand(int tunerIndex) const
{
	bool valid = false;
	const auto value = storedOption(tunerIndex, UserBand).toInt(&valid);
	return valid && value >= 1 ? value : 1;
}

int TunerSettings::userBandFrequency(int tunerIndex) const
{
	bool valid = false;
	const auto value = storedOption(tunerIndex, UserBandFrequency).toInt(&valid);
	return valid && value > 0 ? value : defaultUserBandFrequency(userBand(tunerIndex));
}

int TunerSettings::pin(int tunerIndex) const
{
	bool valid = false;
	const auto value = storedOption(tunerIndex, Pin).toInt(&valid);
	return valid && value >= 0 && value <= 255 ? value : -1;
}

QVariant TunerSettings::option(int tunerIndex, const QString& name) const
{
	if (name == Connection)
	{
		return connection(tunerIndex);
	}
	if (name == ConnectionTuner)
	{
		return connectionTuner(tunerIndex);
	}
	if (name == Distribution)
	{
		return distribution(tunerIndex);
	}
	if (name == UserBand)
	{
		return userBand(tunerIndex);
	}
	if (name == UserBandFrequency)
	{
		return userBandFrequency(tunerIndex);
	}
	if (name == Pin)
	{
		return pin(tunerIndex);
	}
	return {};
}

QString TunerSettings::satellitePort(int tunerIndex, int position) const
{
	if (settingsId(tunerIndex).isEmpty())
	{
		return QStringLiteral("Disabled");
	}
	const auto portKey = key(tunerIndex, QStringLiteral("satellites/%1/port").arg(position));
	if (_settings.contains(portKey))
	{
		return _settings.value(portKey).toString();
	}
	return _settings.value(
		QStringLiteral("diseqc/satellites/%1/port").arg(position),
		QStringLiteral("Disabled")).toString();
}

bool TunerSettings::scanInputEnabled(int tunerIndex, int position, const QString& input) const
{
	if (settingsId(tunerIndex).isEmpty() || !ScanInputs.contains(input))
	{
		return false;
	}
	return _settings.value(
		key(tunerIndex, QStringLiteral("satellites/%1/scanInputs/%2").arg(position).arg(input)),
		true).toBool();
}

int TunerSettings::setupTuner(int tunerIndex) const
{
	return setupTunerOf(
		[this](int index, const QString& name) { return option(index, name); },
		tunerIndex,
		count());
}

std::optional<opentv::SatelliteRouting> TunerSettings::routing(int tunerIndex, int position) const
{
	if (settingsId(tunerIndex).isEmpty())
	{
		return std::nullopt;
	}
	const auto setup = setupTuner(tunerIndex);
	const auto distributionType = distributionFromName(distribution(setup));
	const auto input = opentv::parseSatelliteInput(
		satellitePort(setup, position).toStdString(),
		distributionType);
	if (!input)
	{
		return std::nullopt;
	}
	opentv::SatelliteRouting result {
		.distribution = distributionType,
		.input = *input,
		.userBand = 0,
		.userBandFrequencyKhz = 0,
		.pin = {},
		.lnb = {}
	};
	if (distributionType != opentv::SatelliteDistribution::Diseqc)
	{
		result.userBand = userBand(tunerIndex) - 1;
		result.userBandFrequencyKhz = static_cast<unsigned int>(userBandFrequency(tunerIndex)) * 1000U;
		if (const auto code = pin(tunerIndex); code >= 0)
		{
			result.pin = static_cast<std::uint8_t>(code);
		}
	}
	return result;
}

QString TunerSettings::cableGroup(int tunerIndex) const
{
	return settingsId(cableOwnerOf(
		[this](int index, const QString& name) { return option(index, name); },
		tunerIndex,
		count()));
}

bool TunerSettings::transponderScanEnabled(
	int tunerIndex,
	int position,
	unsigned int frequencyKhz,
	int polarization) const
{
	return scanInputEnabled(
		setupTuner(tunerIndex),
		position,
		scanInputName(
			opentv::horizontalPolarization(polarization),
			frequencyKhz >= opentv::UniversalLnb {}.switchKhz));
}

int TunerSettings::defaultUserBandFrequency(int userBand)
{
	// The first user bands of most Unicable and JESS devices; later ones
	// differ between products.
	static constexpr std::array frequencies {1210, 1420, 1680, 2040, 984, 1020, 1056, 1092};
	return userBand >= 1 && userBand <= static_cast<int>(frequencies.size())
		? frequencies[static_cast<std::size_t>(userBand - 1)]
		: 0;
}

int TunerSettings::userBandCount(const QString& distribution)
{
	return distribution == Unicable || distribution == Jess
		? opentv::maximumUserBand(distributionFromName(distribution)) + 1
		: 0;
}

QStringList TunerSettings::satelliteInputs(const QString& distribution)
{
	const auto distributionType = distributionFromName(distribution);
	const auto inputCount = opentv::maximumSatelliteInput(distributionType) + 1;
	QStringList inputs;
	if (distributionType == opentv::SatelliteDistribution::Diseqc)
	{
		inputs.push_back(QStringLiteral("Direct"));
	}
	for (int input = 0; input < inputCount; ++input)
	{
		inputs.push_back(distributionType == opentv::SatelliteDistribution::Jess
			? QString::number(input + 1)
			: QString {QChar {u'A' + input}});
	}
	return inputs;
}

QString TunerSettings::satelliteInputName(const QString& port, const QString& distribution)
{
	const auto distributionType = distributionFromName(distribution);
	const auto input = opentv::parseSatelliteInput(port.toStdString(), distributionType);
	if (!input)
	{
		return QStringLiteral("Disabled");
	}
	const auto inputs = satelliteInputs(distribution);
	const auto offset = distributionType == opentv::SatelliteDistribution::Diseqc ? 1 : 0;
	return inputs.value(*input + offset, QStringLiteral("Disabled"));
}

QString TunerSettings::apply(
	const QVariantMap& tunerStates,
	const QVariantMap& ports,
	const QVariantMap& scanInputs,
	const QVariantMap& options)
{
	const auto validTuner = [this](const QString& text)
	{
		bool valid = false;
		const auto index = text.toInt(&valid);
		return valid && !settingsId(index).isEmpty();
	};
	for (auto iterator = tunerStates.cbegin(); iterator != tunerStates.cend(); ++iterator)
	{
		if (!validTuner(iterator.key()))
		{
			return tr("Unable to apply settings for an unavailable tuner");
		}
	}
	for (auto iterator = ports.cbegin(); iterator != ports.cend(); ++iterator)
	{
		const auto parts = iterator.key().split(QLatin1Char {'/'});
		bool positionValid = false;
		parts.value(1).toInt(&positionValid);
		const auto value = iterator.value().toString();
		if (parts.size() != 2 || !validTuner(parts[0]) || !positionValid
			|| (value != QStringLiteral("Disabled")
				&& !opentv::parseSatelliteInput(
					value.toStdString(), opentv::SatelliteDistribution::Jess)))
		{
			return tr("Unable to apply an invalid satellite input");
		}
	}
	for (auto iterator = scanInputs.cbegin(); iterator != scanInputs.cend(); ++iterator)
	{
		const auto parts = iterator.key().split(QLatin1Char {'/'});
		bool positionValid = false;
		parts.value(1).toInt(&positionValid);
		if (parts.size() != 3 || !validTuner(parts[0]) || !positionValid
			|| !ScanInputs.contains(parts[2]))
		{
			return tr("Unable to apply an invalid satellite scan input");
		}
	}

	// Staged options over stored ones, as they will be after applying.
	QSet<int> changedTuners;
	for (auto iterator = options.cbegin(); iterator != options.cend(); ++iterator)
	{
		const auto parts = iterator.key().split(QLatin1Char {'/'});
		const auto& value = iterator.value();
		bool numeric = false;
		const auto number = value.toInt(&numeric);
		const auto& name = parts.value(1);
		const auto valid = parts.size() == 2 && validTuner(parts[0])
			&& ((name == Connection
					&& QStringList {Own, Shared, Same}.contains(value.toString()))
				|| (name == ConnectionTuner && numeric && number >= -1 && number < count())
				|| (name == Distribution
					&& QStringList {Diseqc, Unicable, Jess}.contains(value.toString()))
				|| (name == UserBand && numeric && number >= 1)
				|| (name == UserBandFrequency && numeric)
				|| (name == Pin && numeric && number >= -1 && number <= 255));
		if (!valid)
		{
			return tr("Unable to apply an invalid tuner connection");
		}
		changedTuners.insert(parts[0].toInt());
	}
	const OptionLookup finalOption = [this, &options](int index, const QString& name)
	{
		const auto staged = options.find(QStringLiteral("%1/%2").arg(index).arg(name));
		return staged != options.end() ? staged.value() : option(index, name);
	};
	const auto finalEnabled = [this, &tunerStates](int index)
	{
		const auto staged = tunerStates.find(QString::number(index));
		return staged != tunerStates.end() ? staged.value().toBool() : enabled(index);
	};
	const auto name = [](int index) { return QString::number(index + 1); };

	// Tuners whose connection or user band changed, and tuners that follow
	// them, must form a valid setup; others keep what was applied before.
	QSet<int> checkedTuners = changedTuners;
	for (auto iterator = tunerStates.cbegin(); iterator != tunerStates.cend(); ++iterator)
	{
		checkedTuners.insert(iterator.key().toInt());
	}
	for (int index = 0; index < count(); ++index)
	{
		if (changedTuners.contains(finalOption(index, ConnectionTuner).toInt()))
		{
			checkedTuners.insert(index);
		}
	}
	QHash<int, QSet<int>> userBandsByCable;
	for (int index = 0; index < count(); ++index)
	{
		const auto connected = finalOption(index, Connection).toString();
		const auto followed = finalOption(index, ConnectionTuner).toInt();
		if (checkedTuners.contains(index) && connected != Own
			&& (followed < 0 || followed >= count() || followed == index
				|| finalOption(followed, Connection).toString() != Own))
		{
			return tr("Tuner %1 must follow a tuner that has its own cable").arg(name(index));
		}
		const auto setup = setupTunerOf(finalOption, index, count());
		const auto distributionType = distributionFromName(
			finalOption(setup, Distribution).toString());
		if (distributionType == opentv::SatelliteDistribution::Diseqc)
		{
			continue;
		}
		const auto band = finalOption(index, UserBand).toInt();
		const auto frequency = finalOption(index, UserBandFrequency).toInt();
		if (checkedTuners.contains(index)
			&& band > opentv::maximumUserBand(distributionType) + 1)
		{
			return tr("Tuner %1 uses a user band the distribution does not have").arg(name(index));
		}
		if (checkedTuners.contains(index)
			&& (frequency * 1000 < static_cast<int>(opentv::MinimumUserBandFrequencyKhz)
				|| frequency * 1000 > static_cast<int>(opentv::MaximumUserBandFrequencyKhz)))
		{
			return tr("The user band frequency of tuner %1 must be between %2 and %3 MHz")
				.arg(name(index))
				.arg(opentv::MinimumUserBandFrequencyKhz / 1000)
				.arg(opentv::MaximumUserBandFrequencyKhz / 1000);
		}
		if (!finalEnabled(index))
		{
			continue;
		}
		auto& bands = userBandsByCable[cableOwnerOf(finalOption, index, count())];
		if (bands.contains(band))
		{
			return tr("Tuner %1 uses user band %2, which another tuner on its cable uses")
				.arg(name(index))
				.arg(band);
		}
		bands.insert(band);
	}

	for (auto iterator = tunerStates.cbegin(); iterator != tunerStates.cend(); ++iterator)
	{
		_settings.setValue(key(iterator.key().toInt(), QStringLiteral("enabled")),
			iterator.value().toBool());
	}
	for (auto iterator = ports.cbegin(); iterator != ports.cend(); ++iterator)
	{
		const auto parts = iterator.key().split(QLatin1Char {'/'});
		_settings.setValue(
			key(parts[0].toInt(), QStringLiteral("satellites/%1/port").arg(parts[1])),
			iterator.value().toString());
	}
	for (auto iterator = scanInputs.cbegin(); iterator != scanInputs.cend(); ++iterator)
	{
		const auto parts = iterator.key().split(QLatin1Char {'/'});
		_settings.setValue(
			key(parts[0].toInt(), QStringLiteral("satellites/%1/scanInputs/%2").arg(parts[1], parts[2])),
			iterator.value().toBool());
	}
	for (auto iterator = options.cbegin(); iterator != options.cend(); ++iterator)
	{
		const auto parts = iterator.key().split(QLatin1Char {'/'});
		const auto tunerIndex = parts[0].toInt();
		if (parts[1] == ConnectionTuner)
		{
			const auto followed = iterator.value().toInt();
			if (followed < 0)
			{
				_settings.remove(key(tunerIndex, ConnectionTuner));
			}
			else
			{
				_settings.setValue(key(tunerIndex, ConnectionTuner), settingsId(followed));
			}
			continue;
		}
		_settings.setValue(key(tunerIndex, parts[1]), iterator.value());
	}
	_settings.sync();
	if (_settings.status() != QSettings::NoError)
	{
		return tr("Unable to save tuner settings");
	}
	return {};
}
