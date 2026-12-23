#pragma once

#include <gst/gst.h>

inline void configureGStreamerDeinterlace(GstElement* element, bool mixed)
{
	// The temporal methods in GStreamer 1.26 retain fields across progressive
	// bypass frames, producing overlapping/backwards timestamps on mixed input.
	// Spatial interpolation has no history to misapply at these transitions.
	gst_util_set_object_arg(G_OBJECT(element), "method", mixed ? "linear" : "yadif");
	gst_util_set_object_arg(G_OBJECT(element), "mode", "auto-strict");
	gst_util_set_object_arg(G_OBJECT(element), "fields", "all");
	gst_util_set_object_arg(G_OBJECT(element), "locking", "none");
}
