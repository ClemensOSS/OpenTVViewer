#include "LocalizationManager.hpp"

#include "Logging.hpp"

#include <QCoreApplication>
#include <QLocale>
#include <QSettings>
#include <QStandardPaths>

namespace
{
	QString cataloguePath(const QString& language)
	{
		return QStringLiteral(":/i18n/opentvviewer_%1.qm").arg(language);
	}
}

LocalizationManager::LocalizationManager(QObject *parent)
	: QObject(parent)
{
}

QVariantList LocalizationManager::languages()
{
	return {
		QVariantMap {
			{QStringLiteral("value"), QStringLiteral("en")},
			{QStringLiteral("label"), QStringLiteral("English")}
		},
		QVariantMap {
			{QStringLiteral("value"), QStringLiteral("nl")},
			{QStringLiteral("label"), QStringLiteral("Nederlands")}
		},
		QVariantMap {
			{QStringLiteral("value"), QStringLiteral("fr")},
			{QStringLiteral("label"), QStringLiteral("Français")}
		},
		QVariantMap {
			{QStringLiteral("value"), QStringLiteral("de")},
			{QStringLiteral("label"), QStringLiteral("Deutsch")}
		},
		QVariantMap {
			{QStringLiteral("value"), QStringLiteral("es")},
			{QStringLiteral("label"), QStringLiteral("Español")}
		}
	};
}


bool LocalizationManager::supportsLanguage(const QString& language)
{
	for (const auto& entry : languages())
	{
		if (entry.toMap().value(QStringLiteral("value")).toString() == language)
		{
			return true;
		}
	}
	return false;
}

QString LocalizationManager::normalizedLanguage(const QString& language)
{
	return supportsLanguage(language) ? language : QStringLiteral("en");
}

bool LocalizationManager::languageAvailable(const QString& language)
{
	if (!supportsLanguage(language))
	{
		return false;
	}
	if (language == QStringLiteral("en"))
	{
		return true;
	}
	QTranslator translator;
	return translator.load(cataloguePath(language)) && !translator.isEmpty();
}

QString LocalizationManager::configuredLanguage()
{
	QSettings settings(
		QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)
			+ QStringLiteral("/settings.ini"),
		QSettings::IniFormat);
	return normalizedLanguage(settings.value(
		QStringLiteral("interface/language"),
		QStringLiteral("en")).toString());
}

bool LocalizationManager::setLanguage(const QString& language)
{
	if (_language == language)
	{
		return true;
	}
	auto *application = QCoreApplication::instance();
	if (application == nullptr || !supportsLanguage(language))
	{
		return false;
	}
	std::unique_ptr<QTranslator> translator;
	if (language != QStringLiteral("en"))
	{
		translator = std::make_unique<QTranslator>();
		if (!translator->load(cataloguePath(language))
			|| !application->installTranslator(translator.get()))
		{
			qCWarning(applicationLog).noquote()
				<< "Unable to load translations for" << language;
			return false;
		}
	}
	if (_translator != nullptr)
	{
		application->removeTranslator(_translator.get());
	}
	_translator = std::move(translator);
	_language = language;
	QLocale::setDefault(QLocale(language));
	emit languageChanged();
	return true;
}
