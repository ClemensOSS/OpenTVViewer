#pragma once

#include <QPalette>
#include <QString>
#include <QVariantMap>

namespace UiAppearance
{
	[[nodiscard]] QPalette palette(
		const QString& colorScheme,
		const QString& accentColor,
		const QString& separatorStyle);
	[[nodiscard]] QVariantMap paletteMap(const QPalette& palette);
}
