#include "mStartPage.h"
#include "mWorkbenchExtensionProvider.h"

//QT
#include <QPixmap>
#include <QThread>
#include <QDesktopWidget>
#include <QApplication>
#include <QCoreApplication>
#include <QFileInfo>

// 声明 Windows API
#ifdef _WIN32
#include <windows.h>
#endif


namespace MxMech
{
	mStartPage::mStartPage()
	{
		// 获取屏幕分辨率
		QDesktopWidget* desktopWidget = QApplication::desktop();
		QRect screenRect = desktopWidget->screenGeometry();

		// 优先使用运行目录 splash.png 或已注册工作台扩展提供的启动图；未提供时回退底座默认启动图
		QString customSplashPath;
		const QString localSplash = QCoreApplication::applicationDirPath() + QStringLiteral("/splash.png");
		if (QFileInfo::exists(localSplash))
		{
			customSplashPath = localSplash;
		}
		else
		{
			for (auto* mod : MechCommon::workbenchModules())
			{
				if (mod && !mod->splashImagePath().isEmpty())
				{
					customSplashPath = mod->splashImagePath();
					break;
				}
			}
		}

		QPixmap pixmap;
		if (!customSplashPath.isEmpty())
		{
			pixmap.load(customSplashPath);
		}
		if (pixmap.isNull())
		{
			this->showMessage(tr("Initializing..."), Qt::AlignBottom, Qt::white);
			pixmap.load(":/mMainWidgets/Icon/start.png");
		}
		QPixmap scaledPixmap = pixmap.scaled(screenRect.width() * 7/24, screenRect.height()* 5 /12, Qt::KeepAspectRatio, Qt::SmoothTransformation);
		this->setPixmap(scaledPixmap);

        // 在显示启动页之前禁用其窗口获取焦点，避免启动时焦点被启动页抢走
#ifdef _WIN32
        // 先创建为隐藏窗口并移除 WS_EX_NOACTIVATE 风格，确保 Qt 接管后不再抢夺焦点
        this->setWindowFlag(Qt::WindowDoesNotAcceptFocus);
        this->setAttribute(Qt::WA_ShowWithoutActivating);
#endif
		this->show();
		QApplication::processEvents();
		const QString captureSplashTo = qEnvironmentVariable("MX_CAPTURE_SPLASH_TO");
		if (!captureSplashTo.isEmpty())
		{
			this->grab().save(captureSplashTo);
		}
		QThread::sleep(1);
	}

	mStartPage::~mStartPage()
	{
	}
}