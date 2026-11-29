#include "mPostBatchAPIRegistrar.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QScreen>
#include <QTextStream>
#include <QThread>
#include <QTimer>

#include "mAPIServer.h"
#include "mAPISchedulingServer.h"

#include "mPostInfoHub.h"
#include "mPost3DResult.h"
#include "mPostExportWord.h"
#include "mPostRealtimeAnimWidget.h"
#include "mPostCorpusUiHelpers.h"
#include "mIMxdbFileNewChain.h"
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mMechGlobalSignals.h"
#include "mxr/view/REBUILD_PostRend.h"
#include "PostBridge/PostCorpusQuery.h"
#include "PostCurveStruct.h"          // MIOFile::CurveKey（分量/层/复部组合键）
#include "CurveCore/mCurveDocController.h"
#include "CurveView/mCurveViewportFactory.h"

namespace PostWindow
{
	namespace
	{
		//脚本进程内长任务同步泵（同 mPostAutoTestAPIRegistrar::settleInLoop 思路）：
		//processEvents 循环保布局/样式收敛，避免 msleep 阻塞主线程丢事件
		void settleMs(int ms)
		{
			const int step = 50;
			for (int done = 0; done < ms; done += step)
			{
				QCoreApplication::processEvents(QEventLoop::AllEvents, step);
				QThread::msleep(step);
			}
		}

		//渲染控件 Paint 探针（同 mPostExportWord FramePaintProbe 口径）：渲染控件
		//首次 Paint=OSG 帧绘制组合完成，超时兜底防挂死
		class PaintProbe : public QObject
		{
		public:
			std::function<void()> onPaint;
		protected:
			bool eventFilter(QObject* watched, QEvent* event) override
			{
				if (event->type() == QEvent::Paint && onPaint)
					onPaint();
				return QObject::eventFilter(watched, event);
			}
		};

		void waitViewportPaint(QWidget* host, int timeoutMs = 300)
		{
			if (host == nullptr)
				return;
			QEventLoop wait;
			PaintProbe probe;
			probe.onPaint = [&wait]() { wait.quit(); };
			host->installEventFilter(&probe);
			QTimer::singleShot(timeoutMs, &wait, &QEventLoop::quit);
			wait.exec();
			host->removeEventFilter(&probe);
		}

		//视口截屏（grabWindow 裁剪，与视频导出链 slot_savePictureButton 同基准：
		//渲染控件全局几何 × DPR）
		bool captureViewportPng(mxr::REBUILD_PostRend* postRend, const QString& outPath)
		{
			QWidget* grabHost = postRend;
			QScreen* screen = QGuiApplication::screenAt(grabHost->mapToGlobal(QPoint(0, 0)));
			if (screen == nullptr)
				screen = QGuiApplication::primaryScreen();
			if (screen == nullptr)
				return false;
			const QPoint topLeft = grabHost->mapToGlobal(QPoint(0, 0));
			const qreal dpr = screen->devicePixelRatio();
			const QRect pixelRect(static_cast<int>(topLeft.x() * dpr), static_cast<int>(topLeft.y() * dpr),
				static_cast<int>(grabHost->width() * dpr), static_cast<int>(grabHost->height() * dpr));
			return screen->grabWindow(0).copy(pixelRect).save(outPath, "PNG");
		}

		//文件名安全化：非 [A-Za-z0-9._-]（含中文外的路径非法字符与科学计数符号）折 '_'
		QString sanitizeName(const QString& name)
		{
			QString out = name.trimmed();
			for (QChar& ch : out)
			{
				const ushort u = ch.unicode();
				const bool ok = (u >= 'A' && u <= 'Z') || (u >= 'a' && u <= 'z') ||
					(u >= '0' && u <= '9') || u == '.' || u == '_' || u == '-';
				if (!ok)
					ch = QLatin1Char('_');
			}
			if (out.isEmpty())
				out = QStringLiteral("NA");
			return out;
		}

		//按视口名跨模型查视口全局 ID（未命中 -1）。视口名全局唯一（renameViewport 强制）
		int viewportIdByName(const QString& name)
		{
			for (int modelId : VMManager->getAllModelDataID())
			{
				auto* model = VMManager->getViewportModel(modelId);
				if (model == nullptr)
					continue;
				if (QWidget* w = model->getViewport(name))
				{
					if (auto* priv = model->getViewportPrivate(w))
						return priv->getViewportID();
				}
			}
			return -1;
		}

		//无冲突视口名（"云图-<工况>" 冲突加 -N 后缀）
		QString uniqueViewportName(const QString& base)
		{
			if (viewportIdByName(base) < 0)
				return base;
			for (int i = 2; ; ++i)
			{
				const QString candidate = base + QStringLiteral("-%1").arg(i);
				if (viewportIdByName(candidate) < 0)
					return candidate;
			}
		}

		//CSV 单元格引号包裹（内容含引号折单引号防注入列错位）
		QString csvCell(const QString& text)
		{
			return QLatin1Char('"') + QString(text).replace(QLatin1Char('"'), QLatin1Char('\'')) + QLatin1Char('"');
		}

		//BOM+CRLF CSV 写出（仿 mPostQueryPanel::exportResults 口径）；rows 已含表头行
		bool writeCsvFile(const QString& path, const QList<QStringList>& rows)
		{
			QFile file(path);
			if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
				return false;
			file.write("\xEF\xBB\xBF");
			QTextStream ts(&file);
			ts.setCodec("UTF-8");
			for (const QStringList& row : rows)
			{
				QStringList cells;
				cells.reserve(row.size());
				for (const QString& cell : row)
					cells.append(csvCell(cell));
				ts << cells.join(QLatin1Char(',')) << "\r\n";
			}
			return true;
		}

		//布尔参数解析（"true"/"1" 为真，其余假；缺省取 def）
		bool boolParam(const APIServer::APIParams& params, const QString& key, bool def)
		{
			const QStringList values = APIServer::mAPISchedulingServer::getParamValue(params, key, QStringList{});
			if (values.isEmpty() || values.first().trimmed().isEmpty())
				return def;
			const QString v = values.first().trimmed().toLower();
			return v == QStringLiteral("true") || v == QStringLiteral("1");
		}

		QString strParam(const APIServer::APIParams& params, const QString& key, const QString& def = QString())
		{
			const QStringList values = APIServer::mAPISchedulingServer::getParamValue(params, key, QStringList{});
			if (values.isEmpty())
				return def;
			return values.first().trimmed();
		}

		QStringList listParam(const APIServer::APIParams& params, const QString& key)
		{
			QStringList values = APIServer::mAPISchedulingServer::getParamValue(params, key, QStringList{});
			values.removeAll(QString());
			return values;
		}

		//数值渲染消息
		void outputMsg(const QString& msg, bool isWarn = false)
		{
			MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
				isWarn ? 1 : 0, msg, true);
		}
	}

	mPostBatchAPIRegistrar* mPostBatchAPIRegistrar::getInstance()
	{
		static mPostBatchAPIRegistrar inst;
		return &inst;
	}

	mPostBatchAPIRegistrar::mPostBatchAPIRegistrar(QObject* parent)
		: QObject(parent)
	{
	}

	bool mPostBatchAPIRegistrar::ensureRegistered()
	{
		if (_registered)
			return true;
		auto* scheduler = getAPISchedulingServer;
		if (scheduler == nullptr)
			return false;

		scheduler->registerAPI("API_Cloud_ExportModal", this,
			&mPostBatchAPIRegistrar::onCloudExportModal,
			QString::fromUtf8("批量输出模态工况各阶频率云图+正弦动画（Python 批量命令）"),
			QStringList{ "outputDir" },
			QStringList{ "caseName", "orders", "variable", "component", "layer", "complex",
				"videoFormat", "fps", "markMaxMin", "images", "videos", "settleMs", "post" });
		scheduler->registerAPI("API_Cloud_ExportCases", this,
			&mPostBatchAPIRegistrar::onCloudExportCases,
			QString::fromUtf8("批量输出多工况变量云图（含最大/最小值位置汇总）（Python 批量命令）"),
			QStringList{ "outputDir", "variables" },
			QStringList{ "cases", "component", "layer", "complex", "framePolicy",
				"markMaxMin", "summaryPath", "settleMs", "post" });
		scheduler->registerAPI("API_Curve_ExtractBatch", this,
			&mPostBatchAPIRegistrar::onCurveExtractBatch,
			QString::fromUtf8("批量提取节点/单元变量时间历程曲线并落图（Python 批量命令）"),
			QStringList{ "ids", "variable" },
			QStringList{ "objectType", "components", "layers", "complex", "layout",
				"pageName", "csvPath", "present", "post" });
		scheduler->registerAPI("API_View_CreateCaseMatrix", this,
			&mPostBatchAPIRegistrar::onViewCreateCaseMatrix,
			QString::fromUtf8("多工况同变量多窗口同步视图（Python 批量命令）"),
			QStringList{ "cases", "variable" },
			QStringList{ "component", "layer", "complex", "framePolicy", "pageName",
				"layout", "syncCamera", "settleMs", "post" });

		_registered = true;
		return true;
	}

	//——功能1：模态工况批量云图+动画（API_Cloud_ExportModal）——
	//每阶=工况内一帧（timeOrFreqValue=频率）；云图经 applyCloudSelection 真实链
	//应用后截屏；动画=正弦参数化引擎逐档 1..kParamStepCount 定位+截帧+ffmpeg 串帧
	//（exportAnimationFrames 拒绝参数化形态的"帧表外插值帧"理由对逐帧录制链仍
	//成立，本链为独立逐档截帧实现，ffmpeg 编码走抽出共用件 encodeFramesToVideo）
	QVariant mPostBatchAPIRegistrar::onCloudExportModal(
		const APIServer::APIParams& params, QString& error)
	{
		const QString outputDir = strParam(params, "outputDir");
		if (outputDir.isEmpty())
		{
			error = QString::fromUtf8("缺少必需参数 outputDir");
			return false;
		}
		const QString caseName = strParam(params, "caseName");
		const QString varstr = strParam(params, "variable", QStringLiteral("Displacement"));
		const QString compostr = strParam(params, "component");
		const QString layerstr = strParam(params, "layer");
		const QString complexStr = strParam(params, "complex");
		QString videoFormat = strParam(params, "videoFormat", QStringLiteral("mp4")).toLower();
		if (!QStringList{ "mp4", "avi", "gif", "mpeg" }.contains(videoFormat))
			videoFormat = QStringLiteral("mp4");
		bool fpsOk = false;
		const int fps = strParam(params, "fps", QStringLiteral("10")).toInt(&fpsOk);
		const int fpsFinal = (fpsOk && fps > 0) ? fps : 10;
		const bool markMaxMin = boolParam(params, "markMaxMin", true);
		const bool wantImages = boolParam(params, "images", true);
		const bool wantVideos = boolParam(params, "videos", true);
		bool settleOk = false;
		const int settleMsValue = strParam(params, "settleMs", QStringLiteral("600")).toInt(&settleOk);
		const int settleMsFinal = (settleOk && settleMsValue >= 0) ? settleMsValue : 600;
		const QString postName = strParam(params, "post");

		const auto q = MIOFile::findPostCorpusQuery(postName);
		if (!q || !q->valid())
		{
			error = QString::fromUtf8("当前无后处理结果数据（先 openResultFiles 打开结果文件）");
			return false;
		}
		auto cloud = mPostInfoHub::getInstance()->cloudResultPanel();
		if (!cloud)
		{
			error = QString::fromUtf8("云图面板未就绪");
			return false;
		}
		auto* postRend = getCVM->getPostRenderWidget();
		if (postRend == nullptr)
		{
			error = QString::fromUtf8("无激活后处理视口");
			return false;
		}
		//截屏链作用对象=当前激活后处理视口（屏幕裁剪只能抓可见视口，同报告链口径）
		VMManager->activatePostViewport();
		settleMs(200);
		const QString viewName = postRend->getViewportName();

		//工况分组与模态识别（帧元数据 timeOrFreqType==1 即频率帧）
		const auto groups = qCaseGroups(*q);
		QStringList modalCases;
		QHash<QString, std::vector<int>> caseFrames;
		for (const auto& group : groups)
		{
			caseFrames.insert(group.first, group.second);
			for (int f : group.second)
			{
				const postbridge::FrameMetadata* md = q->frames().metadata(f);
				if (md != nullptr && md->timeOrFreqType == 1)
				{
					modalCases.append(group.first);
					break;
				}
			}
		}

		QString targetCase = caseName;
		if (targetCase.isEmpty())
		{
			if (modalCases.isEmpty())
			{
				error = QString::fromUtf8("未识别到模态工况（各工况均无频率帧），请显式传 caseName");
				return false;
			}
			if (modalCases.size() > 1)
			{
				error = QString::fromUtf8("识别到多个模态工况（%1），请显式传 caseName")
					.arg(modalCases.join(QStringLiteral(", ")));
				return false;
			}
			targetCase = modalCases.first();
		}
		else if (!caseFrames.contains(targetCase))
		{
			error = QString::fromUtf8("工况 %1 不在当前结果中（可用: %2）")
				.arg(targetCase, caseFrames.keys().join(QStringLiteral(", ")));
			return false;
		}

		//阶过滤（orders=工况内 1 起阶号；缺省全部阶）
		const std::vector<int>& allFrames = caseFrames.value(targetCase);
		QList<QPair<int, int>> orderFrames;   // (1起阶号, 全局帧号)
		const QStringList orderParam = listParam(params, "orders");
		QSet<int> wantedOrders;
		for (const QString& o : orderParam)
			wantedOrders.insert(o.toInt());
		for (size_t i = 0; i < allFrames.size(); ++i)
		{
			const int orderNo = static_cast<int>(i) + 1;
			if (!orderParam.isEmpty() && !wantedOrders.contains(orderNo))
				continue;
			orderFrames.append({ orderNo, allFrames[i] });
		}
		if (orderFrames.isEmpty())
		{
			error = QString::fromUtf8("orders 过滤后无有效阶（工况 %1 共 %2 阶）")
				.arg(targetCase).arg(static_cast<int>(allFrames.size()));
			return false;
		}

		mPostRealtimeAnimWidget* rtAnim = cloud->realtimeAnimWidget();
		if (wantVideos && rtAnim == nullptr)
		{
			error = QString::fromUtf8("实时动画浮层未就绪，无法导出模态动画（可传 videos=false 只出云图）");
			return false;
		}
		const int savedMode = rtAnim ? static_cast<int>(rtAnim->mode()) : 0;
		auto pr = postRend->getPostRender();

		QDir().mkpath(outputDir);
		int exportedImages = 0;
		int exportedVideos = 0;
		QStringList failed;

		for (const auto& orderFrame : orderFrames)
		{
			const int orderNo = orderFrame.first;
			const int fi = orderFrame.second;
			const postbridge::FrameMetadata* md = q->frames().metadata(fi);
			const double freqValue = (md != nullptr) ? md->timeOrFreqValue : 0.0;
			const QString baseName = sanitizeName(targetCase) + QStringLiteral("_Order%1_Freq%2")
				.arg(orderNo, 2, 10, QLatin1Char('0'))
				.arg(QString::number(freqValue, 'g', 6));

			//云图：面板真实链应用到本阶帧（同步整幅重绘）
			if (!cloud->applyCloudSelection(viewName, targetCase, qFrameDisplayName(*q, fi),
				varstr, compostr, layerstr, complexStr, markMaxMin))
			{
				failed.append(QStringLiteral("Order%1 云图应用失败").arg(orderNo));
				continue;
			}
			waitViewportPaint(postRend);
			settleMs(settleMsFinal);

			if (wantImages)
			{
				const QString outPath = outputDir + QStringLiteral("/%1.png").arg(baseName);
				if (captureViewportPng(postRend, outPath))
					++exportedImages;
				else
					failed.append(outPath);
			}

			if (wantVideos)
			{
				//正弦参数化引擎（面板懒生成同款参数；本阶云图刚应用=boundProxy 就绪），
				//逐档静态定位+截帧（positionInterpolation 带 Playing 拒绝门，必先 pause）
				mxr::AnimationParams aparams;
				aparams.type = mxr::AnimationParams::Type::Sinusoidal;
				aparams.startFrame = 1;
				aparams.endFrame = mPostRealtimeAnimWidget::kParamStepCount;
				aparams.frameRate = fpsFinal;
				aparams.loop = false;
				if (pr == nullptr || !pr->generateAnimation(aparams))
				{
					failed.append(QStringLiteral("Order%1 正弦引擎生成失败").arg(orderNo));
					rtAnim->setModeForShot(savedMode);
					continue;
				}
				const QString framesDir = outputDir + QStringLiteral("/%1_frames").arg(baseName);
				QDir().mkpath(framesDir);
				bool allStepsOk = true;
				for (int step = 1; step <= mPostRealtimeAnimWidget::kParamStepCount; ++step)
				{
					pr->pause();
					pr->positionInterpolation(step);
					waitViewportPaint(postRend, 250);
					settleMs(20);
					const QString framePng = framesDir + QStringLiteral("/%1_%2.png")
						.arg(baseName).arg(step - 1, 8, 10, QLatin1Char('0'));
					if (!captureViewportPng(postRend, framePng))
					{
						allStepsOk = false;
						break;
					}
				}
				if (!allStepsOk)
				{
					failed.append(QStringLiteral("Order%1 逐档截帧失败").arg(orderNo));
					rtAnim->setModeForShot(savedMode);
					continue;
				}
				QString encodeError;
				const QString videoPath = outputDir + QStringLiteral("/%1.%2").arg(baseName).arg(videoFormat);
				if (mPostExportWordPanel::encodeFramesToVideo(framesDir, baseName, videoPath,
					videoFormat, fpsFinal, &encodeError))
					++exportedVideos;
				else
					failed.append(QStringLiteral("Order%1 编码失败: %2").arg(orderNo).arg(encodeError));
				//恢复帧形态（面板真实链，显示回到静态绑定帧），下一阶云图应用不受
				//参数化显示态残留影响
				rtAnim->setModeForShot(savedMode);
				pr->pause();
				settleMs(100);
			}
		}

		QJsonObject ret;
		ret.insert("case", targetCase);
		ret.insert("orders", static_cast<double>(orderFrames.size()));
		ret.insert("exportedImages", exportedImages);
		ret.insert("exportedVideos", exportedVideos);
		ret.insert("outputDir", QDir::toNativeSeparators(outputDir));
		if (!failed.isEmpty())
			ret.insert("failed", QJsonArray::fromStringList(failed));
		return QString::fromUtf8(QJsonDocument(ret).toJson(QJsonDocument::Compact));
	}

	//——功能3：多工况变量云图批量输出（API_Cloud_ExportCases）——
	//case×variable 双循环：applyCloudSelection 真实链应用（最值标注可选开）→ 截屏；
	//最值数据经 q->value(frame)（应用链已登记值选择，位移族语料同源派生）取
	//minMax+rows 自行 argmax，节点域换算真实号取坐标；汇总 CSV（BOM+CRLF）
	QVariant mPostBatchAPIRegistrar::onCloudExportCases(
		const APIServer::APIParams& params, QString& error)
	{
		const QString outputDir = strParam(params, "outputDir");
		if (outputDir.isEmpty())
		{
			error = QString::fromUtf8("缺少必需参数 outputDir");
			return false;
		}
		const QStringList variables = listParam(params, "variables");
		if (variables.isEmpty())
		{
			error = QString::fromUtf8("缺少必需参数 variables（如 [\"Displacement\",\"Stress\"]）");
			return false;
		}
		const QStringList caseParams = listParam(params, "cases");
		const QString compostr = strParam(params, "component");
		const QString layerstr = strParam(params, "layer");
		const QString complexStr = strParam(params, "complex");
		QString framePolicy = strParam(params, "framePolicy", QStringLiteral("last")).toLower();
		if (!QStringList{ "last", "all", "max" }.contains(framePolicy))
			framePolicy = QStringLiteral("last");
		const bool markMaxMin = boolParam(params, "markMaxMin", true);
		const QString summaryPath = strParam(params, "summaryPath");
		bool settleOk = false;
		const int settleMsValue = strParam(params, "settleMs", QStringLiteral("600")).toInt(&settleOk);
		const int settleMsFinal = (settleOk && settleMsValue >= 0) ? settleMsValue : 600;
		const QString postName = strParam(params, "post");

		const auto q = MIOFile::findPostCorpusQuery(postName);
		if (!q || !q->valid())
		{
			error = QString::fromUtf8("当前无后处理结果数据（先 openResultFiles 打开结果文件）");
			return false;
		}
		auto cloud = mPostInfoHub::getInstance()->cloudResultPanel();
		if (!cloud)
		{
			error = QString::fromUtf8("云图面板未就绪");
			return false;
		}
		auto* postRend = getCVM->getPostRenderWidget();
		if (postRend == nullptr)
		{
			error = QString::fromUtf8("无激活后处理视口");
			return false;
		}
		VMManager->activatePostViewport();
		settleMs(200);
		const QString viewName = postRend->getViewportName();

		const auto groups = qCaseGroups(*q);
		QHash<QString, std::vector<int>> caseFrames;
		QStringList allCaseNames;
		for (const auto& group : groups)
		{
			caseFrames.insert(group.first, group.second);
			allCaseNames.append(group.first);
		}
		QStringList targetCases = caseParams.isEmpty() ? allCaseNames : caseParams;
		for (const QString& c : targetCases)
		{
			if (!caseFrames.contains(c))
			{
				error = QString::fromUtf8("工况 %1 不在当前结果中（可用: %2）")
					.arg(c, allCaseNames.join(QStringLiteral(", ")));
				return false;
			}
		}

		QDir().mkpath(outputDir);
		int exportedImages = 0;
		QStringList failed;
		QList<QStringList> summaryRows;
		summaryRows.append(QStringList{ "case", "variable", "frame", "timeOrFreq",
			"maxValue", "maxObject", "maxX", "maxY", "maxZ",
			"minValue", "minObject" });

		for (const QString& caseName : targetCases)
		{
			const std::vector<int>& frames = caseFrames.value(caseName);
			if (frames.empty())
				continue;
			for (const QString& varName : variables)
			{
				//目标帧解析：last=工况末帧 / all=全帧 / max=全程最大值帧
				//（max 预扫=逐帧应用读最值选最优帧，位移族 valueAt 断供也成立）
				QList<int> targetFrames;
				if (framePolicy == QStringLiteral("all"))
				{
					for (int f : frames)
						targetFrames.append(f);
				}
				else if (framePolicy == QStringLiteral("max"))
				{
					double bestMax = -std::numeric_limits<double>::max();
					int bestFrame = -1;
					for (int f : frames)
					{
						if (!cloud->applyCloudSelection(viewName, caseName,
							qFrameDisplayName(*q, f), varName, compostr, layerstr, complexStr, false))
							break;
						waitViewportPaint(postRend);
						settleMs(50);
						std::pair<float, float> mm;
						if (q->value(f).minMax(mm) && mm.second > bestMax)
						{
							bestMax = mm.second;
							bestFrame = f;
						}
					}
					if (bestFrame > 0)
						targetFrames.append(bestFrame);
				}
				else
				{
					targetFrames.append(frames.back());
				}

				for (int fi : targetFrames)
				{
					const postbridge::FrameMetadata* md = q->frames().metadata(fi);
					const double tOrF = (md != nullptr) ? md->timeOrFreqValue : 0.0;
					if (!cloud->applyCloudSelection(viewName, caseName,
						qFrameDisplayName(*q, fi), varName, compostr, layerstr, complexStr, markMaxMin))
					{
						failed.append(QStringLiteral("%1/%2/F%3 应用失败").arg(caseName, varName).arg(fi));
						continue;
					}
					waitViewportPaint(postRend);
					settleMs(settleMsFinal);

					//分量标注取面板实际生效查询名（component 传空=变量默认分量）
					QString compoTag = compostr;
					if (compoTag.isEmpty())
					{
						if (auto* guidata = getCVM->getGUIDataByPostRender(postRend))
							compoTag = guidata->_cloudCompo;
					}
					const QString baseName = sanitizeName(caseName) + QStringLiteral("_") +
						sanitizeName(varName) + QStringLiteral("_") + sanitizeName(compoTag) +
						QStringLiteral("_F%1").arg(fi);
					const QString outPath = outputDir + QStringLiteral("/%1.png").arg(baseName);
					if (captureViewportPng(postRend, outPath))
						++exportedImages;
					else
						failed.append(outPath);

					//最值与位置（应用链已登记值选择；节点域 rows 键=连续号，换算真实
					//号后取初始坐标；单元域 rows 键=真实单元号，坐标不适用留空）
					QStringList row;
					row << caseName << varName << QString::number(fi) << QString::number(tOrF, 'g', 10);
					std::pair<float, float> mm;
					const auto view = q->value(fi);
					if (!view.empty() && view.minMax(mm))
					{
						int maxCid = -1, minCid = -1;
						double maxV = mm.second, minV = mm.first;
						for (const auto& kv : view.rows())
						{
							if (maxCid < 0 || kv.second > maxV) { maxV = kv.second; maxCid = kv.first; }
							if (minCid < 0 || kv.second < minV) { minV = kv.second; minCid = kv.first; }
						}
						const int varType = view.varType();
						const int maxObj = (varType == 0) ? q->realIdOf(maxCid) : maxCid;
						const int minObj = (varType == 0) ? q->realIdOf(minCid) : minCid;
						row << QString::number(static_cast<double>(maxV), 'g', 10) << QString::number(maxObj);
						MxPostStruct::Vec3 pos;
						if (varType == 0 && maxObj > 0 && q->node(maxObj).position(fi, pos))
							row << QString::number(pos.x, 'g', 10) << QString::number(pos.y, 'g', 10)
								<< QString::number(pos.z, 'g', 10);
						else
							row << QString() << QString() << QString();
						row << QString::number(static_cast<double>(minV), 'g', 10) << QString::number(minObj);
					}
					else
					{
						row << QString() << QString() << QString() << QString() << QString()
							<< QString() << QString();
					}
					summaryRows.append(row);
				}
			}
		}

		QString summaryWritten;
		if (!summaryPath.isEmpty() && writeCsvFile(summaryPath, summaryRows))
			summaryWritten = summaryPath;
		else if (!summaryPath.isEmpty())
			failed.append(QStringLiteral("汇总写出失败: %1").arg(summaryPath));

		QJsonObject ret;
		ret.insert("exportedImages", exportedImages);
		ret.insert("summaryRows", summaryRows.size() - 1);
		if (!summaryWritten.isEmpty())
			ret.insert("summary", QDir::toNativeSeparators(summaryWritten));
		ret.insert("outputDir", QDir::toNativeSeparators(outputDir));
		if (!failed.isEmpty())
			ret.insert("failed", QJsonArray::fromStringList(failed));
		return QString::fromUtf8(QJsonDocument(ret).toJson(QJsonDocument::Compact));
	}

	//——功能2：批量节点/单元曲线提取落图（API_Curve_ExtractBatch）——
	//读值链=extractTimeHistoryCurves 共享件（与曲线提取面板同一条链）；落图=
	//addCurveBatchToPage 批量门面（present=true 走 presentProducedCharts 切页呈现，
	//false 走 registerChartsOnPage 静默登记）；csvPath 给出时导出 BOM+CRLF CSV
	QVariant mPostBatchAPIRegistrar::onCurveExtractBatch(
		const APIServer::APIParams& params, QString& error)
	{
		const QStringList idParams = listParam(params, "ids");
		QList<int> ids;
		for (const QString& idStr : idParams)
		{
			bool ok = false;
			const int id = idStr.toInt(&ok);
			if (ok && id > 0)
				ids.append(id);
		}
		if (ids.isEmpty())
		{
			error = QString::fromUtf8("缺少必需参数 ids（节点/单元真实号列表）");
			return false;
		}
		const QString varName = strParam(params, "variable");
		if (varName.isEmpty())
		{
			error = QString::fromUtf8("缺少必需参数 variable");
			return false;
		}
		const QString objectType = strParam(params, "objectType", QStringLiteral("auto")).toLower();
		QStringList compos = listParam(params, "components");
		QStringList layers = listParam(params, "layers");
		const QString complexStr = strParam(params, "complex");
		bool layoutOk = false;
		const int layoutInt = strParam(params, "layout", QStringLiteral("0")).toInt(&layoutOk);
		const auto layout = static_cast<PostCurve::CurveBatchLayout>(
			(layoutOk && layoutInt >= 0 && layoutInt <= 4) ? layoutInt : 0);
		const QString pageName = strParam(params, "pageName", QStringLiteral("曲线提取(Python)"));
		const QString csvPath = strParam(params, "csvPath");
		const bool present = boolParam(params, "present", true);
		const QString postName = strParam(params, "post");

		const auto q = MIOFile::findPostCorpusQuery(postName);
		if (!q || !q->valid())
		{
			error = QString::fromUtf8("当前无后处理结果数据（先 openResultFiles 打开结果文件）");
			return false;
		}
		const postbridge::FrameVariableMetadata* entry0 = qFirstVariableEntry(*q, varName);
		if (entry0 == nullptr)
		{
			error = QString::fromUtf8("变量 %1 不在当前结果中").arg(varName);
			return false;
		}

		//分量缺省=该变量全部分量（GUI 规则追加后的完整表，含 Mag 伪分量）；
		//层缺省=空（无层维度）；objectType 仅用于结果元信息（域由首帧命中条目自判）。
		//component（单数，便捷函数 extractCurves(component=...) 透传形态）与
		//components（列表）二选一，列表优先（真机走查抓到的参数名差异）
		if (compos.isEmpty())
		{
			const QString singleCompo = strParam(params, "component");
			if (!singleCompo.isEmpty())
				compos.append(singleCompo);
		}
		if (compos.isEmpty())
			compos = qCompoNamesOf(*entry0);
		if (compos.isEmpty())
			compos.append(QString());
		if (layers.isEmpty())
			layers.append(QString());
		const QStringList cplxForms = complexStr.isEmpty() ? QStringList() : QStringList{ complexStr };
		MIOFile::CurveKey keyGen;
		const QList<MIOFile::CurveKey> keys = keyGen.generateCurveKeys(compos, layers, cplxForms);

		const TimeHistoryResult hist = extractTimeHistoryCurves(*q, varName, ids, keys);
		if (hist.names.isEmpty())
		{
			error = QString::fromUtf8("曲线提取失败（值全不在场或读值失败）");
			return false;
		}

		//组装（与面板同口径：分组键=分量、对象=节点/单元号、来源五元组）
		QList<PostCurve::CurveBatchItem> items;
		const QString objWord = (hist.varType == 1) ? QString::fromUtf8("单元") : QString::fromUtf8("节点");
		for (int id : ids)
		{
			for (const MIOFile::CurveKey& key : keys)
			{
				const QString cname = QString::fromUtf8("Time-%1_%2-ID%3")
					.arg(varName).arg(key.toString()).arg(id);
				if (!hist.yValues.contains(cname))
					continue;
				PostCurve::CurveBatchItem item;
				item.name = cname;
				item.xData = hist.xValues;
				item.yData = hist.yValues.value(cname);
				item.group = key.component;
				item.sourceFile = postName;
				item.schema = varName;
				item.object = objWord + QStringLiteral(" %1").arg(id);
				item.component = key.toString();
				items.append(item);
			}
		}

		auto* controller = PostCurve::mCurveDocController::getInstance();
		QList<int> createdCharts;
		const int pageId = controller->addCurveBatchToPage(items, layout, pageName, -1,
			QStringLiteral("Time"), varName, -1, &createdCharts);
		if (pageId < 0)
		{
			error = QString::fromUtf8("曲线绘制失败");
			return false;
		}
		//呈现/静默登记收口（工厂单写者：切页选最小格数布局呈现 或 呈现集冻结静默）
		if (!createdCharts.isEmpty())
		{
			auto* factory = PostCurve::mCurveViewportFactory::getInstance();
			if (present)
				factory->presentProducedCharts(pageId, createdCharts);
			else
				factory->registerChartsOnPage(pageId, createdCharts);
		}

		QString csvWritten;
		if (!csvPath.isEmpty())
		{
			QList<QStringList> rows;
			QStringList header{ "X" };
			for (const QString& cname : hist.names)
				header.append(cname);
			rows.append(header);
			const int rowCount = hist.xValues.size();
			int maxYLen = rowCount;
			for (const QString& cname : hist.names)
				maxYLen = qMax(maxYLen, hist.yValues.value(cname).size());
			for (int i = 0; i < maxYLen; ++i)
			{
				QStringList row;
				row.append(i < rowCount ? QString::number(hist.xValues.at(i), 'g', 16) : QString());
				for (const QString& cname : hist.names)
				{
					const QVector<double>& y = hist.yValues.value(cname);
					row.append(i < y.size() ? QString::number(y.at(i), 'g', 16) : QString());
				}
				rows.append(row);
			}
			if (writeCsvFile(csvPath, rows))
				csvWritten = csvPath;
			else
				outputMsg(QString::fromUtf8("曲线 CSV 写出失败: %1").arg(csvPath), true);
		}

		QJsonObject ret;
		ret.insert("curves", hist.names.size());
		ret.insert("pageId", pageId);
		if (!csvWritten.isEmpty())
			ret.insert("csv", QDir::toNativeSeparators(csvWritten));
		QJsonArray idsArr;
		for (int id : ids)
			idsArr.append(static_cast<double>(id));
		ret.insert("ids", idsArr);
		ret.insert("objectType", (hist.varType == 1) ? QStringLiteral("element") : QStringLiteral("node"));
		return QString::fromUtf8(QJsonDocument(ret).toJson(QJsonDocument::Compact));
	}

	//——功能4：多工况同变量多窗口同步视图（API_View_CreateCaseMatrix）——
	//新页（全局信号请求主窗代办，同线程直连=同步）→ 逐工况 newViewport（sig_
	//viewportAdded 自动挂当前页）→ applyResultToViewports 批量绑定 → 逐视口激活
	//+applyCloudSelection → 布局/相机联动收口
	QVariant mPostBatchAPIRegistrar::onViewCreateCaseMatrix(
		const APIServer::APIParams& params, QString& error)
	{
		const QStringList caseParams = listParam(params, "cases");
		if (caseParams.isEmpty())
		{
			error = QString::fromUtf8("缺少必需参数 cases（工况名列表）");
			return false;
		}
		const QString varName = strParam(params, "variable");
		if (varName.isEmpty())
		{
			error = QString::fromUtf8("缺少必需参数 variable");
			return false;
		}
		const QString compostr = strParam(params, "component");
		const QString layerstr = strParam(params, "layer");
		const QString complexStr = strParam(params, "complex");
		QString framePolicy = strParam(params, "framePolicy", QStringLiteral("last")).toLower();
		if (!QStringList{ "last", "all", "max" }.contains(framePolicy))
			framePolicy = QStringLiteral("last");
		const QString pageName = strParam(params, "pageName", QStringLiteral("工况对比"));
		bool layoutOk = false;
		const int layoutIdx = strParam(params, "layout", QStringLiteral("-1")).toInt(&layoutOk);
		const int layoutFinal = (layoutOk && layoutIdx >= 0) ? layoutIdx : -1;
		const bool syncCamera = boolParam(params, "syncCamera", true);
		bool settleOk = false;
		const int settleMsValue = strParam(params, "settleMs", QStringLiteral("400")).toInt(&settleOk);
		const int settleMsFinal = (settleOk && settleMsValue >= 0) ? settleMsValue : 400;
		const QString postName = strParam(params, "post");

		const auto q = MIOFile::findPostCorpusQuery(postName);
		if (!q || !q->valid())
		{
			error = QString::fromUtf8("当前无后处理结果数据（先 openResultFiles 打开结果文件）");
			return false;
		}
		auto cloud = mPostInfoHub::getInstance()->cloudResultPanel();
		if (!cloud)
		{
			error = QString::fromUtf8("云图面板未就绪");
			return false;
		}
		auto* postRend = getCVM->getPostRenderWidget();
		if (postRend == nullptr)
		{
			error = QString::fromUtf8("无激活后处理视口");
			return false;
		}
		const QString postActual = postRend->getPostDataName();
		const QString currentView = postRend->getViewportName();

		const auto groups = qCaseGroups(*q);
		QHash<QString, std::vector<int>> caseFrames;
		QStringList allCaseNames;
		for (const auto& group : groups)
		{
			caseFrames.insert(group.first, group.second);
			allCaseNames.append(group.first);
		}
		for (const QString& c : caseParams)
		{
			if (!caseFrames.contains(c))
			{
				error = QString::fromUtf8("工况 %1 不在当前结果中（可用: %2）")
					.arg(c, allCaseNames.join(QStringLiteral(", ")));
				return false;
			}
		}

		//1. 新建视图页并切换（PostWindow 不依赖 MainWindow，经全局信号请求主窗代办）
		emit MechCommon::mMechGlobalSignals::getInstance()->sig_requestCreateViewPage(pageName);
		settleMs(200);

		//2. 确保当前视口模型=本结果的后处理模型（newViewport 落到当前模型）
		VMManager->activatePostViewport(currentView);
		settleMs(200);

		//3. 批量建视口（自动挂当前页+自动激活）
		QStringList newViews;
		for (const QString& caseName : caseParams)
		{
			const QString vname = uniqueViewportName(QStringLiteral("云图-%1").arg(caseName));
			VMManager->newViewport(MxFunctions::ViewportPost3D, vname);
			newViews.append(vname);
			settleMs(settleMsFinal);
		}

		//4. 结果批量绑定+面板级联（会话恢复同链）
		mPostInfoHub::getInstance()->applyResultToViewports(newViews, postActual);
		settleMs(settleMsFinal * 2);

		//5. 逐视口激活+驱动云图（面板单实例跨视口：激活=switchViewGuard 同步对象）
		QStringList failed;
		for (int i = 0; i < newViews.size(); ++i)
		{
			const QString& caseName = caseParams.at(i);
			const std::vector<int>& frames = caseFrames.value(caseName);
			if (frames.empty())
				continue;
			int fi = frames.back();
			if (framePolicy == QStringLiteral("all"))
			{
				//all 语义对多窗口不适用（一窗一静态画面），取末帧并提示
				outputMsg(QString::fromUtf8("API_View_CreateCaseMatrix：framePolicy=all 不适用，视口 %1 取末帧").arg(newViews.at(i)), true);
			}
			const int viewportId = viewportIdByName(newViews.at(i));
			if (viewportId >= 0)
				VMManager->activateViewportByID(viewportId);
			else
				VMManager->activatePostViewport(newViews.at(i));
			settleMs(settleMsFinal);
			if (!cloud->applyCloudSelection(newViews.at(i), caseName,
				qFrameDisplayName(*q, fi), varName, compostr, layerstr, complexStr, false))
			{
				failed.append(QStringLiteral("%1/%2 应用失败").arg(newViews.at(i), caseName));
				continue;
			}
			settleMs(settleMsFinal);
		}

		//6. 布局 + 相机联动收口（布局经全局信号主窗代办，联动=管理器两两相机同步）
		if (layoutFinal >= 0)
			emit MechCommon::mMechGlobalSignals::getInstance()->sig_requestSetViewPageLayout(layoutFinal);
		if (syncCamera)
			VMManager->setViewportSync(true);
		settleMs(200);

		QJsonObject ret;
		ret.insert("views", QJsonArray::fromStringList(newViews));
		ret.insert("page", pageName);
		ret.insert("sync", syncCamera);
		if (!failed.isEmpty())
			ret.insert("failed", QJsonArray::fromStringList(failed));
		return QString::fromUtf8(QJsonDocument(ret).toJson(QJsonDocument::Compact));
	}
}
