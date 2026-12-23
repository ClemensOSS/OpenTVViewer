#pragma once

#include <gst/gst.h>
#include <atomic>

GstElement *createGStreamerPostProcessing(
	const std::atomic_bool& toneMappingEnabled);
