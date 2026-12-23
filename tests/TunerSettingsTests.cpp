#include "TunerSettings.hpp"

#include <QSettings>
#include <QTemporaryDir>

#include <cassert>

namespace
{
	constexpr int Astra = 192;
	constexpr int Hotbird = 130;

	[[nodiscard]] QVariantMap ports(std::initializer_list<std::pair<QString, QString>> values)
	{
		QVariantMap result;
		for (const auto& [key, value] : values)
		{
			result.insert(key, value);
		}
		return result;
	}
}

int main()
{
	QTemporaryDir directory;
	assert(directory.isValid());
	QSettings storage {directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat};
	TunerSettings settings {storage};
	settings.setFrontends({
		QStringLiteral("/dev/dvb/adapter0/frontend0"),
		QStringLiteral("/dev/dvb/adapter1/frontend0"),
		QStringLiteral("/dev/dvb/adapter2/frontend0")
	});
	assert(settings.count() == 3);
	assert(settings.settingsId(0) != settings.settingsId(1));

	// Defaults: enabled, own cable, DiSEqC, no satellites.
	assert(settings.enabled(0));
	assert(settings.connection(0) == QStringLiteral("own"));
	assert(settings.connectionTuner(0) == -1);
	assert(settings.distribution(0) == QStringLiteral("diseqc"));
	assert(settings.userBand(0) == 1);
	assert(settings.userBandFrequency(0) == 1210);
	assert(settings.pin(0) == -1);
	assert(!settings.routing(0, Astra));
	assert(settings.cableGroup(0) == settings.settingsId(0));

	// Satellites through a DiSEqC switch.
	assert(settings.apply({}, ports({
		{QStringLiteral("0/192"), QStringLiteral("A")},
		{QStringLiteral("0/130"), QStringLiteral("B")}}), {}, {}).isEmpty());
	auto routing = settings.routing(0, Astra);
	assert(routing && routing->distribution == opentv::SatelliteDistribution::Diseqc);
	assert(routing->input == 0);
	assert(settings.routing(0, Hotbird)->input == 1);

	// Tuner 2 shares tuner 1's cable through a splitter, tuner 3 has its
	// own cable set up the same way.
	assert(settings.apply({}, {}, {}, {
		{QStringLiteral("1/connection"), QStringLiteral("shared")},
		{QStringLiteral("1/connectionTuner"), 0},
		{QStringLiteral("2/connection"), QStringLiteral("same")},
		{QStringLiteral("2/connectionTuner"), 0}}).isEmpty());
	assert(settings.connectionTuner(1) == 0);
	assert(settings.setupTuner(1) == 0);
	assert(settings.setupTuner(2) == 0);
	assert(settings.routing(1, Astra) == routing);
	assert(settings.routing(2, Hotbird)->input == 1);
	assert(settings.cableGroup(1) == settings.cableGroup(0));
	assert(settings.cableGroup(2) == settings.settingsId(2));
	// Scan bands follow the setup too.
	assert(settings.apply({}, {}, {{QStringLiteral("0/192/horizontalHigh"), false}}, {}).isEmpty());
	assert(!settings.transponderScanEnabled(1, Astra, 12187500, 0));
	assert(settings.transponderScanEnabled(1, Astra, 11362000, 0));

	// A tuner cannot follow one that follows another.
	assert(!settings.apply({}, {}, {}, {
		{QStringLiteral("0/connection"), QStringLiteral("shared")},
		{QStringLiteral("0/connectionTuner"), 1}}).isEmpty());
	assert(settings.connection(0) == QStringLiteral("own"));
	assert(!settings.apply({}, {}, {}, {
		{QStringLiteral("1/connectionTuner"), 1}}).isEmpty());

	// Unicable: tuners on one cable need different user bands.
	assert(!settings.apply({}, {}, {}, {
		{QStringLiteral("0/distribution"), QStringLiteral("unicable")}}).isEmpty());
	assert(settings.distribution(0) == QStringLiteral("diseqc"));
	assert(settings.apply({}, {}, {}, {
		{QStringLiteral("0/distribution"), QStringLiteral("unicable")},
		{QStringLiteral("1/userBand"), 3},
		{QStringLiteral("1/userBandFrequency"), 1680},
		{QStringLiteral("1/pin"), 42}}).isEmpty());
	routing = settings.routing(1, Astra);
	assert(routing && routing->distribution == opentv::SatelliteDistribution::Unicable);
	assert(routing->input == 0);
	assert(routing->userBand == 2);
	assert(routing->userBandFrequencyKhz == 1680000);
	assert(routing->pin == 42);
	// Unicable has two positions: input C does not exist.
	assert(settings.apply({}, ports({{QStringLiteral("0/130"), QStringLiteral("C")}}), {}, {}).isEmpty());
	assert(!settings.routing(0, Hotbird));
	assert(settings.apply({}, ports({{QStringLiteral("0/130"), QStringLiteral("B")}}), {}, {}).isEmpty());
	assert(settings.routing(0, Hotbird)->input == 1);
	// A disabled tuner does not hold its user band.
	assert(settings.apply({{QStringLiteral("1"), false}}, {}, {}, {
		{QStringLiteral("1/userBand"), 1}}).isEmpty());
	assert(!settings.apply({{QStringLiteral("1"), true}}, {}, {}, {}).isEmpty());
	assert(!settings.enabled(1));

	// Unicable has eight user bands, JESS 32; frequencies must be plausible.
	assert(!settings.apply({}, {}, {}, {{QStringLiteral("2/userBand"), 9}}).isEmpty());
	assert(!settings.apply({}, {}, {}, {{QStringLiteral("2/userBandFrequency"), 800}}).isEmpty());
	assert(settings.apply({}, {}, {}, {
		{QStringLiteral("0/distribution"), QStringLiteral("jess")},
		{QStringLiteral("2/userBand"), 20},
		{QStringLiteral("2/userBandFrequency"), 1500}}).isEmpty());
	routing = settings.routing(2, Hotbird);
	assert(routing && routing->distribution == opentv::SatelliteDistribution::Jess);
	assert(routing->input == 1 && routing->userBand == 19);
	assert(settings.userBandFrequency(2) == 1500);

	// Invalid values and unknown tuners are refused.
	assert(!settings.apply({}, {}, {}, {{QStringLiteral("0/distribution"), QStringLiteral("other")}}).isEmpty());
	assert(!settings.apply({{QStringLiteral("5"), true}}, {}, {}, {}).isEmpty());
	assert(!settings.apply({}, ports({{QStringLiteral("0/192"), QStringLiteral("Z")}}), {}, {}).isEmpty());

	// Settings follow the frontend path, not the tuner order.
	settings.setFrontends({
		QStringLiteral("/dev/dvb/adapter1/frontend0"),
		QStringLiteral("/dev/dvb/adapter0/frontend0")
	});
	assert(settings.connectionTuner(0) == 1);
	assert(settings.setupTuner(0) == 1);
	assert(settings.cableGroup(0) == settings.settingsId(1));

	// The settings page offers inputs and user bands per distribution, and
	// shows stored inputs as the distribution reads them.
	assert(TunerSettings::userBandCount(QStringLiteral("diseqc")) == 0);
	assert(TunerSettings::userBandCount(QStringLiteral("unicable")) == 8);
	assert(TunerSettings::userBandCount(QStringLiteral("jess")) == 32);
	assert(TunerSettings::satelliteInputs(QStringLiteral("diseqc"))
		== QStringList({QStringLiteral("Direct"), QStringLiteral("A"), QStringLiteral("B"),
			QStringLiteral("C"), QStringLiteral("D")}));
	assert(TunerSettings::satelliteInputs(QStringLiteral("unicable"))
		== QStringList({QStringLiteral("A"), QStringLiteral("B")}));
	const auto jessInputs = TunerSettings::satelliteInputs(QStringLiteral("jess"));
	assert(jessInputs.size() == 64 && jessInputs.front() == QStringLiteral("1")
		&& jessInputs.back() == QStringLiteral("64"));
	const auto inputName = [](const char* port, const char* distribution)
	{
		return TunerSettings::satelliteInputName(
			QString::fromLatin1(port), QString::fromLatin1(distribution));
	};
	assert(inputName("Direct", "diseqc") == QStringLiteral("Direct"));
	assert(inputName("2", "diseqc") == QStringLiteral("B"));
	assert(inputName("Direct", "unicable") == QStringLiteral("A"));
	assert(inputName("C", "unicable") == QStringLiteral("Disabled"));
	assert(inputName("B", "jess") == QStringLiteral("2"));
	assert(inputName("Disabled", "jess") == QStringLiteral("Disabled"));
	assert(inputName("17", "jess") == QStringLiteral("17"));
	return 0;
}
