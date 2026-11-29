#include "mStrengthReportAutoCapture.h"

#include "mStrengthReportAutoPreview.h"   //AutoAssembler::compositeResultName（T3-3① 复合格式唯一镜像）
#include "mStrengthReportCollector.h"     //saveViewportScreenshot（LogoFlipGuard RAII 零改动复用）
#include "mStrengthReportConfig.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QMetaObject>
#include <QTimer>

#include "mViewportModelManager.h"        //getCVM（只读调用——Collector::currentPostDb 同源链）
#include "mViewportModel.h"               //getGUIDataByViewName（guidata 公共字段写面）
#include "mxr/view/REBUILD_PostRend.h"    //getPostRenderWidget/getViewportName/getPostRender
#include "mxr/view/CCSMRendWidget.h"      //【前处理视口截图支持】getPreRenderWidget 完整类型
#include "PreViewportWidget.h"           //【前处理视口截图支持】getPreViewportWidget 完整类型
#include "mGlobalSignals.h"               //outputMessageSig（进度/失败分类消息）
#include "mPostCorpusUiHelpers.h"    // qRegisteredResultVarName（G1 登记态读侧）
#include "mIMxdbFileNewChain.h"          // findPostCorpusQuery（db 键发放面）
#include "PostBridge/PostCorpusQuery.h"  // q 完整类型（valid/parts）
#include "mMechGlobalSignals.h"           //MechCommon::mMechGlobalSignals::changedFrame（仅帧维
                                          //应用切帧链——与用户手动操作完全同链，试点同源）
                                          //+getResultVarNameByFrameID（缓存旁证只读）
#include "mPostDataManager.h"             //Physical_Post 管理器头（db 取数链已随 X1 库族退役；现无直接调用，防传递依赖缺口暂留）
#include "mPostGUIData.h"                 //guidata 公共字段（_cloudCase/_cloudFrame/…——13 §4.4）
#include "mPostInfoHub.h"                 //cloudResultPanel()（mPostInfoHub.h:137 公开）
#include "mPost3DResult.h"                //mPost3DResultPanel 完整类型（reloadCloudFromGUIData
                                          //public 入口 mPost3DResult.h:183-190——只读调用）
#include "mModelData.h"
#include "mPhysicalFieldEnum.h"

#include <cmath>
using namespace PostData;


using namespace MechPreData;
using namespace MxFunctions;

namespace StrengthReport
{
	namespace
	{
		//单槽预算（NFR-3.1：单槽 ≤5s，批量 ≤N×5s；三道闸全部在预算内——回显校验闸早退
		//即跳不贴上限、缓存旁证宽限 share 同一预算）
		const int kSlotBudgetMs = 5000;
		//缓存旁证单次轮询间隔（回显校验判据 b 的宽限轮询步长）
		const int kCachePollMs = 100;
		//上屏防抖（D3-4 初值 200ms，S6 真机实测回填——二期试点同源定值）
		const int kDebounceMs = 200;


		QString reasonText(const QString& code, const QString& slotKey)
		{
			if (code == QStringLiteral("ViewportClosed"))
				return QStringLiteral("槽「%1」无激活后处理视口/视口已关闭，该槽留空，导出时显示“-”并在汇总中提醒，后续槽继续").arg(slotKey);
			if (code == QStringLiteral("RenderUnreachable"))
				return QStringLiteral("槽「%1」3D 渲染不可用，该槽留空，导出时显示“-”并在汇总中提醒").arg(slotKey);
			if (code == QStringLiteral("Playing"))
				return QStringLiteral("槽「%1」动画播放中，该槽留空（请先停止动画再导出）").arg(slotKey);
			if (code == QStringLiteral("MappingMismatch"))
				return QStringLiteral("槽「%1」对应设置与当前工况/变量/分量不一致，请检查[对应设置…]；该槽留空，导出时显示“-”并在汇总中提醒").arg(slotKey);
			if (code == QStringLiteral("Timeout"))
				return QStringLiteral("槽「%1」画面就绪等待超时（等待 5 秒），该槽留空，导出时显示“-”并在汇总中提醒").arg(slotKey);
			if (code == QStringLiteral("Aborted"))
				return QStringLiteral("槽「%1」批量截图被中止（视口/对话框关闭），该槽留空").arg(slotKey);
			if (code == QStringLiteral("GrabFailed"))
				return QStringLiteral("槽「%1」截图保存失败，该槽留空，导出时显示“-”并在汇总中提醒").arg(slotKey);
			if (code == QStringLiteral("ImageUnreadable"))
				return QStringLiteral("槽「%1」截图文件不可读（疑为空图或写盘异常），该槽留空（请重新截图或核对显示）").arg(slotKey);
			return code;
		}
	}

	mStrengthReportAutoCapture::mStrengthReportAutoCapture(QObject* parent)
		: QObject(parent)
	{
	}

	QMap<QString, CaptureMapping> mStrengthReportAutoCapture::mappingsFromConfig(
		const mStrengthReportProjectConfig* cfg, const QStringList& slotKeys)
	{
		QMap<QString, CaptureMapping> bySlot;
		QMap<QString, QMap<QString, CaptureMapping>> byCaseSlot;
		mappingsFromConfig(cfg, slotKeys, bySlot, byCaseSlot);
		return bySlot;
	}

	void mStrengthReportAutoCapture::mappingsFromConfig(
		const mStrengthReportProjectConfig* cfg, const QStringList& slotKeys,
		QMap<QString, CaptureMapping>& bySlot,
		QMap<QString, QMap<QString, CaptureMapping>>& byCaseSlot)
	{
		//【工况感知 03 §3.1-34】拆两表解析：bySlot=通配表（无"|case|"段键，存量
		//键原语义 O6）；byCaseSlot=具体工况表（键=槽键|case|<工况名>）。旧单表形态
		//=只取通配表的退化视图（调用方兼容锚）
		bySlot.clear();
		byCaseSlot.clear();
		if (cfg == nullptr)
			return;
		const QString caseSep = QStringLiteral("|case|");
		for (const QString& rawKey : slotKeys)
		{
			//工况感知扩维键展开：宿主槽键+归属工况（无分隔段=通配）
			QString key = rawKey;
			QString ownerCase;
			const int sep = rawKey.indexOf(caseSep);
			if (sep >= 0)
			{
				key = rawKey.left(sep);
				ownerCase = rawKey.mid(sep + caseSep.size());
			}
			CaptureMapping m;
			const QJsonObject quad = cfg->slotMappings.value(rawKey);
			if (!quad.isEmpty())
			{
				//四元组解析（批次 B Config load 同款校验：frame>0 才有效；case/var/compo
				//可空=仅帧维；var=="SolidColor"=网格图伪变量→仅帧维应用，13 §3 批次 C）
				m.caseName = quad.value(QStringLiteral("case")).toString();
				m.frameId = quad.value(QStringLiteral("frame")).toInt(-1);
				m.var = quad.value(QStringLiteral("var")).toString();
				m.compo = quad.value(QStringLiteral("compo")).toString();
				m.frameOnly = m.var.isEmpty()
					|| m.var.compare(QStringLiteral("SolidColor"), Qt::CaseInsensitive) == 0;
			}
			else
			{
				//R3-9：旧 slotFrameMap int 形态=四元组仅帧维特例（O3-2 兼容读取——
				//slotFrameMap/slotMappings 各自独立装载互不迁移，消费面按此优先序；
				//仅通配键回退旧形态，具体工况键无旧形态）
				const int legacyFrame = cfg->slotFrameMap.value(key, -1);
				if (legacyFrame <= 0)
					continue;   //两处皆无=该槽未映射（调用方=跳过槽保持现状，非失败）
				m.frameId = legacyFrame;
				m.frameOnly = true;
			}
			if (ownerCase.isEmpty())
				bySlot.insert(key, m);
			else
				byCaseSlot[key].insert(ownerCase, m);
		}
	}

	QList<CaptureTarget> mStrengthReportAutoCapture::expandTargets(
		const QMap<QString, CaptureMapping>& bySlot,
		const QMap<QString, QMap<QString, CaptureMapping>>& byCaseSlot,
		const QStringList& autoCaseNames)
	{
		//【工况感知/FR-14】执行清单展开（纯函数）：具体工况记录优先（覆盖通配）；
		//通配记录展开=其余自动工况各一条 sharedPath=true（同 path 只抓一次，O6）；
		//autoCaseNames 空=旧签名兼容形态（每通配槽单目标，caseName 空）。
		//发射序契约同构：通配在前（槽字典序）、具体按清单序在后
		QList<CaptureTarget> targets;
		for (auto it = bySlot.constBegin(); it != bySlot.constEnd(); ++it)
		{
			const QString slotKey = it.key();
			QStringList remaining;
			for (const QString& cn : autoCaseNames)
			{
				if (!byCaseSlot.value(slotKey).contains(cn))
					remaining.append(cn);
			}
			if (remaining.isEmpty() && !autoCaseNames.isEmpty())
				continue;   //全部自动工况被具体记录覆盖=该槽不产通配目标
			if (autoCaseNames.isEmpty())
			{
				CaptureTarget t;
				t.caseName = QString();
				t.slotKey = slotKey;
				t.mapping = it.value();
				t.sharedPath = true;
				targets.append(t);
				continue;
			}
			for (const QString& cn : remaining)
			{
				CaptureTarget t;
				t.caseName = cn;
				t.slotKey = slotKey;
				t.mapping = it.value();
				t.sharedPath = true;
				targets.append(t);
			}
		}
		for (auto it = byCaseSlot.constBegin(); it != byCaseSlot.constEnd(); ++it)
		{
			for (auto cit = it.value().constBegin(); cit != it.value().constEnd(); ++cit)
			{
				CaptureTarget t;
				t.caseName = cit.key();
				t.slotKey = it.key();
				t.mapping = cit.value();
				t.sharedPath = false;   //具体记录=该工况专用（独立落盘，FR-14 互不覆盖）
				targets.append(t);
			}
		}
		return targets;
	}

	QString mStrengthReportAutoCapture::classifySlotFailure(bool viewportOk, bool renderOk,
		bool playing, bool mappingValid, bool preGuardOk, bool received, bool aborted,
		bool deadlineHit, bool cacheMismatch)
	{
		//分类优先级（T3-2：中止/不可达/失配先于超时——失败原因分类正确性=FR-334 验收项）
		if (aborted)
			return QStringLiteral("Aborted");
		if (!viewportOk)
			return QStringLiteral("ViewportClosed");
		if (!renderOk)
			return QStringLiteral("RenderUnreachable");
		if (playing)
			return QStringLiteral("Playing");
		if (!mappingValid)
			return QStringLiteral("MappingMismatch");
		if (!preGuardOk)
			return QStringLiteral("MappingMismatch");   //reloadCloudFromGUIData 早退守卫前置复刻
		if (cacheMismatch)
			return QStringLiteral("MappingMismatch");   //缓存旁证失配=E3-8，不落超时误报（T3-2）
		if (deadlineHit)
			return QStringLiteral("Timeout");
		if (!received)
			return QStringLiteral("Timeout");
		return QString();
	}

	bool mStrengthReportAutoCapture::isSuspectMonochrome(const QImage& img)
	{
		//O3-5 双判据（13 §4.4 步④）：64×64 降采样→亮度极差≤ε1 且 标准差≤ε2→可疑。
		//ε 初值保守（ε1=6/255、ε2=2.0——黑图/纯色/近纯色命中，网格图细线降采样混合后
		//极差远超 ε1 不误伤；真机矩阵定版）。图空=false（调用方按不可读分类，防假图）
		if (img.isNull() || img.width() <= 0 || img.height() <= 0)
			return false;
		const QImage small = img.scaled(64, 64, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
			.convertToFormat(QImage::Format_Grayscale8);
		if (small.isNull())
			return false;
		double sum = 0.0;
		double sumSq = 0.0;
		int minV = 255;
		int maxV = 0;
		const int n = small.width() * small.height();
		for (int y = 0; y < small.height(); ++y)
		{
			const uchar* line = small.constScanLine(y);
			for (int x = 0; x < small.width(); ++x)
			{
				const int v = line[x];
				sum += v;
				sumSq += double(v) * double(v);
				if (v < minV) minV = v;
				if (v > maxV) maxV = v;
			}
		}
		const double mean = sum / n;
		const double std = std::sqrt(sumSq / n - mean * mean);
		return (maxV - minV) <= 6 && std <= 2.0;
	}

	void mStrengthReportAutoCapture::abortBatch()
	{
		//R3-7/B-6① 同口径：等待期间视口关闭/移除/对话框关闭→立即中止（无落图）。
		//仅在批量活跃时生效；旗标由 runBatch 复位
		if (_batchActive)
		{
			_batchAborted = true;
			if (_batchLoop != nullptr)
				_batchLoop->quit();
		}
	}

	QList<CaptureSlotResult> mStrengthReportAutoCapture::runBatch(
		const QList<CaptureTarget>& targets, bool watermarkOff, QWidget* hideDuringGrab,
		const std::function<void(int, int, const QString&)>& progress)
	{
		//【工况感知 03 §3.1-35】逐 Target 走既有 captureOne 四步链；sharedPath=同槽
		//通配记录只抓一次（O6：通配=各自动工况共享同 path，首抓结果广播到其余工况）
		QList<CaptureSlotResult> results;
		_batchAborted = false;
		_batchActive = true;
		const int total = targets.size();
		QMap<QString, CaptureSlotResult> slotDone;   //通配共享槽首抓结果（槽键→广播源）
		for (int i = 0; i < total; ++i)
		{
			const CaptureTarget& t = targets.at(i);
			if (progress != nullptr)
				progress(i + 1, total, t.slotKey);
			_batchHint = t.fileNameHint;   //【工况感知/FR-13】图号命名 Hint 透传落盘链
			if (t.sharedPath && slotDone.contains(t.slotKey))
			{
				//通配广播：同 path 已抓（含失败留空语义）——其余工况复用同一结果
				CaptureSlotResult rb = slotDone.value(t.slotKey);
				rb.caseName = t.caseName;
				results.append(rb);
				continue;
			}
			CaptureSlotResult r;
			r.caseName = t.caseName;
			r.slotKey = t.slotKey;
			if (_batchAborted)
			{
				//上一槽中止后剩余槽全部留空（中止通道语义——不再逐槽尝试）
				r.reasonCode = QStringLiteral("Aborted");
				r.reason = reasonText(r.reasonCode, t.slotKey);
				results.append(r);
				if (t.sharedPath)
					slotDone.insert(t.slotKey, r);
				continue;
			}
			r = captureOne(t.mapping, t.slotKey, watermarkOff, hideDuringGrab, t.preSource);
			r.caseName = t.caseName;
			if (r.ok)
			{
				MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(0,
					QStringLiteral("[强度报告]%1槽「%2」自动截图已保存：%3%4")
						.arg(t.caseName.isEmpty() ? QString()
								: QStringLiteral("工况「%1」").arg(t.caseName),
							t.slotKey, r.path,
							r.suspect ? QStringLiteral("（⚠ 可疑·近单色，请核对缩略图）")
								: QString()), true);
			}
			else
			{
				//E3-6：逐槽失败不阻塞——原因分类聚合，后续槽继续
				MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1,
					QStringLiteral("[强度报告]%1").arg(r.reason), true);
			}
			if (t.sharedPath)
				slotDone.insert(t.slotKey, r);   //通配首抓=广播源（成功/失败语义一致传播）
			results.append(r);
		}
		_batchActive = false;
		_batchAborted = false;
		return results;
	}

	QList<CaptureSlotResult> mStrengthReportAutoCapture::runBatch(
		const QMap<QString, CaptureMapping>& mappings, const QStringList& slotKeys,
		bool watermarkOff, QWidget* hideDuringGrab,
		const std::function<void(int, int, const QString&)>& progress)
	{
		//旧签名兼容（03 §3.1-35"保留旧签名内部调 expandTargets"）：仅通配表、
		//空工况清单=每映射槽单目标（caseName 空）——行为与工况化前逐槽链等价
		QMap<QString, QMap<QString, CaptureMapping>> emptyByCaseSlot;
		const QList<CaptureTarget> targets = expandTargets(mappings, emptyByCaseSlot,
			QStringList());
		return runBatch(targets, watermarkOff, hideDuringGrab, progress);
	}

	CaptureSlotResult mStrengthReportAutoCapture::captureOne(
		const CaptureMapping& mapping, const QString& slotKey, bool watermarkOff,
		QWidget* hideDuringGrab, bool preSource)
	{
		CaptureSlotResult r;
		r.slotKey = slotKey;
		QElapsedTimer budget;
		budget.start();

		//【前处理视口截图支持 2026-11-19】前处理来源槽早分支：映射对 pre 槽不适用
		//（无工况/帧/变量/分量对齐语义）——跳过回放与就绪等待，直接激活前处理视口
		//抓取（激活链=与用户运行时切视口同链 VMManager::activatePreViewport，
		//mViewTreeFunction 静态同名包装既有先例）。失败原因码沿用既有分类
		//【前处理跨模型激活修复 2026-11-19】激活改 activatePreViewportGlobal（跨模型；
		//既有 activatePreViewport 只扫当前模型，后处理上下文恒空操作=实测断点）；
		//激活前快照项目标识经 projectIdHint 下传（激活后 currentProjectId 取当前模型
		//后处理 rend 必为空→误落 default）；saveViewportScreenshot 内部已按其入口
		//视口恢复，此处再按本函数入口视口兜底恢复一次（两段恢复幂等）
		if (preSource)
		{
			const QString snapProjectId = mStrengthReportCollector::currentProjectId();
			const int entryViewportId = VMManager->currentViewportID();
			VMManager->activatePreViewportGlobal();
			QWidget* preWin = getCVM->getPreViewportWidget();
			mxr::CCSMRendWidget* preRend = getCVM->getPreRenderWidget();
			if (preWin == nullptr && preRend == nullptr)
			{
				r.reasonCode = QStringLiteral("ViewportClosed");
				r.reason = reasonText(r.reasonCode, slotKey);
				return r;
			}
			QWidget* syncHost = (preWin != nullptr) ? preWin : preRend;
			//上屏同步+防抖（与 post 链步③同序：update+processEvents→grab→200ms）
			syncHost->update();
			QApplication::processEvents();
			syncHost->grab();
			QEventLoop preDebounce;
			QTimer::singleShot(kDebounceMs, &preDebounce, &QEventLoop::quit);
			preDebounce.exec();
			//【A-G7 修复（tdr-export-audit 低危）】中止链覆盖 pre 防抖窗口：abortBatch
			//仅 quit 注册过的 _batchLoop，pre 分支本地防抖 loop 不在册——用户[取消]/
			//关闭/视口切换落在 200ms 窗口内时，此前无复查即落盘回写成功（与 post 链
			//"中止=无落图/剩余槽 Aborted"语义不一致）。防抖后复查，命中走 Aborted
			//（结果经 runBatch 收口按中止通道呈现，取消留用不清空原状）
			if (_batchAborted)
			{
				r.reasonCode = QStringLiteral("Aborted");
				r.reason = reasonText(r.reasonCode, slotKey);
				return r;
			}
			QString preErr;
			QString preWarn;
			const bool grabOk = mStrengthReportCollector::saveViewportScreenshot(slotKey,
				hideDuringGrab, watermarkOff, r.path, preErr, &preWarn, _batchHint,
				QStringLiteral("pre"), snapProjectId);
			if (entryViewportId > 0 && entryViewportId != VMManager->currentViewportID())
				VMManager->activateViewportByID(entryViewportId);   //用户上下文还原（幂等兜底）
			if (!grabOk)
			{
				r.reasonCode = QStringLiteral("GrabFailed");
				r.reason = preErr.isEmpty() ? reasonText(r.reasonCode, slotKey) : preErr;
				return r;
			}
			const QImage preGrabbed(r.path);
			if (preGrabbed.isNull())
			{
				r.reasonCode = QStringLiteral("ImageUnreadable");
				r.reason = reasonText(r.reasonCode, slotKey);
				return r;
			}
			r.ok = true;
			r.suspect = isSuspectMonochrome(preGrabbed);
			return r;
		}

		//——入口闸（与试点 grabWithAlign 同序：可达性→播放态→映射有效性）——
		REBUILD_PostRend* rend = getCVM->getPostRenderWidget();
		std::shared_ptr<mxr::REBUILD_PostRender> postRender = rend != nullptr
			? rend->getPostRender() : nullptr;
		const bool playing = postRender != nullptr
			&& postRender->playbackState() == mxr::PlaybackState::Playing;
		const bool fullApply = !mapping.frameOnly;   //全量应用（工况+帧+变量+分量）
		bool mappingValid = true;
		if (fullApply)
		{
			//工况有效性（绝不猜源——映射工况不在候选表=失配 E3-8，13 §5 R3-8；
			//X1 件2：工况表换 q 分组键，名源=当前视口名）
			QStringList cases;
			const auto q = MIOFile::findPostCorpusQuery(
				(rend != nullptr) ? rend->getPostDataName() : QString());
			if (q && q->valid())
				for (const auto& g : PostWindow::qCaseGroups(*q))
					cases << g.first;
			mappingValid = !mapping.caseName.isEmpty() && cases.contains(mapping.caseName);
		}
		QString failCode = classifySlotFailure(rend != nullptr, postRender != nullptr, playing,
			mappingValid, /*preGuardOk*/true, /*received*/true, /*aborted*/false,
			/*deadlineHit*/false, /*cacheMismatch*/false);
		if (!failCode.isEmpty())
		{
			r.reasonCode = failCode;
			r.reason = reasonText(failCode, slotKey);
			return r;
		}

		//C-1 硬约束②：订阅 connect 必须先于切换指令——同线程 direct connection 在切换
		//调用栈内同步发射（reloadCloudFromGUIData 链尾 seekFrame(fi,UserSeek,emit=true)
		//mPost3DResult.cpp:4858），先切后连必漏收（09 §0.3/试点同源）
		const QString viewName = rend->getViewportName();
		const int targetFrame = mapping.frameId;
		bool received = false;
		const QMetaObject::Connection readyConn = connect(postRender.get(),
			&mxr::REBUILD_PostRender::frameChanged, this,
			[&received, targetFrame](int frameId, mxr::FrameChangeSource source)
			{
				//C-1 硬约束①：frameId==目标帧 且 source==UserSeek 双过滤——动画步进/
				//他人切帧不提前放行等待，防抓到错帧（09 §0.3）
				if (frameId == targetFrame && source == mxr::FrameChangeSource::UserSeek)
					received = true;
			});

		//——步① 映射应用（13 §4.4 调用序；T3-2/A-2：早退守卫前置复刻，不落超时误报）——
		bool preGuardOk = true;
		if (fullApply)
		{
			//reloadCloudFromGUIData 五条早退守卫（mPost3DResult.cpp:1953-1977）中四条可在
			//调用前公开复刻（postRend 空/postName 空/modeldb 空/guidata 空）——任一命中=
			//链必早退（收口写回不会发生），直接分类 E3-8 跳槽留空（第五条"帧模型数据空"
			//无公开预检入口→由等待后缓存旁证失配分类兜底，不误报超时）
			mPostGUIData* gui = getCVM->getGUIDataByViewName(viewName);
			const QString postname = rend->getPostDataName();
			preGuardOk = gui != nullptr && !postname.isEmpty();   // X1 件2：db 在场项退役
			if (preGuardOk)
			{
				//调用序=变形面板生产链 mPostDeformation.cpp:710-721 同构（13 §4.4）：
				//候选列表就绪→四元组写 guidata 公共字段→public 回放入口全量重绘
				// X1 件2：四元组源换 q/帧表（工况=分组键；变量/分量=帧表该变量并集）
				{
					QStringList casesNow, varsNow, composNow;
					const auto q = MIOFile::findPostCorpusQuery(postname);
					if (q && q->valid())
						for (const auto& g : PostWindow::qCaseGroups(*q))
							casesNow << g.first;
					QVector<MIOFile::MxFrameEntryInfo> table;
					if (MIOFile::findPostFrameTable(postname, table))
						for (const auto& e : table)
							for (const auto& v : e.vars)
							{
								if (!varsNow.contains(v.varName))
									varsNow << v.varName;
								if (v.varName == mapping.var)
									for (const QString& c : v.compoNames)
										if (!composNow.contains(c))
											composNow << c;
							}
					gui->_cloudCases = casesNow;
					gui->_cloudVarNames = varsNow;
					gui->_cloudCompos = composNow;
				}
				if (!mapping.caseName.isEmpty())
					gui->_cloudCase = mapping.caseName;
				gui->_cloudFrame = targetFrame;
				gui->_cloudVarName = mapping.var;
				gui->_cloudCompo = mapping.compo;
				PostWindow::mPostInfoHub::getInstance()->cloudResultPanel()->reloadCloudFromGUIData(viewName);
				//链内（同步）：updateResultInfoGUI 回填五下拉→drawCloudMap→slot_showCloud→
				//seekFrame(fi,UserSeek,emit=true)→frameChanged(UserSeek)（上方 received 置位）
			}
		}
		else if (targetFrame > 0)
		{
			//仅帧维应用（SolidColor 伪变量槽/旧 int 映射）：与用户手动切帧完全同链——
			//MechCommon 全局信号 changedFrame→云图面板 slot_changedFrame（面板构造期连接，
			//mPost3DResult.cpp:631）→seekFrame(fi,UserSeek,emit=true)；零触碰面板文件
			//（调用先例 mPostAdvancedQuery.cpp:413/试点 grabWithAlign 同源）
			MechCommon::mMechGlobalSignals::getInstance()->changedFrame(targetFrame);
		}

		//——步② 就绪等待（direct 同步发射时 received 可能已置位；异步收敛/链路不可达走
		//等待循环——单槽 5s 预算封顶，中止通道可提前退出）——
		//LG-01 修法兑现：SolidColor 无帧 quad（网格图槽采纳建议形态，Config::load 放行）
		//=帧维缺省抓当前帧——无帧号判据可等（不切帧不等待），直接视为就绪（绝不因缺
		//帧号落入下方 !received 分类误报 Timeout）
		if (!fullApply && targetFrame <= 0)
			received = true;
		bool aborted = false;
		bool deadlineHit = false;
		if (!received && (fullApply || targetFrame > 0) && preGuardOk)
		{
			const QMetaObject::Connection loopConn = connect(postRender.get(),
				&mxr::REBUILD_PostRender::frameChanged, this,
				[this, &received, targetFrame](int frameId, mxr::FrameChangeSource source)
				{
					if (frameId == targetFrame && source == mxr::FrameChangeSource::UserSeek)
					{
						received = true;
						if (_batchLoop != nullptr)
							_batchLoop->quit();
					}
				});
			QEventLoop waitLoop;
			_batchLoop = &waitLoop;   //abortBatch→quit（视口关闭/对话框关闭中止通道）
			QTimer waitTimer;
			waitTimer.setSingleShot(true);
			connect(&waitTimer, &QTimer::timeout, &waitLoop, &QEventLoop::quit);
			const int remain = kSlotBudgetMs - int(budget.elapsed());
			waitTimer.start(qMax(100, remain));
			waitLoop.exec();
			_batchLoop = nullptr;
			disconnect(loopConn);
			deadlineHit = !received && budget.elapsed() >= kSlotBudgetMs;
		}
		disconnect(readyConn);
		if (_batchAborted)
			aborted = true;

		//——步②' 回显校验（T3-2/A-2 防自证修订：面板链侧独立判据，不依赖 guidata 收口）——
		//判据 a（重绘证明）=frameChanged(target,UserSeek) 已到（slot_showCloud 实际进入——
		//链尾 seekFrame 只在全量重绘链内发生）；判据 b（缓存旁证）=postDB 单槽结果缓存
		//getResultVarNameByFrameID==复合格式"变量名 分量名"（渲染链分发写面，独立于调用方
		//guidata 写入；mPost3DResult.cpp:4713 读数缓存门同款比对）。全量应用判据 b 必查
		//（received 仍可能对应异步收敛中的错误装载）；失配→宽限轮询（预算内）后仍失配=
		//分类 E3-8"映射应用失配"（不落超时误报）
		bool cacheMismatch = false;
		if (!aborted && preGuardOk && fullApply)
		{
			const QString expected = AutoAssembler::compositeResultName(mapping.var, mapping.compo);
			for (;;)
			{
				//BUG-305：中止即时打断旁证轮询——pollLoop 被 abortBatch quit 后必须直读
				//_batchAborted 归 Aborted 码并立即跳槽（不贴满 5s 预算、原因码不漂移为
				//MappingMismatch——分类正确性 FR-334；中止优先级最高 T3-2）
				if (_batchAborted)
				{
					aborted = true;
					break;
				}
				// G1 登记态读侧换源：q 就绪读 corpus 登记拼名（readCloudData 尾部
				// 与 db 双写同函数，轮询两侧同步），q 空回落 db（helper 内部判）
				// X1 件2：登记态读侧单侧化（db 侧退役，q 注册拼名直读）
				const auto qNow = MIOFile::findPostCorpusQuery(QString());
				const QString actual = (qNow && qNow->valid())
					? PostWindow::qRegisteredResultVarName(qNow.get(), targetFrame)
					: QString();
				if (actual == expected)
					break;   //两判据齐备（received 已为重绘证明）
				if (aborted || budget.elapsed() >= kSlotBudgetMs)
				{
					cacheMismatch = true;   //预算内未证同源=失配（E3-8，绝不抓存疑画面 R3-8）
					break;
				}
				QEventLoop pollLoop;
				_batchLoop = &pollLoop;
				QTimer::singleShot(kCachePollMs, &pollLoop, &QEventLoop::quit);
				pollLoop.exec();
				_batchLoop = nullptr;
			}
		}
		QString failCode2 = classifySlotFailure(/*viewportOk*/true, /*renderOk*/true,
			/*playing*/false, /*mappingValid*/true, preGuardOk, received, aborted,
			deadlineHit, cacheMismatch);
		if (!failCode2.isEmpty())
		{
			r.reasonCode = failCode2;
			r.reason = reasonText(failCode2, slotKey);
			return r;
		}

		//——步③ 就绪后上屏同步+抓取（09 §0.3/D3-4 定版序，试点同源）：update+processEvents
		//一轮→同步 grab()→200ms 防抖→复用抓取链（LogoFlipGuard RAII 十步序，按水印开关）——
		QWidget* subwin = getCVM->activatePostViewport();
		if (subwin == nullptr)
		{
			r.reasonCode = QStringLiteral("ViewportClosed");
			r.reason = reasonText(r.reasonCode, slotKey);
			return r;
		}
		subwin->update();
		QApplication::processEvents();
		subwin->grab();
		QEventLoop debounceLoop;
		QTimer::singleShot(kDebounceMs, &debounceLoop, &QEventLoop::quit);
		debounceLoop.exec();

		QString outPath;
		QString err;
		QString warn;
		if (!mStrengthReportCollector::saveViewportScreenshot(slotKey, hideDuringGrab,
			watermarkOff, outPath, err, &warn, _batchHint))
		{
			r.reasonCode = QStringLiteral("GrabFailed");
			r.reason = err.isEmpty() ? reasonText(r.reasonCode, slotKey) : err;
			return r;
		}
		//——步④ 错图检测（防假图最后闸）：落盘 PNG 回读非空+单色检测（可疑=标"可疑"继续
		//不阻断——O3-5 误报无害偏保守；不可读=失败留空，绝不发假图）——
		const QImage grabbed(outPath);
		if (grabbed.isNull())
		{
			r.reasonCode = QStringLiteral("ImageUnreadable");
			r.reason = reasonText(r.reasonCode, slotKey);
			return r;
		}
		r.ok = true;
		r.path = outPath;
		r.suspect = isSuspectMonochrome(grabbed);
		return r;
	}
}
