#include "SatelliteDatabaseParser.hpp"

#include <cassert>

int main()
{
	const auto result = SatelliteDatabaseParser::parse(QByteArrayLiteral(
		"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
		"<satellites>\n"
		"  <sat name=\"Astra 19.2E\" position=\"192\">\n"
		"    <transponder frequency=\"11023000\" symbol_rate=\"22000000\" "
		"polarization=\"0\" fec_inner=\"3\" system=\"1\" modulation=\"2\"/>\n"
		"    <transponder frequency=\"11038000\" symbol_rate=\"22000000\" "
		"polarization=\"9\" fec_inner=\"99\" system=\"0\" modulation=\"0\"/>\n"
		"  </sat>\n"
		"  <sat name=\"Hot Bird 13E\" position=\"130\"/>\n"
		"</satellites>\n"));
	assert(result.valid());
	assert(result.satellites.size() == 2);
	assert(result.transpondersByPosition.size() == 2);

	const auto astra = result.satellites[0].toMap();
	assert(astra.value(QStringLiteral("name")).toString()
		== QStringLiteral("Astra 19.2E"));
	assert(astra.value(QStringLiteral("position")).toInt() == 192);
	assert(astra.value(QStringLiteral("diseqcPort")).toString()
		== QStringLiteral("Disabled"));
	assert(astra.value(QStringLiteral("transponders")).toInt() == 2);

	const auto transponders = result.transpondersByPosition.value(192);
	const auto first = transponders[0].toMap();
	assert(first.value(QStringLiteral("frequencyKhz")).toUInt() == 11023000);
	assert(first.value(QStringLiteral("frequencyLabel")).toString()
		== QStringLiteral("11023.000"));
	assert(first.value(QStringLiteral("polarizationName")).toString()
		== QStringLiteral("H"));
	assert(first.value(QStringLiteral("fecName")).toString()
		== QStringLiteral("3/4"));
	assert(first.value(QStringLiteral("systemName")).toString()
		== QStringLiteral("DVB-S2"));
	assert(first.value(QStringLiteral("modulationName")).toString()
		== QStringLiteral("8PSK"));

	const auto second = transponders[1].toMap();
	assert(second.value(QStringLiteral("polarizationName")).toString()
		== QStringLiteral("?"));
	assert(second.value(QStringLiteral("fecName")).toString()
		== QStringLiteral("99"));

	const auto invalid = SatelliteDatabaseParser::parse(
		QByteArrayLiteral("<satellites><sat></satellites>"));
	assert(!invalid.valid());
	assert(!invalid.error.isEmpty());
	assert(invalid.errorLine > 0);
	assert(invalid.satellites.isEmpty());
	assert(invalid.transpondersByPosition.isEmpty());
}
