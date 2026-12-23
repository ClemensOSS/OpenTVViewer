#pragma once

#include <QObject>
#include <QTranslator>
#include <QVariantList>

#include <memory>

class LocalizationManager final : public QObject
{
	Q_OBJECT

public:
	explicit LocalizationManager(QObject *parent = nullptr);

	[[nodiscard]] static QString configuredLanguage();
	[[nodiscard]] static QVariantList languages();
	[[nodiscard]] static bool supportsLanguage(const QString& language);
	[[nodiscard]] static QString normalizedLanguage(const QString& language);
	[[nodiscard]] static bool languageAvailable(const QString& language);
	bool setLanguage(const QString& language);

signals:
	void languageChanged();

private:
	std::unique_ptr<QTranslator> _translator;
	QString _language {QStringLiteral("en")};
};
