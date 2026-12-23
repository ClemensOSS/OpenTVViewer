#pragma once

#include <libplacebo/dispatch.h>
#include <libplacebo/renderer.h>

extern "C"
{
#include <libavutil/frame.h>
}

// A single mapping, retained by the renderer until its presentation fence.
// The caller must finish GPU work before destroying a successful mapping.
class DmaBufPlaneBridge final
{
public:
	explicit DmaBufPlaneBridge(pl_gpu gpu);
	~DmaBufPlaneBridge();
	DmaBufPlaneBridge(const DmaBufPlaneBridge&) = delete;
	DmaBufPlaneBridge& operator=(const DmaBufPlaneBridge&) = delete;

	bool map(const AVFrame& input, pl_dispatch dispatch, pl_frame& output);

private:
	pl_gpu _gpu;
	AVFrame* _exported {};
	pl_tex _packed[2] {};
	pl_tex _planes[2] {};
};
