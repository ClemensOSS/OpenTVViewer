#include "TransportStreamInbox.hpp"
#include "VideoFrameQueue.hpp"
#include "PlaybackWorkQueue.hpp"

#include <array>
#include <cassert>
#include <future>
#include <thread>

int main()
{
	{
		PlaybackWorkQueue<int> queue;
		std::stop_source cancelled;
		cancelled.request_stop();
		assert(!queue.push(1, sizeof(int), cancelled.get_token()));
		assert(queue.push(2, sizeof(int), {}));
		assert(!queue.take(cancelled.get_token()));
		assert(queue.take({}) == 2);
		queue.close();
		assert(!queue.take({}));
		assert(!queue.push(3, sizeof(int), {}));
	}
	{
		PlaybackWorkQueue<int> queue;
		assert(queue.push(1, 16 * 1024 * 1024, {}));
		std::stop_source cancelled;
		std::promise<void> started;
		auto producer = std::async(std::launch::async, [&]()
			{
				started.set_value();
				return queue.push(2, sizeof(int), cancelled.get_token());
			});
		started.get_future().wait();
		cancelled.request_stop();
		assert(producer.wait_for(std::chrono::seconds(1)) == std::future_status::ready);
		assert(!producer.get());
		assert(queue.take({}) == 1);
		queue.close();
		assert(!queue.take({}));
	}
	// Cancelling UHD playback must not destroy its backlog on the Qt timer,
	// or hold the presentation lock while a decoder/driver releases resources.
	{
		VideoFrameQueue queue;
		const auto active = std::make_shared<std::atomic_bool>(true);
		std::promise<void> releaseStarted;
		std::promise<void> allowRelease;
		auto releaseStartedFuture = releaseStarted.get_future();
		auto allowReleaseFuture = allowRelease.get_future();
		int storage = 0;
		VideoFrameQueue::Frame frame;
		frame.sessionActive = active;
		frame.presentationActive = active;
		frame.nativeFrame = std::shared_ptr<AVFrame>(reinterpret_cast<AVFrame*>(&storage),
			[&](AVFrame*)
			{
				releaseStarted.set_value();
				allowReleaseFuture.wait();
			});
		frame.nativeBytes = 1024;
		queue.append(std::move(frame));
		*active = false;
		auto presentation = std::async(std::launch::async, [&]()
			{ return queue.takeDue(std::chrono::steady_clock::now()); });
		const auto responsive = presentation.wait_for(std::chrono::seconds(1))
			== std::future_status::ready;
		if (!responsive)
		{
			allowRelease.set_value();
		}
		assert(responsive);
		assert(!presentation.get().nativeFrame);
		auto cleanup = std::async(std::launch::async, [&]() { queue.clear(); });
		releaseStartedFuture.wait();
		auto duringCleanup = std::async(std::launch::async, [&]()
			{ return queue.takeDue(std::chrono::steady_clock::now()); });
		const auto cleanupDoesNotBlock = duringCleanup.wait_for(std::chrono::seconds(1))
			== std::future_status::ready;
		allowRelease.set_value();
		cleanup.get();
		assert(cleanupDoesNotBlock);
		assert(!duringCleanup.get().nativeFrame);
	}
	const std::array<std::byte, 188> packet {};
	TransportStreamInbox inbox(376);
	assert(inbox.append(packet));
	assert(!inbox.append(packet));
	assert(inbox.take().data.size() == 188);
	assert(!inbox.append(packet));
	assert(inbox.take().data.size() == 188);
	assert(inbox.take().data.size() == 188);
	assert(inbox.take().data.empty());
	assert(inbox.append(packet));
	assert(!inbox.append(packet));
	assert(!inbox.append(packet));
	assert(inbox.take().failed);
	assert(!inbox.append(packet));
	assert(inbox.take().failed);

	TransportStreamInbox concurrent(188 * 10000);
	std::thread producer([&]()
	{
		for (int index = 0; index < 10000; ++index)
		{
			concurrent.append(packet);
		}
	});
	std::size_t received = 0;
	while (received < 188 * 10000)
	{
		auto batch = concurrent.take();
		assert(!batch.failed);
		received += batch.data.size();
		std::this_thread::yield();
	}
	producer.join();

	VideoFrameQueue frames;
	const auto now = std::chrono::steady_clock::now();
	const auto session = std::make_shared<std::atomic_bool>(true);
	const auto revision = std::make_shared<std::atomic_bool>(true);
	const auto append = [&](int sequence, auto target)
	{
		QImage image(16, 16, QImage::Format_ARGB32);
		image.fill(Qt::black);
		frames.append({std::move(image), static_cast<qreal>(sequence),
			target, session, revision});
	};
	append(2, now + std::chrono::milliseconds(20));
	append(1, now + std::chrono::milliseconds(10));
	assert(frames.takeDue(now).image.isNull());
	assert(frames.takeDue(now + std::chrono::milliseconds(30)).displayAspectRatio == 2);
	assert(frames.bufferedBytes() == 0);
	append(1, now + std::chrono::milliseconds(10));
	append(2, now + std::chrono::milliseconds(30));
	frames.delaySession(session, std::chrono::milliseconds(100));
	assert(frames.takeDue(now + std::chrono::milliseconds(100)).image.isNull());
	assert(frames.takeDue(now + std::chrono::milliseconds(110)).displayAspectRatio == 1);
	assert(frames.takeDue(now + std::chrono::milliseconds(130)).displayAspectRatio == 2);
	for (int index = 0; index < 1000; ++index)
	{
		append(index, now);
	}
	assert(frames.bufferedBytes() == 64 * 16 * 16 * 4);
	assert(frames.takeDue(now).displayAspectRatio == 999);
	append(1, now);
	*revision = false;
	assert(frames.takeDue(now).image.isNull());
	assert(frames.bufferedBytes() == 0);
	*revision = true;
	append(1, now);
	*session = false;
	assert(frames.takeDue(now).image.isNull());
	append(2, now);
	assert(frames.bufferedBytes() == 0);
	*session = true;
	append(3, now);
	frames.clear();
	assert(frames.bufferedBytes() == 0);
	assert(frames.takeDue(now).image.isNull());

	// After a backward timestamp jump, frames from before it would never be
	// due; they are dropped instead of filling the queue.
	{
		VideoFrameQueue jumped;
		const auto timeline = std::make_shared<PlaybackTimeline>();
		timeline->start(0, now);
		const auto appendAt = [&](std::int64_t timestamp)
		{
			QImage image(16, 16, QImage::Format_ARGB32);
			VideoFrameQueue::Frame frame {std::move(image), 1.0, now, session, revision};
			frame.timeline = timeline;
			frame.timestamp = timestamp;
			jumped.append(std::move(frame), now);
		};
		appendAt(60'000'000);
		appendAt(60'040'000);
		appendAt(100'000);
		assert(jumped.bufferedBytes() == 3 * 16 * 16 * 4);
		assert(jumped.takeDue(now).image.isNull());
		assert(jumped.bufferedBytes() == 16 * 16 * 4);
		assert(!jumped.takeDue(now + std::chrono::milliseconds(100)).image.isNull());
	}

	// A live decoder stays ahead of presentation; overflow must not continually
	// evict the next frame before its deadline arrives.
	for (const auto size : {QSize(1920, 1080), QSize(3840, 2160)})
	{
		VideoFrameQueue liveFrames;
		QImage image(size, QImage::Format_ARGB32);
		image.fill(Qt::green);
		int presented = 0;
		int lastPresentation = 35;
		for (int index = 0; index < 250; ++index)
		{
			const auto arrival = now + std::chrono::milliseconds(index * 20);
			liveFrames.append({image, 1.0, arrival + std::chrono::milliseconds(700),
				session, revision}, arrival);
			assert(liveFrames.bufferedBytes() <= 1536 * 1024 * 1024);
			if (!liveFrames.takeDue(arrival).image.isNull())
			{
				++presented;
				assert(index - lastPresentation <= 1);
				lastPresentation = index;
			}
		}
		assert(presented == 215);
	}

	// The largest supported fallback must also retain every frame at 60 fps.
	VideoFrameQueue uhdFrames;
	QImage uhdImage(3840, 2160, QImage::Format_ARGB32);
	uhdImage.fill(Qt::green);
	for (int index = 0; index < 300; ++index)
	{
		const auto arrival = now + std::chrono::microseconds(index * 1000000LL / 60);
		uhdFrames.append({uhdImage, static_cast<qreal>(index),
			arrival + std::chrono::milliseconds(700), session, revision}, arrival);
		const auto due = uhdFrames.takeDue(arrival);
		if (index >= 42)
		{
			assert(!due.image.isNull());
			assert(due.displayAspectRatio == index - 42);
		}
		assert(uhdFrames.bufferedBytes() <= 1536 * 1024 * 1024);
	}
}
