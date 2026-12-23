#pragma once

#include <QObject>
#include <QThread>
#include <atomic>
#include <memory>
#include <utility>

// Submission never executes work inline or waits for a previous request.
// The target owns execution; superseded requests never enter backend code.
class LatestTaskDispatcher final
{
public:
	~LatestTaskDispatcher() { ++*_revision; }

	template<typename Task>
	void submit(QObject* target, Task task)
	{
		Q_ASSERT(target->thread() != QThread::currentThread());
		const auto revision = ++*_revision;
		QMetaObject::invokeMethod(target,
			[state = _revision, revision, task = std::move(task)]() mutable
			{
				if (state->load() == revision)
				{
					task();
				}
			}, Qt::QueuedConnection);
	}

private:
	std::shared_ptr<std::atomic_uint64_t> _revision =
		std::make_shared<std::atomic_uint64_t>(0);
};
