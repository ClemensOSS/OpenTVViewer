#include "SingleInstanceGuard.hpp"

#include <QDir>
#include <QLockFile>
#include <QStandardPaths>
#include <QString>

SingleInstanceGuard::SingleInstanceGuard(const QString& instanceName)
{
	auto runtimeDirectory =
		QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
	if (runtimeDirectory.isEmpty())
	{
		runtimeDirectory =
			QStandardPaths::writableLocation(QStandardPaths::TempLocation);
	}
	QDir().mkpath(runtimeDirectory);
	_lockFile = std::make_unique<QLockFile>(
		QDir(runtimeDirectory).filePath(
			QStringLiteral("%1.lock").arg(instanceName)));
}

SingleInstanceGuard::~SingleInstanceGuard() = default;

bool SingleInstanceGuard::tryAcquire()
{
	return _lockFile->tryLock();
}
