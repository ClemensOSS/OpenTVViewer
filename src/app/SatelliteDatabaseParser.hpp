#pragma once

#include <QByteArray>
#include <QHash>
#include <QString>
#include <QVariantList>

struct SatelliteDatabaseParseResult
{
	QVariantList satellites;
	QHash<int, QVariantList> transpondersByPosition;
	QString error;
	qint64 errorLine {};

	[[nodiscard]] bool valid() const;
};

class SatelliteDatabaseParser final
{
public:
	[[nodiscard]] static SatelliteDatabaseParseResult parse(
		const QByteArray& contents);
};
