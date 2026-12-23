#include "UiAppearance.hpp"

#include <QColor>
#include <QCoreApplication>
#include <QGuiApplication>

namespace
{
	[[nodiscard]] const QPalette& systemPalette()
	{
		static const QPalette palette = []
		{
			const auto *application = qobject_cast<QGuiApplication *>(
				QCoreApplication::instance());
			return application != nullptr
				? application->palette()
				: QPalette {};
		}();
		return palette;
	}

	void setPaletteColor(
		QPalette& palette,
		QPalette::ColorRole role,
		const QColor& color)
	{
		palette.setColor(QPalette::Active, role, color);
		palette.setColor(QPalette::Inactive, role, color);
	}

	[[nodiscard]] QColor readableTextColor(const QColor& background)
	{
		return background.lightnessF() > 0.58
			? QColor {QStringLiteral("#101010")}
			: QColor {QStringLiteral("#ffffff")};
	}

	void setLightColors(QPalette& palette)
	{
		setPaletteColor(palette, QPalette::Window, QColor {"#f3f4f6"});
		setPaletteColor(palette, QPalette::WindowText, QColor {"#17191c"});
		setPaletteColor(palette, QPalette::Base, QColor {"#ffffff"});
		setPaletteColor(palette, QPalette::AlternateBase, QColor {"#f0f2f5"});
		setPaletteColor(palette, QPalette::Text, QColor {"#17191c"});
		setPaletteColor(palette, QPalette::Button, QColor {"#e7e9ed"});
		setPaletteColor(palette, QPalette::ButtonText, QColor {"#17191c"});
		setPaletteColor(palette, QPalette::Light, QColor {"#ffffff"});
		setPaletteColor(palette, QPalette::Midlight, QColor {"#d8dbe0"});
		setPaletteColor(palette, QPalette::Mid, QColor {"#c2c6cc"});
		setPaletteColor(palette, QPalette::Dark, QColor {"#8d929a"});
		setPaletteColor(palette, QPalette::Shadow, QColor {"#555a62"});
		setPaletteColor(palette, QPalette::ToolTipBase, QColor {"#ffffff"});
		setPaletteColor(palette, QPalette::ToolTipText, QColor {"#17191c"});
		setPaletteColor(palette, QPalette::PlaceholderText, QColor {"#747980"});
	}

	void setDarkColors(QPalette& palette)
	{
		setPaletteColor(palette, QPalette::Window, QColor {"#202124"});
		setPaletteColor(palette, QPalette::WindowText, QColor {"#f1f3f4"});
		setPaletteColor(palette, QPalette::Base, QColor {"#18191b"});
		setPaletteColor(palette, QPalette::AlternateBase, QColor {"#25272a"});
		setPaletteColor(palette, QPalette::Text, QColor {"#f1f3f4"});
		setPaletteColor(palette, QPalette::Button, QColor {"#303134"});
		setPaletteColor(palette, QPalette::ButtonText, QColor {"#f1f3f4"});
		setPaletteColor(palette, QPalette::Light, QColor {"#6c7076"});
		setPaletteColor(palette, QPalette::Midlight, QColor {"#3c4043"});
		setPaletteColor(palette, QPalette::Mid, QColor {"#50545a"});
		setPaletteColor(palette, QPalette::Dark, QColor {"#101113"});
		setPaletteColor(palette, QPalette::Shadow, QColor {"#000000"});
		setPaletteColor(palette, QPalette::ToolTipBase, QColor {"#303134"});
		setPaletteColor(palette, QPalette::ToolTipText, QColor {"#f1f3f4"});
		setPaletteColor(palette, QPalette::PlaceholderText, QColor {"#9aa0a6"});
	}

	void setOledColors(QPalette& palette)
	{
		setPaletteColor(palette, QPalette::Window, QColor {"#000000"});
		setPaletteColor(palette, QPalette::WindowText, QColor {"#f4f4f4"});
		setPaletteColor(palette, QPalette::Base, QColor {"#000000"});
		setPaletteColor(palette, QPalette::AlternateBase, QColor {"#0a0a0a"});
		setPaletteColor(palette, QPalette::Text, QColor {"#f4f4f4"});
		setPaletteColor(palette, QPalette::Button, QColor {"#111111"});
		setPaletteColor(palette, QPalette::ButtonText, QColor {"#f4f4f4"});
		setPaletteColor(palette, QPalette::Light, QColor {"#555555"});
		setPaletteColor(palette, QPalette::Midlight, QColor {"#202020"});
		setPaletteColor(palette, QPalette::Mid, QColor {"#333333"});
		setPaletteColor(palette, QPalette::Dark, QColor {"#080808"});
		setPaletteColor(palette, QPalette::Shadow, QColor {"#000000"});
		setPaletteColor(palette, QPalette::ToolTipBase, QColor {"#111111"});
		setPaletteColor(palette, QPalette::ToolTipText, QColor {"#f4f4f4"});
		setPaletteColor(palette, QPalette::PlaceholderText, QColor {"#909090"});
	}
}

QPalette UiAppearance::palette(
	const QString& colorScheme,
	const QString& accentColor,
	const QString& separatorStyle)
{
	auto palette = systemPalette();
	if (colorScheme == QStringLiteral("light"))
	{
		setLightColors(palette);
	}
	else if (colorScheme == QStringLiteral("dark"))
	{
		setDarkColors(palette);
	}
	else if (colorScheme == QStringLiteral("oled"))
	{
		setOledColors(palette);
	}

	const QColor parsedAccent {accentColor};
	const auto accent = accentColor == QStringLiteral("system")
		|| !parsedAccent.isValid()
		? systemPalette().color(QPalette::Highlight)
		: parsedAccent;
	setPaletteColor(palette, QPalette::Highlight, accent);
	setPaletteColor(
		palette,
		QPalette::HighlightedText,
		readableTextColor(accent));
	setPaletteColor(palette, QPalette::Link, accent);
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
	setPaletteColor(palette, QPalette::Accent, accent);
#endif

	if (separatorStyle == QStringLiteral("none"))
	{
		setPaletteColor(palette, QPalette::Mid, QColor {Qt::transparent});
	}
	else if (separatorStyle == QStringLiteral("strong"))
	{
		auto separator = palette.color(QPalette::Text);
		separator.setAlphaF(colorScheme == QStringLiteral("light")
			? 0.42
			: 0.50);
		setPaletteColor(palette, QPalette::Mid, separator);
	}

	if (colorScheme != QStringLiteral("system"))
	{
		palette.setColor(
			QPalette::Disabled,
			QPalette::Text,
			palette.color(QPalette::PlaceholderText));
		palette.setColor(
			QPalette::Disabled,
			QPalette::WindowText,
			palette.color(QPalette::PlaceholderText));
		palette.setColor(
			QPalette::Disabled,
			QPalette::ButtonText,
			palette.color(QPalette::PlaceholderText));
	}
	return palette;
}

QVariantMap UiAppearance::paletteMap(const QPalette& palette)
{
	return {
		{QStringLiteral("window"), palette.color(QPalette::Window)},
		{QStringLiteral("windowText"), palette.color(QPalette::WindowText)},
		{QStringLiteral("base"), palette.color(QPalette::Base)},
		{QStringLiteral("alternateBase"), palette.color(QPalette::AlternateBase)},
		{QStringLiteral("text"), palette.color(QPalette::Text)},
		{QStringLiteral("button"), palette.color(QPalette::Button)},
		{QStringLiteral("buttonText"), palette.color(QPalette::ButtonText)},
		{QStringLiteral("highlight"), palette.color(QPalette::Highlight)},
		{QStringLiteral("highlightedText"), palette.color(QPalette::HighlightedText)},
		{QStringLiteral("mid"), palette.color(QPalette::Mid)}
	};
}
