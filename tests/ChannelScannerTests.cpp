#include "ChannelScanner.hpp"

#include <QCoreApplication>
#include <QTimer>

#include <cassert>

int main(int argumentCount, char *arguments[])
{
	QCoreApplication application(argumentCount, arguments);
	ChannelScanner scanner;
	auto completed = false;
	QObject::connect(
		&scanner,
		&ChannelScanner::finished,
		&application,
		[&application, &completed](const QVector<ChannelEntry>& results, bool cancelled)
		{
			assert(results.isEmpty());
			assert(!cancelled);
			completed = true;
			application.quit();
		});
	QTimer::singleShot(2000, &application, &QCoreApplication::quit);

#ifdef OPENTV_HAS_LINUX_DVB
	assert(scanner.start(ChannelScanRequest {}));
	application.exec();
	assert(completed);
#else
	assert(!scanner.start(ChannelScanRequest {}));
#endif
}
