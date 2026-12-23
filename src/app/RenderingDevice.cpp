#include "RenderingDevice.hpp"

#include "AppController.hpp"
#include "Logging.hpp"

#include <QFileInfo>
#include <QLibrary>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QQuickWindow>
#include <QRegularExpression>

#if defined(Q_OS_LINUX) && QT_CONFIG(egl)
#include <EGL/egl.h>
#include <EGL/eglext.h>
#endif

namespace
{
	QString decoderIdForPciAddress(const QString& address)
	{
		static const QRegularExpression pattern {QStringLiteral("^[0-9a-f]{4}:[0-9a-f]{2}:[0-9a-f]{2}\\.[0-7]$")};
		const auto normalized = address.toLower();
		return pattern.match(normalized).hasMatch() ? QStringLiteral("pci:") + normalized : QString {};
	}

	QString eglDecoderId(QOpenGLContext* context)
	{
#if defined(Q_OS_LINUX) && QT_CONFIG(egl)
		auto* native = context->nativeInterface<QNativeInterface::QEGLContext>();
		if (!native)
		{
			return {};
		}
		const auto clientExtensions = QByteArray(eglQueryString(EGL_NO_DISPLAY, EGL_EXTENSIONS)).split(' ');
		if (!clientExtensions.contains("EGL_EXT_device_query") && !clientExtensions.contains("EGL_EXT_device_base"))
		{
			return {};
		}
		const auto queryDisplay = reinterpret_cast<PFNEGLQUERYDISPLAYATTRIBEXTPROC>(
			eglGetProcAddress("eglQueryDisplayAttribEXT"));
		const auto queryDevice = reinterpret_cast<PFNEGLQUERYDEVICESTRINGEXTPROC>(
			eglGetProcAddress("eglQueryDeviceStringEXT"));
		EGLAttrib device = 0;
		if (!queryDisplay || !queryDevice || !queryDisplay(native->display(), EGL_DEVICE_EXT, &device) || !device)
		{
			return {};
		}
		const auto handle = reinterpret_cast<EGLDeviceEXT>(device);
		const auto extensions = QByteArray(queryDevice(handle, EGL_EXTENSIONS)).split(' ');
		const char* node = nullptr;
		if (extensions.contains("EGL_EXT_device_drm_render_node"))
		{
			node = queryDevice(handle, EGL_DRM_RENDER_NODE_FILE_EXT);
		}
		if (!node && extensions.contains("EGL_EXT_device_drm"))
		{
			node = queryDevice(handle, EGL_DRM_DEVICE_FILE_EXT);
		}
		if (node)
		{
			const auto name = QFileInfo(QFileInfo(QString::fromLocal8Bit(node)).canonicalFilePath()).fileName();
			if (!name.isEmpty())
			{
				const auto physical = QFileInfo(QStringLiteral("/sys/class/drm/") + name
					+ QStringLiteral("/device")).canonicalFilePath();
				return decoderIdForPciAddress(QFileInfo(physical).fileName());
			}
		}
#else
		Q_UNUSED(context)
#endif
		return {};
	}

	QString cudaGlDecoderId()
	{
#ifdef Q_OS_LINUX
		// GLX has no EGL device. Ask CUDA which physical GPU owns this GL
		// context; never guess from vendor names or choose device index zero.
		QLibrary library {QStringLiteral("libcuda.so.1")};
		const auto initialize = reinterpret_cast<int (*)(unsigned int)>(library.resolve("cuInit"));
		const auto devices = reinterpret_cast<int (*)(unsigned int*, int*, unsigned int, unsigned int)>(
			library.resolve("cuGLGetDevices"));
		const auto pciAddress = reinterpret_cast<int (*)(char*, int, int)>(library.resolve("cuDeviceGetPCIBusId"));
		unsigned int count = 0;
		int device = -1;
		char address[32] {};
		constexpr unsigned int allGlDevices = 1;
		if (initialize && devices && pciAddress && initialize(0) == 0
			&& devices(&count, &device, 1, allGlDevices) == 0 && count == 1
			&& pciAddress(address, sizeof(address), device) == 0)
		{
			return decoderIdForPciAddress(QString::fromLatin1(address));
		}
#endif
		return {};
	}
}

RenderingDevice currentRenderingDevice()
{
	auto* context = QOpenGLContext::currentContext();
	if (!context)
	{
		return {};
	}
	auto* functions = context->functions();
	RenderingDevice result {
		.name = QString::fromLatin1(reinterpret_cast<const char*>(functions->glGetString(GL_RENDERER))),
		.hardwareDecoderId = eglDecoderId(context)
	};
	const auto vendor = QByteArray(reinterpret_cast<const char*>(functions->glGetString(GL_VENDOR)));
	if (result.hardwareDecoderId.isEmpty() && vendor.contains("NVIDIA"))
	{
		result.hardwareDecoderId = cudaGlDecoderId();
	}
	return result;
}

void observeRenderingDevice(QQuickWindow& window, AppController& controller)
{
	QObject::connect(&window, &QQuickWindow::sceneGraphInitialized, &controller,
		[&controller]()
		{
			const auto device = currentRenderingDevice();
			QMetaObject::invokeMethod(&controller, [&controller, device]()
				{
					qCInfo(applicationLog) << "Qt rendering device" << device.name
						<< "hardware decoder match" << device.hardwareDecoderId;
					controller.setRenderingDevice(device.hardwareDecoderId);
				}, Qt::QueuedConnection);
		}, Qt::DirectConnection);
}
