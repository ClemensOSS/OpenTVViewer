#include "SatelliteDatabaseParser.hpp"

#include <QStringList>
#include <QXmlStreamReader>

namespace
{
	[[nodiscard]] QString polarizationName(int polarization)
	{
		static const QStringList names {
			QStringLiteral("H"),
			QStringLiteral("V"),
			QStringLiteral("L"),
			QStringLiteral("R")
		};
		return polarization >= 0 && polarization < names.size()
			? names[polarization]
			: QStringLiteral("?");
	}

	[[nodiscard]] QString fecName(int fec)
	{
		static const QHash<int, QString> names {
			{0, QStringLiteral("Auto")},
			{1, QStringLiteral("1/2")},
			{2, QStringLiteral("2/3")},
			{3, QStringLiteral("3/4")},
			{4, QStringLiteral("5/6")},
			{5, QStringLiteral("7/8")},
			{6, QStringLiteral("8/9")},
			{7, QStringLiteral("3/5")},
			{8, QStringLiteral("4/5")},
			{9, QStringLiteral("9/10")}
		};
		return names.value(fec, QString::number(fec));
	}

	[[nodiscard]] QVariantMap transponder(
		const QXmlStreamAttributes& attributes)
	{
		const auto frequency = attributes.value(
			QStringLiteral("frequency")).toUInt();
		const auto symbolRate = attributes.value(
			QStringLiteral("symbol_rate")).toUInt();
		const auto polarization = attributes.value(
			QStringLiteral("polarization")).toInt();
		const auto polarizationLabel = polarizationName(polarization);
		const auto system = attributes.value(QStringLiteral("system")).toInt();
		const auto modulation = attributes.value(
			QStringLiteral("modulation")).toInt();
		const auto fec = attributes.value(QStringLiteral("fec_inner")).toInt();
		return {
			{"frequencyKhz", frequency},
			{"frequencyLabel",
				QStringLiteral("%1").arg(frequency / 1000.0, 0, 'f', 3)},
			{"symbolRate", symbolRate},
			{"symbolRateLabel", QString::number(symbolRate / 1000)},
			{"polarization", polarization},
			{"polarizationName", polarizationLabel},
			{"fec", fec},
			{"fecName", fecName(fec)},
			{"system", system},
			{"systemName", system == 1
				? QStringLiteral("DVB-S2")
				: QStringLiteral("DVB-S")},
			{"modulation", modulation},
			{"modulationName", modulation == 2
				? QStringLiteral("8PSK")
				: QStringLiteral("QPSK")},
			{"label", QStringLiteral("%1 MHz  %2  SR %3 kS/s")
				.arg(frequency / 1000.0, 0, 'f', 3)
				.arg(polarizationLabel)
				.arg(symbolRate / 1000)}
		};
	}
}

bool SatelliteDatabaseParseResult::valid() const
{
	return error.isEmpty();
}

SatelliteDatabaseParseResult SatelliteDatabaseParser::parse(
	const QByteArray& contents)
{
	QXmlStreamReader xml(contents);
	SatelliteDatabaseParseResult result;
	QVariantMap currentSatellite;
	QVariantList currentTransponders;

	const auto finishSatellite = [&]()
	{
		if (currentSatellite.isEmpty())
		{
			return;
		}
		currentSatellite[QStringLiteral("transponders")] =
			currentTransponders.size();
		result.satellites.push_back(currentSatellite);
		result.transpondersByPosition.insert(
			currentSatellite.value(QStringLiteral("position")).toInt(),
			currentTransponders);
	};

	while (!xml.atEnd())
	{
		xml.readNext();
		if (!xml.isStartElement())
		{
			continue;
		}

		if (xml.name() == QStringLiteral("sat"))
		{
			finishSatellite();
			const auto attributes = xml.attributes();
			currentSatellite = {
				{"name", attributes.value(QStringLiteral("name")).toString()},
				{"position", attributes.value(
					QStringLiteral("position")).toInt()},
				{"diseqcPort", QStringLiteral("Disabled")}
			};
			currentTransponders.clear();
		}
		else if (xml.name() == QStringLiteral("transponder")
			&& !currentSatellite.isEmpty())
		{
			currentTransponders.push_back(transponder(xml.attributes()));
		}
	}

	if (xml.hasError())
	{
		result.satellites.clear();
		result.transpondersByPosition.clear();
		result.error = xml.errorString();
		result.errorLine = xml.lineNumber();
		return result;
	}

	finishSatellite();
	return result;
}
