#include "PlaybackAudioState.hpp"
#include "PcmAudioDevice.hpp"

#include <QBuffer>
#include <QCoreApplication>
#include <QEventLoop>
#include <QTimer>
#include <cassert>
#include <future>

class PartialOutput final : public QIODevice
{
public:
	PartialOutput()
	{
		open(QIODevice::WriteOnly | QIODevice::Unbuffered);
	}
	QByteArray _bytes;
	qint64 _capacity {3};

protected:
	qint64 readData(char*, qint64) override { return -1; }
	qint64 writeData(const char* data, qint64 count) override
	{
		const auto written = std::min(count, _capacity);
		_bytes.append(data, written);
		_capacity -= written;
		return written;
	}
};

int main(int argc, char** argv)
{
	QCoreApplication application(argc, argv);
	{
		PcmAudioDevice pcm;
		pcm.append(QByteArray("old-pcm"));
		assert(pcm.read(1) == "o");
		assert(pcm.bufferedBytes() == 6 && pcm.bytesAvailable() == 6);
		pcm.clear();
		pcm.append(QByteArray("NEW"));
		assert(pcm.read(10) == "NEW");
		assert(pcm.bytesAvailable() == 0);
	}
	{
		// Overflow drops the oldest audio and reports how much, so the
		// caller can move the queue's start timestamp.
		PcmAudioDevice pcm;
		const auto threeSeconds = 48000 * 2 * 2 * 3;
		assert(pcm.append(QByteArray(threeSeconds, '\0')) == 0);
		assert(pcm.append(QByteArray(1000, '\1')) == threeSeconds);
		assert(pcm.bufferedBytes() == 1000);
	}
	QThread audioThread;
	auto* owner = new QObject;
	owner->moveToThread(&audioThread);
	QObject::connect(&audioThread, &QThread::finished, owner, &QObject::deleteLater);
	audioThread.start();
	const auto timeline = std::make_shared<PlaybackTimeline>();
	PlaybackAudioState state(*owner, timeline, 1000);
	QMetaObject::invokeMethod(owner, [&]()
		{
			const auto first = state.requestStart();
			assert(first && !state.requestStart());
			assert(state.acceptsStart(*first));
			PartialOutput output;
			state.started(&output, 1'000'000);
			assert(!state.acceptsStart(*first));
			assert(!state.requestStart());
			QByteArray oldPcm("old-track-pcm");
			QBuffer pcm(&oldPcm);
			pcm.open(QIODevice::ReadOnly);
			state.write(pcm, oldPcm.size());
			assert(output._bytes == "old");
			state.updateClock(1'000'000);
			// Within the stall limit the clock waits at the end of submitted audio.
			const auto future = PlaybackTimeline::Clock::now() + std::chrono::milliseconds {200};
			assert(timeline->position(future) == 1'003'000);
			state.reset([&]()
				{
					// Reentrant device notifications cannot revive the old writer.
					state.updateClock(0);
					assert(timeline->position(future) == 1'003'000);
					output._bytes.clear();
					output._capacity = 3;
				});
			state.updateClock(0);
			assert(timeline->position(future) > 1'003'000);
			const auto next = state.requestStart();
			assert(next && *next != *first && !state.acceptsStart(*first));
			state.started(&output, 2'000'000);
			QByteArray newPcm("NEW");
			QBuffer newBuffer(&newPcm);
			newBuffer.open(QIODevice::ReadOnly);
			state.write(newBuffer, 3);
			assert(output._bytes == "NEW");
			state.updateClock(1'000'000);
			assert(timeline->position(future) == 2'003'000);
			// Audio the queue drops while playing is skipped by the output;
			// the clock moves past it (2 bytes at 1000 bytes per second).
			state.write(newBuffer, 0, 2);
			state.updateClock(1'000'000);
			assert(timeline->position(future) == 2'005'000);
			state.reset([]() {});
			const auto failed = state.requestStart();
			state.started(nullptr, std::nullopt);
			assert(failed && !state.acceptsStart(*failed));
			assert(state.requestStart());
			state.reset([]() {});
		}, Qt::BlockingQueuedConnection);

	std::promise<void> callbacksFinished;
	QMetaObject::invokeMethod(owner, [&]()
		{
			for (int index = 0; index < 50; ++index)
			{
				const auto revision = state.requestStart();
				assert(revision);
				QTimer::singleShot(0, owner, [&, revision = *revision]()
					{
						assert(!state.acceptsStart(revision));
					});
				state.reset([]() {});
			}
			QTimer::singleShot(20, owner, [&]() { callbacksFinished.set_value(); });
		}, Qt::QueuedConnection);
	assert(callbacksFinished.get_future().wait_for(std::chrono::seconds {2})
		== std::future_status::ready);

	// A decoder may wait for reset, but a busy output thread must not hold the GUI.
	std::promise<void> entered;
	std::promise<void> release;
	auto released = release.get_future();
	QMetaObject::invokeMethod(owner, [&]()
		{
			entered.set_value();
			released.wait();
		}, Qt::QueuedConnection);
	assert(entered.get_future().wait_for(std::chrono::seconds {2}) == std::future_status::ready);
	auto decoder = std::async(std::launch::async, [&]()
		{
			QMetaObject::invokeMethod(owner, [&]() { state.reset([]() {}); },
				Qt::BlockingQueuedConnection);
		});
	QEventLoop loop;
	int ticks = 0;
	QTimer heartbeat;
	QObject::connect(&heartbeat, &QTimer::timeout, &loop, [&]()
		{
			if (++ticks == 10)
			{
				release.set_value();
				loop.quit();
			}
		});
	heartbeat.start(1);
	loop.exec();
	assert(decoder.wait_for(std::chrono::seconds {2}) == std::future_status::ready);
	decoder.get();
	assert(ticks == 10);
	audioThread.quit();
	assert(audioThread.wait(2000));
}
