#include "mPostCustomVideo.h"

#include <QDateTime>
#include <QDir>
#include <QApplication>
#include <QFileDialog>
#include <QRegularExpression>

#include <algorithm>

#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mMechGlobalSignals.h"
#include "mPostInfoHub.h"
#include "mAppConfiguration.h"
#include "mPost3DResult.h"               //cloudResultPanel：浮层实时动画帧域（帧范围框初始化源）
#include "mPostRealtimeAnimWidget.h"     //AnimMode 形态判定（参数化形态帧范围校验旁路，Q4）
#include "mIMxdbFileNewChain.h"          // findPostCorpusQuery（db 键发放面）
#include "PostBridge/PostCorpusQuery.h"  // q 薄壳查询接口（帧族）

//MxFunctions
#include "mGlobalSignals.h"

using namespace MxFunctions;
using namespace MechCommon;
using namespace MechPreData;

namespace PostWindow
{
	mPostCustomVideoPanel::mPostCustomVideoPanel(QWidget* parent) : mPanelBase(parent)
	{
		_mainLayout = new QVBoxLayout(this);
		_mainLayout->setContentsMargins(2, 0, 2, 0);
		this->setStyleSheet(
			"mPostAnimationPanel { background-color: white; }"

			"QComboBox QAbstractItemView {"
			"    background-color: white;"     /* 白底   */
			"    color: black;"                /* 黑字   */
			"    selection-background-color: #3399ff;" /* 悬停高亮，可自定 */
			"    selection-color: black;"      /* 悬停时文字保持黑色 */
			"}");

		/********************控制参数********************/
		//2026-11-24 精简（用户裁定）：分辨率/背景颜色随离线录制引擎退役，保留
		//帧范围/帧速率/格式（导出改道截帧+ffmpeg 共用链，见类头注释）
		FoldSection* controlFold = new FoldSection("控制参数", this);
		_spinFrameStart = new QSpinBox();
		_spinFrameEnd = new QSpinBox();
		_spinFrameStart->setButtonSymbols(QAbstractSpinBox::NoButtons);
		_spinFrameStart->setValue(1);
		_spinFrameEnd->setButtonSymbols(QAbstractSpinBox::NoButtons);
		_spinFrameEnd->setValue(1);
		_spinFrameRate = new QSpinBox();
		_spinFrameRate->setMinimum(1);
		_spinFrameRate->setMaximum(99);
		_spinFrameRate->setValue(10);
		_spinFrameRate->setButtonSymbols(QAbstractSpinBox::NoButtons);
		_comboVideoType = new QComboBox();
		QStringList type;
        type << "AVI" << "GIF" << "MPEG" << "MP4";
		_comboVideoType->addItems(type);

		//帧范围
		QLabel* label = new QLabel("-");
		label->setAlignment(Qt::AlignCenter);
		label->setFixedWidth(10);
		controlFold->addRow(new QLabel("帧范围"), _spinFrameStart, label, _spinFrameEnd);
		//帧速率
		controlFold->addRow(new QLabel("帧速率"), _spinFrameRate);
		//格式
		controlFold->addRow(new QLabel("格式"), _comboVideoType);
		controlFold->refreshLayout();
		m_foldWidgets.append(controlFold);
		_mainLayout->addWidget(controlFold);

		/********************保存位置********************/
		FoldSection* positionFold = new FoldSection("保存位置", this);
		_lineEditFlieName = new QLineEdit();
		_lineEditFlieName->setText("视频-1");
		_lineEditFilePath = new QLineEdit();
		QString defaultPath = MAppConfiguration::mAppConfiguration::getInstance()->_workingDir;
		_lineEditFilePath->setText(defaultPath);
		QPushButton* btnPath = new QPushButton("");
		btnPath->setFixedSize(24,24);
		btnPath->setIcon(QIcon(":/mMainWidgets/Icon/homepage/dakai.png"));
		QPushButton* btnVideo = new QPushButton("导出");

		//文件名
		positionFold->addRow(new QLabel("文件名"), _lineEditFlieName);
		//路径
		positionFold->addRow(new QLabel("路径"), _lineEditFilePath, btnPath);
		//导出
		positionFold->addRow(btnVideo);
		positionFold->refreshLayout();
		m_foldWidgets.append(positionFold);
		_mainLayout->addWidget(positionFold);
		//路径浏览按钮此前漏接 connect（死按钮），补接既有路径选择槽
		connect(btnPath, &QPushButton::clicked, this, &mPostCustomVideoPanel::slot_setScreenshotPath);
		connect(btnVideo, &QPushButton::clicked, this, &mPostCustomVideoPanel::slot_customVideo);

		_mainLayout->addStretch();

		connect(mMechGlobalSignals::getInstance(), &mMechGlobalSignals::setAnimationOutputViewport, this, &mPostCustomVideoPanel::setCurViewName);
	}

	REBUILD_PostRend* mPostCustomVideoPanel::resolvePostRend()
	{
		//先按面板绑定名查（动画面板广播/上次收养值），失效回落当前激活渲染器并收养其名
		REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
		if (postRend == nullptr)
		{
			postRend = getCVM->getPostRenderWidget();
			if (postRend == nullptr)
				return nullptr;
			_curViewName = postRend->getViewportName();
		}
		return postRend;
	}

	void mPostCustomVideoPanel::setFrameRange(int min, int max)
	{
		_spinFrameStart->setMinimum(min);
		_spinFrameStart->setMaximum(max);
		_spinFrameEnd->setMinimum(min);
		_spinFrameEnd->setMaximum(max);
	}

	void mPostCustomVideoPanel::setEndFrame(int val)
	{
		_spinFrameEnd->setValue(val);
	}

	void mPostCustomVideoPanel::slot_aniExportVideo()
	{
		//动画页"导出视频"入口（2026-11-24 与面板"导出"同链改道，旧 RecordAnimation
		//离线录制引擎废弃）：帧域取动画面板起止帧（hub 转发，原来源不变），
		//命名带时间戳落工作目录，格式/帧率取面板当前值
		REBUILD_PostRend* postRend = resolvePostRend();
		if (postRend == nullptr) return;

		QString time = QDateTime::currentDateTime().toString("yyyy-MM-dd-HH-mm-ss-zzz");
		QString path = MAppConfiguration::mAppConfiguration::getInstance()->_workingDir;
		QString fileName = "视频" + time;

		int fNo = mPostInfoHub::getInstance()->slot_aniStartFrame();
		int sNo = mPostInfoHub::getInstance()->slot_aniEndFrame();

		QString suffix = "." + _comboVideoType->currentText().toLower();
		const int fps = _spinFrameRate->value();

		mPostInfoHub::getInstance()->exportAnimationFrames(path, fileName, suffix, fNo, sNo, fps);
	}

	void mPostCustomVideoPanel::updateVideoPanel()
	{
		//视口绑定兜底：面板从结果页/动画页直接打开时 setAnimationOutputViewport 无人
		//广播（唯一发射点在动画面板），回落激活视口——旧实现在此静默早退，帧范围框
		//得不到初始化
		REBUILD_PostRend* postRend = resolvePostRend();
		if (postRend == nullptr) return;

		//帧域初始化（口径同报告链 slot_exportAnimation）：语料全表帧号域为准——
		//渲染侧 frameCount 只数已登记帧，刚导入时可能仅首帧登记；浮层实时动画
		//有效帧域命中则覆盖
		int fNo = 1;
		int sNo = 1;
		{
			const auto q = MIOFile::findPostCorpusQuery(postRend->getPostDataName());
			if (q && q->valid())
			{
				const std::vector<int> ids = q->frames().ids();
				if (!ids.empty())
				{
					fNo = *std::min_element(ids.begin(), ids.end());
					sNo = *std::max_element(ids.begin(), ids.end());
				}
			}
		}
		auto cloudPanel = mPostInfoHub::getInstance()->cloudResultPanel();
		if (cloudPanel != nullptr)
			cloudPanel->realtimeFrameIdDomain(fNo, sNo);
		if (sNo < fNo)
			sNo = fNo;
		setFrameRange(fNo, sNo);
		_spinFrameStart->setValue(fNo);
		setEndFrame(sNo);

		QString path = MAppConfiguration::mAppConfiguration::getInstance()->_workingDir;
		_lineEditFilePath->setText(path);
		//更新导出文件名
		QString name = getNextVideoFilename(path);

		_lineEditFlieName->setText(name);
	}

	QString mPostCustomVideoPanel::getNextVideoFilename(const QString& dirPath, const QString& prefix, const QString& ext)
	{
		QDir dir(dirPath);
		if (!dir.exists())
			dir.mkpath(".");

        QRegularExpression re("^" + QRegularExpression::escape(prefix) + "(\\d+)\\.(\\w+)$");

		int maxNum = 0;
		QStringList files = dir.entryList(QStringList() << (prefix + "*.*"), QDir::Files);
		for (const QString& file : files)
		{
			QRegularExpressionMatch match = re.match(file);
			if (match.hasMatch()) {
				int num = match.captured(1).toInt();
				if (num > maxNum) maxNum = num;
			}
		}
		return QString("%1%2").arg(prefix).arg(maxNum + 1);
	}

	void mPostCustomVideoPanel::slot_setScreenshotPath()
	{
		QString defaultPath = qApp->applicationDirPath() + "/WorkingDir";
		QString path = QFileDialog::getExistingDirectory(this, QString("请选择文件保存路径"), defaultPath);
		if (path.trimmed() == "")
			return;
		_lineEditFilePath->setText(path);

		//更新导出文件名
		QString name = getNextVideoFilename(path);
		_lineEditFlieName->setText(name);
	}

	void mPostCustomVideoPanel::slot_customVideo()
	{
		QString path = _lineEditFilePath->text().trimmed();
		QString fileName = _lineEditFlieName->text();
		if (path.isEmpty() || fileName.isEmpty())
		{
			if (MAppConfiguration::mAppConfiguration::getInstance()->_language == 0)
			{
				mGlobalSignals::getInstance()->outputMessageSig("存储路径或文件名为空！");
			}
			else
			{
				mGlobalSignals::getInstance()->outputMessageSig("The storage path or file name is empty!");
			}
			return;
		}

		//视口绑定兜底（同 updateVideoPanel）；解析失败显式提示，不再静默
		REBUILD_PostRend* postRend = resolvePostRend();
		if (postRend == nullptr)
		{
			if (MAppConfiguration::mAppConfiguration::getInstance()->_language == 0)
			{
				mGlobalSignals::getInstance()->outputMessageSig(2, "未找到可用的后处理视口，无法导出视频！");
			}
			else
			{
				mGlobalSignals::getInstance()->outputMessageSig(2, "No post viewport available for video export!");
			}
			return;
		}

		int fNo = _spinFrameStart->value();
		int sNo = _spinFrameEnd->value();
		//参数化形态（线性/模态）帧范围整框忽略（Q4，含入口侧合法性校验）：导出恒为
		//档位域正向一轮 1..20，范围值不参与，不因范围框取值阻拦导出；帧形态校验不变
		auto cloudPanel = mPostInfoHub::getInstance()->cloudResultPanel();
		mPostRealtimeAnimWidget* rtAnim = cloudPanel ? cloudPanel->realtimeAnimWidget() : nullptr;
		const bool parametricAnim = (rtAnim != nullptr && rtAnim->mode() != mPostRealtimeAnimWidget::AnimMode::Frame);
		if (!parametricAnim && sNo < fNo)
		{
			mGlobalSignals::getInstance()->outputMessageSig("帧范围设置错误！");
			return;
		}

		const int fps = _spinFrameRate->value();
		QString suffix = "." + _comboVideoType->currentText().toLower();
		_filePath = path;

		//2026-11-24 导出改道：旧 RecordAnimation 离线录制（独立 GL 上下文帧 2+ 值纹理
		//不生效，素模）废弃，与报告"导出动画"共用主视口截帧+ffmpeg 串帧链；
		//ffmpeg 依赖/帧预读/渐进装载等待/截帧/串帧守卫均由共用链内部收口
		const bool ok = mPostInfoHub::getInstance()->exportAnimationFrames(path, fileName, suffix, fNo, sNo, fps);
		if (ok)
		{
			//导出成功刷新下一文件名（原 slot_EndAnimation 收尾口径）
			QString name = getNextVideoFilename(_filePath, "视频-", suffix.mid(1));
			_lineEditFlieName->setText(name);
		}
	}

	void mPostCustomVideoPanel::setCurViewName(QString name)
	{
		_curViewName = name;
	}
}
