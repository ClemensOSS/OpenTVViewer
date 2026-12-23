#pragma once

#include <memory>

class QLockFile;
class QString;

class SingleInstanceGuard
{
public:
	explicit SingleInstanceGuard(const QString& instanceName);
	~SingleInstanceGuard();

	SingleInstanceGuard(const SingleInstanceGuard&) = delete;
	SingleInstanceGuard& operator=(const SingleInstanceGuard&) = delete;

	[[nodiscard]] bool tryAcquire();

private:
	std::unique_ptr<QLockFile> _lockFile;
};
