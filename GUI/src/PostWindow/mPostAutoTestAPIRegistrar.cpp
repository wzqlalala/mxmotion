#include "mPostCorpusUiHelpers.h"   // q 元数据共享件（db 折回已随库族退役删）
#include "mPostAutoTestAPIRegistrar.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPixmap>
#include <QSet>
#include <QThread>

#include <algorithm>
#include <limits>

#include "mAPIServer.h"
#include "mAPISchedulingServer.h"

#include "mPostInfoHub.h"
#include "mPost3DResult.h"
#include "mPostBrowserWindow.h"
#include "mPostMeasureTool.h"   // mPostMeasureTool（E2E C4 会话记录条数经 existingMeasureToolPanel）
//强度报告 E2E 注入面（API_Strength_*：对话框单例句柄+装载/配置/导出入口）
#include "mStrengthReportDlg.h"
// X1 步骤3 前置：Compones 定义迁往 mPostEnumType.h（死面头退役前先迁存续型，
// 本文件四分支读取出参值定义需要完整类型）
#include "mPostEnumType.h"
#include "mPanelHostProvider.h"
//视口上下文恢复 E2E（2026-11-26 计划单元6）
#include "IRibbonHost.h"              //页签只读查询（ribbonHostRef）
#include "mMechGlobalSignals.h"       //面板打开总线信号（与点按钮同链）
#include "DerivedCase/mPostDerivedCaseStore.h"  //C4 步序列定义条数
#include "PostBridge/PostSetStore.h"  //C4 集合五族条数
#include "mPostCoordinatePanel.h"     //hub 坐标系取值通道的完整类型

// 结果读取四分支协议与 _postDB 解析同 mPostQueryPanel 口径（readVarCompones/updateQueryPanel）
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mPhysicalFieldEnum.h"
#include "mPostDataManager.h"
#include "mIMxdbFile1.h"
#include "mMxdbThread.h"
//X1 后查询重建（q 即席读）：语料查询接口与组合键（位移族折算）
#include "mIMxdbFileNewChain.h"
#include "PostBridge/PostCorpusQuery.h"
#include "PostCurveStruct.h"
#include "mxr/view/REBUILD_PostRend.h"
#include <QTextStream>
using namespace PostData;



namespace
{
	//脚本进程内截图前的稳定等待：processEvents 循环（同 mUiShotController::sleepInLoop 思路），
	//避免 QThread::msleep 阻塞主线程导致布局/样式收敛信号丢失
	void settleInLoop(int ms)
	{
		const int step = 50;
		for (int done = 0; done < ms; done += step)
		{
			QCoreApplication::processEvents(QEventLoop::AllEvents, step);
			QThread::msleep(step);
		}
	}

}

namespace PostWindow
{
	mPostAutoTestAPIRegistrar* mPostAutoTestAPIRegistrar::getInstance()
	{
		static mPostAutoTestAPIRegistrar inst;
		return &inst;
	}

	mPostAutoTestAPIRegistrar::mPostAutoTestAPIRegistrar(QObject* parent)
		: QObject(parent)
	{
	}

	bool mPostAutoTestAPIRegistrar::ensureRegistered()
	{
		if (_registered)
			return true;
		auto* scheduler = getAPISchedulingServer;
		if (scheduler == nullptr)
			return false;

		scheduler->registerAPI("API_Result_OpenFiles", this,
			&mPostAutoTestAPIRegistrar::onResultOpenFiles,
			QString::fromUtf8("打开结果文件并建后处理树（自动化测试）"),
			QStringList{ "files" });
		scheduler->registerAPI("API_Result_ListVariables", this,
			&mPostAutoTestAPIRegistrar::onResultListVariables,
			QString::fromUtf8("列出当前后处理结果的工况/帧(时间或频率)/变量/分量/层清单（q 语料直读）"),
			QStringList{},
			QStringList{ "post", "out" });
		scheduler->registerAPI("API_Result_QueryValues", this,
			&mPostAutoTestAPIRegistrar::onResultQueryValues,
			QString::fromUtf8("批量取节点/单元数值并返回JSON（q 即席读；位移族走位移块）"),
			QStringList{ "variable" },
			QStringList{ "frame", "frames", "component", "layer", "complex",
				"nodes", "elements", "maxDump", "outputCsv", "post" });
		scheduler->registerAPI("API_Scene_Shot", this,
			&mPostAutoTestAPIRegistrar::onSceneShot,
			QString::fromUtf8("截当前参数面板/整窗PNG（自动化测试）"),
			QStringList{ "out" },
			QStringList{ "target", "settleMs" });
		//强度报告 E2E 三 API（tdr-export-audit E 线；纯注入入口，完成语义由
		//mAppInitializer 注册的 strengthLoadIdle/strengthExportIdle 承担）
		scheduler->registerAPI("API_Strength_OpenAndLoad", this,
			&mPostAutoTestAPIRegistrar::onStrengthOpenAndLoad,
			QString::fromUtf8("打开强度报告对话框并装载规则模板容器（自动化测试）"),
			QStringList{ "container" });
		scheduler->registerAPI("API_Strength_Config", this,
			&mPostAutoTestAPIRegistrar::onStrengthConfig,
			QString::fromUtf8("注入强度报告项目配置JSON（自动化测试）"),
			QStringList{ "json" });
		scheduler->registerAPI("API_Strength_Export", this,
			&mPostAutoTestAPIRegistrar::onStrengthExport,
			QString::fromUtf8("触发强度报告一键导出（自动化测试）"),
			QStringList{ "out" });
		//视口上下文恢复 E2E（2026-11-26 计划单元6）：单步进程内自走真实链并断言 C1–C9
		scheduler->registerAPI("API_ViewportContext_E2E", this,
			&mPostAutoTestAPIRegistrar::onViewportContextE2E,
			QString::fromUtf8("视口上下文恢复端到端检查（C1–C9，进程内自走真实链）"),
			QStringList{});

		_registered = true;
		return true;
	}

	bool mPostAutoTestAPIRegistrar::importSettled() const
	{
		return _importStartMs > 0 && _importFinishMs >= _importStartMs;
	}

	QVariant mPostAutoTestAPIRegistrar::onResultOpenFiles(
		const APIServer::APIParams& params, QString& error)
	{
		const QStringList files = APIServer::mAPISchedulingServer::getParamValue(
			params, "files", QStringList{});
		QStringList existing;
		for (const QString& f : files)
		{
			const QString t = f.trimmed();
			if (!t.isEmpty() && QFileInfo::exists(t))
				existing.append(t);
		}
		if (existing.isEmpty())
		{
			error = QString::fromUtf8("files 中没有存在的结果文件: %1").arg(files.join(QLatin1String(", ")));
			return false;
		}

		//先接线再触发导入（快速完成不漏信号）；多文件首个信号即置完成（v1 约定）
		if (auto cloud = mPostInfoHub::getInstance()->cloudResultPanel())
		{
			connect(cloud.get(), &mPost3DResultPanel::finishedReadPostFileSig,
				this, [this](const QString&) {
					_importFinishMs = QDateTime::currentMSecsSinceEpoch();
				}, Qt::UniqueConnection);
		}
		_importStartMs = QDateTime::currentMSecsSinceEpoch();
		_importFinishMs = 0;

		mPostBrowserWindow::getInstance()->openPostResultFiles(existing);

		QJsonObject ret;
		ret.insert("opened", QJsonArray::fromStringList(existing));
		ret.insert(QString::fromUtf8("note"), QString::fromUtf8("已触发导入；完成等待由 postImportIdle 条件承担"));
		return QString::fromUtf8(QJsonDocument(ret).toJson(QJsonDocument::Compact));
	}

	QVariant mPostAutoTestAPIRegistrar::onResultListVariables(
		const APIServer::APIParams& params, QString& error)
	{
		//X1 后重建（原 db 领取面坍缩残桩复活）：经 PostCorpusQuery 语料查询直读
		//（工况分组=qCaseGroups，帧元数据=frames().metadata——timeOrFreqType 0=时间/
		//1=频率，变量条目附 GUI 规则分量表含 Mag 伪分量）。消费方=Python 批量命令
		//listResultVariables 与 mx-autotest 脚本探查。
		const QString postName = APIServer::mAPISchedulingServer::getParamValue(
			params, "post", QStringList{ QString() }).first().trimmed();
		const QString outJson = APIServer::mAPISchedulingServer::getParamValue(
			params, "out", QStringList{ QString() }).first().trimmed();
		const auto q = MIOFile::findPostCorpusQuery(postName);
		if (!q || !q->valid())
		{
			error = QString::fromUtf8("当前无后处理结果数据（先 API_Result_OpenFiles 打开结果文件）");
			return QVariant();
		}

		QJsonArray casesArr;
		for (const auto& group : qCaseGroups(*q))
		{
			QJsonArray framesArr;
			for (int f : group.second)
			{
				QJsonObject frameObj;
				frameObj.insert("frame", f);
				frameObj.insert("name", qFrameDisplayName(*q, f));
				const postbridge::FrameMetadata* md = q->frames().metadata(f);
				if (md != nullptr)
				{
					frameObj.insert("case", QString::fromStdString(md->caseName));
					frameObj.insert("timeOrFreq", md->timeOrFreqValue);
					frameObj.insert("timeOrFreqType", md->timeOrFreqType);
					QJsonArray varsArr;
					for (const auto& v : md->variables)
					{
						QJsonObject varObj;
						varObj.insert("name", QString::fromStdString(v.name));
						varObj.insert("varType", v.varType);
						varObj.insert("components", QJsonArray::fromStringList(qCompoNamesOf(v)));
						QJsonArray layerArr;
						for (const QString& layer : qLayerNamesOf(v))
							layerArr.append(layer);
						varObj.insert("layers", layerArr);
						varsArr.append(varObj);
					}
					frameObj.insert("variables", varsArr);
				}
				framesArr.append(frameObj);
			}
			QJsonObject caseObj;
			caseObj.insert("name", group.first);
			caseObj.insert("frames", framesArr);
			casesArr.append(caseObj);
		}
		QJsonObject ret;
		ret.insert("cases", casesArr);
		//探查结果可选落盘（脚本模式消费：报告不含 API 返回载荷，out 指定时写
		//UTF-8 JSON 文件供外部读取；交互命令行不传 out 直接看返回）
		if (!outJson.isEmpty())
		{
			QFile outFile(outJson);
			if (outFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
			{
				outFile.write(QJsonDocument(ret).toJson(QJsonDocument::Indented));
				ret.insert("out", QDir::toNativeSeparators(outJson));
			}
			else
				ret.insert(QString::fromUtf8("note"),
					QString::fromUtf8("out 写出失败: %1").arg(outJson));
		}
		return QString::fromUtf8(QJsonDocument(ret).toJson(QJsonDocument::Compact));
	}

	QVariant mPostAutoTestAPIRegistrar::onResultQueryValues(
		const APIServer::APIParams& params, QString& error)
	{
		//X1 后重建（原 db 四分支读残桩复活）：值面经 q 即席读（valueAt，键域=节点
		//连续号/单元真实号），位移族例外走 node(真实号).displacement(f) 按分量槽
		//折算（与曲线提取共享件同口径）。多帧经 frames（全局帧号列表），单帧经
		//frame（缺省=首个含该变量的活跃帧）；节点经 nodes/单元经 elements（真实号）。
		const QString varstr = APIServer::mAPISchedulingServer::getParamValue(
			params, "variable", QStringList{ QString() }).first().trimmed();
		if (varstr.isEmpty())
		{
			error = QString::fromUtf8("缺少必需参数 variable");
			return false;
		}
		const QString postName = APIServer::mAPISchedulingServer::getParamValue(
			params, "post", QStringList{ QString() }).first().trimmed();
		const QString compostr = APIServer::mAPISchedulingServer::getParamValue(
			params, "component", QStringList{ QString() }).first().trimmed();
		const QString layerstr = APIServer::mAPISchedulingServer::getParamValue(
			params, "layer", QStringList{ QString() }).first().trimmed();
		const QString complexStr = APIServer::mAPISchedulingServer::getParamValue(
			params, "complex", QStringList{ QString() }).first().trimmed();
		const QStringList nodeParams = APIServer::mAPISchedulingServer::getParamValue(
			params, "nodes", QStringList{});
		const QStringList elemParams = APIServer::mAPISchedulingServer::getParamValue(
			params, "elements", QStringList{});
		const QStringList frameParams = APIServer::mAPISchedulingServer::getParamValue(
			params, "frames", QStringList{});
		const QString outputCsv = APIServer::mAPISchedulingServer::getParamValue(
			params, "outputCsv", QStringList{ QString() }).first().trimmed();
		bool maxDumpOk = false;
		const int maxDumpRequested = APIServer::mAPISchedulingServer::getParamValue(
			params, "maxDump", QStringList{ "50" }).first().toInt(&maxDumpOk);
		const int maxDump = qBound(0, maxDumpOk ? maxDumpRequested : 50, 100000);

		QList<int> nodeIds, elemIds;
		auto parseIds = [](const QStringList& texts, QList<int>& out) {
			for (const QString& t : texts)
			{
				bool ok = false;
				const int id = t.trimmed().toInt(&ok);
				if (ok && id > 0)
					out.append(id);
			}
		};
		parseIds(nodeParams, nodeIds);
		parseIds(elemParams, elemIds);
		const bool dumpMode = nodeIds.isEmpty() && elemIds.isEmpty();
		//dumpMode（nodes/elements 均缺省）=旧协议"金样本对比"摘要语义（mx-autotest
		//冒烟形态）：非位移族按 maxDump 倾 valueAt 行；位移族需逐节点位移块取值，
		//无 ids 无从倾倒，下方判族后再提示

		const auto q = MIOFile::findPostCorpusQuery(postName);
		if (!q || !q->valid())
		{
			error = QString::fromUtf8("当前无后处理结果数据（先 API_Result_OpenFiles 打开结果文件）");
			return false;
		}
		const postbridge::FrameVariableMetadata* entry0 = qFirstVariableEntry(*q, varstr);
		if (entry0 == nullptr)
		{
			error = QString::fromUtf8("变量 %1 不在当前结果中").arg(varstr);
			return false;
		}
		const int varType = entry0->varType;
		const bool dispFamily = isDisplacementFamily(varstr, entry0);
		if (dumpMode && dispFamily)
		{
			error = QString::fromUtf8("位移族查询须显式传 nodes（值在位移块，无 ids 无从摘要倾倒）");
			return false;
		}
		QList<int> queryIds = (varType == 0) ? nodeIds : elemIds;

		//目标帧解析（frames 多帧优先；缺省=首个含该变量的活跃帧）
		QList<int> targetFrames;
		if (!frameParams.isEmpty())
		{
			for (const QString& t : frameParams)
			{
				bool ok = false;
				const int f = t.trimmed().toInt(&ok);
				if (ok && f > 0)
					targetFrames.append(f);
			}
		}
		else
		{
			bool frameOk = false;
			const int single = APIServer::mAPISchedulingServer::getParamValue(
				params, "frame", QStringList{}).value(0).trimmed().toInt(&frameOk);
			if (frameOk && single > 0)
				targetFrames.append(single);
			else
			{
				for (int f : q->frames().ids())
				{
					if (qVariableEntry(*q, f, varstr) != nullptr)
					{
						targetFrames.append(f);
						break;
					}
				}
			}
		}
		if (targetFrames.isEmpty())
		{
			error = QString::fromUtf8("无有效目标帧（frames/frame 参数或变量不在任何帧）");
			return false;
		}

		//查询名分量缺省：位移族取分量表首个（Mag 伪分量规则后），其余按空=变量默认
		QString compoQuery = compostr;
		if (compoQuery.isEmpty() && dispFamily)
		{
			const QStringList compoNames = qCompoNamesOf(*entry0);
			if (!compoNames.isEmpty())
				compoQuery = compoNames.first();
		}
		MIOFile::CurveKey keyGen;
		const MIOFile::CurveKey dispKey = keyGen.generateCurveKeys(
			QStringList{ compoQuery }, QStringList{ layerstr.isEmpty() ? QString() : layerstr },
			QStringList{ complexStr.isEmpty() ? QString() : complexStr }).value(0, MIOFile::CurveKey());

		//逐帧取值（JSON 键=帧号；节点域值键=连续号换算，位移族经 Vec3 槽折算）
		QJsonObject framesObj;
		QList<QStringList> csvRows;
		csvRows.append(QStringList{ "frame", "objectType", "object", "value" });
		QString objectType = (varType == 0) ? QStringLiteral("node") : QStringLiteral("element");
		for (int f : targetFrames)
		{
			if (qVariableEntry(*q, f, varstr) == nullptr)
				continue;   //帧不含该变量：如实缺帧（不落 0）
			QJsonObject valuesObj;
			auto putValue = [&](int realId, double v) {
				if (static_cast<int>(valuesObj.size()) >= maxDump)
					return;
				valuesObj.insert(QString::number(realId), v);
				csvRows.append(QStringList{ QString::number(f), objectType,
					QString::number(realId), QString::number(v, 'g', 16) });
			};
			if (dispFamily && varType == 0)
			{
				for (int id : nodeIds)
				{
					const MxPostStruct::Vec3 d = q->node(id).displacement(f);
					double v = 0.0;
					if (!displacementCurveValue(*entry0, dispKey, d, v))
						continue;
					putValue(id, v);
				}
			}
			else
			{
				const auto rows = q->valueAt(f, varstr.toStdString(),
					compostr.toStdString(), layerstr.toStdString(),
					complexStr.toStdString()).rows();
				if (dumpMode)
				{
					//摘要倾倒：域键→真实号（节点域 rows 键=连续号），取前 maxDump 行
					for (const auto& kv : rows)
					{
						if (static_cast<int>(valuesObj.size()) >= maxDump)
							break;
						const int rid = (varType == 0) ? q->realIdOf(kv.first) : kv.first;
						if (rid < 0)
							continue;
						putValue(rid, static_cast<double>(kv.second));
					}
				}
				else
				{
					QHash<int, float> rowOf;
					for (const auto& kv : rows)
						rowOf.insert(kv.first, kv.second);
					for (int id : queryIds)
					{
						const int vkey = (varType == 0) ? q->node(id).continuousId() : id;
						if (vkey < 0 || !rowOf.contains(vkey))
							continue;
						putValue(id, static_cast<double>(rowOf.value(vkey)));
					}
				}
			}
			framesObj.insert(QString::number(f), valuesObj);
		}

		QString csvWritten;
		if (!outputCsv.isEmpty())
		{
			QFile file(outputCsv);
			if (file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
			{
				file.write("\xEF\xBB\xBF");
				QTextStream ts(&file);
				ts.setCodec("UTF-8");
				for (const QStringList& row : csvRows)
				{
					QStringList cells;
					for (const QString& cell : row)
						cells.append(QLatin1Char('"') + QString(cell).replace(QLatin1Char('"'), QLatin1Char('\'')) + QLatin1Char('"'));
					ts << cells.join(QLatin1Char(',')) << "\r\n";
				}
				csvWritten = outputCsv;
			}
		}

		QJsonObject ret;
		ret.insert("variable", varstr);
		ret.insert("objectType", objectType);
		ret.insert("frames", framesObj);
		if (!csvWritten.isEmpty())
			ret.insert("csv", QDir::toNativeSeparators(csvWritten));
		return QString::fromUtf8(QJsonDocument(ret).toJson(QJsonDocument::Compact));
	}

	QVariant mPostAutoTestAPIRegistrar::onSceneShot(
		const APIServer::APIParams& params, QString& error)
	{
		const QString out = APIServer::mAPISchedulingServer::getParamValue(
			params, "out", QStringList{}).value(0);
		if (out.trimmed().isEmpty())
		{
			error = QString::fromUtf8("缺少必需参数 out（PNG 输出路径）");
			return false;
		}
		const QString target = APIServer::mAPISchedulingServer::getParamValue(
			params, "target", QStringList{ "panel" }).first().toLower();
		bool settleOk = false;
		const int settleMs = APIServer::mAPISchedulingServer::getParamValue(
			params, "settleMs", QStringList{ "400" }).first().toInt(&settleOk) ? 400 : 400;

		QWidget* panel = MechCommon::panelHostRef() ? MechCommon::panelHostRef()->mainWidget() : nullptr;
		if (panel == nullptr)
		{
			error = QString::fromUtf8("未取得面板部件（宿主未注册或面板未挂载）");
			return false;
		}
		settleInLoop(settleMs);

		QWidget* subject = panel;
		if (target == QLatin1String("window"))
			subject = panel->window();   //Info dock 主部件的顶层即主窗口（含 3D 视口）
		else if (target != QLatin1String("panel"))
		{
			error = QString::fromUtf8("target 只支持 panel/window，收到: %1").arg(target);
			return false;
		}

		const QPixmap pix = subject->grab();
		if (!pix.save(out))
		{
			error = QString::fromUtf8("截图保存失败: %1").arg(out);
			return false;
		}
		QJsonObject ret;
		ret.insert("out", QDir::toNativeSeparators(out));
		ret.insert("target", target);
		ret.insert("width", pix.width());
		ret.insert("height", pix.height());
		return QString::fromUtf8(QJsonDocument(ret).toJson(QJsonDocument::Compact));
	}

	//——强度报告 E2E 三 API（tdr-export-audit E 线；mStrengthReportDlg 既有链复用）——

	QVariant mPostAutoTestAPIRegistrar::onStrengthOpenAndLoad(
		const APIServer::APIParams& params, QString& error)
	{
		const QString container = APIServer::mAPISchedulingServer::getParamValue(
			params, "container", QStringList{}).value(0).trimmed();
		if (container.isEmpty() || !QFileInfo::exists(container))
		{
			error = QString::fromUtf8("缺少必需参数 container 或容器不存在: %1").arg(container);
			return false;
		}
		//showInstance 既有链（单例弹出/非模态/置前）+装载=slot_revalidate 真实链
		//（校验数据集构建→probe 子进程→slot_onProbeFinished 状态机），完成等待由
		//strengthLoadIdle 条件承担（mAppInitializer 挂探针）
		StrengthReport::mStrengthReportDlg::showInstance();
		auto* dlg = StrengthReport::mStrengthReportDlg::activeInstance();
		if (dlg == nullptr)
		{
			error = QString::fromUtf8("强度报告对话框未创建");
			return false;
		}
		dlg->automationLoadContainer(container);
		QJsonObject ret;
		ret.insert("container", QDir::toNativeSeparators(container));
		ret.insert(QString::fromUtf8("note"), QString::fromUtf8(
			"已触发装载；完成等待由 strengthLoadIdle 条件承担"));
		return QString::fromUtf8(QJsonDocument(ret).toJson(QJsonDocument::Compact));
	}

	QVariant mPostAutoTestAPIRegistrar::onStrengthConfig(
		const APIServer::APIParams& params, QString& error)
	{
		const QString json = APIServer::mAPISchedulingServer::getParamValue(
			params, "json", QStringList{}).join(QString());
		if (json.trimmed().isEmpty())
		{
			error = QString::fromUtf8("缺少必需参数 json（配置 JSON 文本）");
			return false;
		}
		QJsonParseError parseErr;
		const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8(), &parseErr);
		if (!doc.isObject())
		{
			error = QString::fromUtf8("json 不是 JSON 对象（%1）").arg(parseErr.errorString());
			return false;
		}
		auto* dlg = StrengthReport::mStrengthReportDlg::activeInstance();
		if (dlg == nullptr)
		{
			error = QString::fromUtf8("强度报告对话框未打开（须先调 API_Strength_OpenAndLoad）");
			return false;
		}
		QString cfgErr;
		if (!dlg->applyAutomationConfig(doc.object(), cfgErr))
		{
			error = QString::fromUtf8("配置注入条目错误: %1").arg(cfgErr);
			return false;
		}
		QJsonObject ret;
		ret.insert(QString::fromUtf8("note"), QString::fromUtf8("配置已注入并回显（会话态，不落盘）"));
		return QString::fromUtf8(QJsonDocument(ret).toJson(QJsonDocument::Compact));
	}

	QVariant mPostAutoTestAPIRegistrar::onStrengthExport(
		const APIServer::APIParams& params, QString& error)
	{
		const QString out = APIServer::mAPISchedulingServer::getParamValue(
			params, "out", QStringList{}).value(0).trimmed();
		if (out.isEmpty())
		{
			error = QString::fromUtf8("缺少必需参数 out（输出 docx 路径）");
			return false;
		}
		auto* dlg = StrengthReport::mStrengthReportDlg::activeInstance();
		if (dlg == nullptr)
		{
			error = QString::fromUtf8("强度报告对话框未打开（须先调 API_Strength_OpenAndLoad）");
			return false;
		}
		QString startErr;
		if (!dlg->automationStartOneClickExport(out, startErr))
		{
			error = startErr;
			return false;
		}
		QJsonObject ret;
		ret.insert("out", QDir::toNativeSeparators(out));
		ret.insert(QString::fromUtf8("note"), QString::fromUtf8(
			"一键导出已发起；完成等待由 strengthExportIdle 条件承担（成败终态均收口）"));
		return QString::fromUtf8(QJsonDocument(ret).toJson(QJsonDocument::Compact));
	}

	//——视口上下文恢复 E2E（2026-11-26 计划单元6；C1–C9 进程内自走真实链）——

	namespace
	{
		//单项检查结果（name/detail 面向脚本报告与失败定位）
		struct ViewportE2ECheck
		{
			QString name;
			bool pass = false;
			QString detail;
		};
	}

	QVariant mPostAutoTestAPIRegistrar::onViewportContextE2E(
		const APIServer::APIParams& params, QString& error)
	{
		//out 可选：逐项检查 JSON 落盘路径（GUI 子系统进程的 qWarning 不进 stderr，
		//失败定位以这份文件为准；样例脚本固定传）
		const QString checkOut = APIServer::mAPISchedulingServer::getParamValue(
			params, "out", QStringList{}).value(0).trimmed();
		QList<ViewportE2ECheck> checks;
		auto addCheck = [&checks](const QString& name, bool pass, const QString& detail) {
			checks.append({ name, pass, detail });
		};
		auto* bus = MechCommon::mMechGlobalSignals::getInstance();
		MechMainWindow::IRibbonHost* ribbon = MechMainWindow::ribbonHostRef();
		mPostInfoHub* hub = mPostInfoHub::getInstance();

		//—— 前置（R3）：当前视口=后处理3D（A，来自 API_Result_OpenFiles）；会话里有
		//    前处理3D视口（B）。任一不满足显式报错，不静默跳过
		auto* privA = VMManager->getCurrentViewportPrivate();
		if (privA == nullptr || privA->getViewportType() != ViewportPost3D)
		{
			error = QString::fromUtf8(
				"E2E 前置不满足：当前视口不是后处理3D视口（脚本应先经 API_Result_OpenFiles 打开结果文件）");
			return false;
		}
		const int aID = privA->getViewportID();
		int bID = -1;
		const QList<int> allIds = VMManager->allViewportIDs();
		for (int id : allIds)
		{
			auto* p = VMManager->getViewportPrivateByID(id);
			if (p && p->getViewportType() == Viewport3D) { bID = id; break; }
		}
		if (bID < 0)
		{
			error = QString::fromUtf8("E2E 前置不满足：会话里没有前处理3D视口（B）");
			return false;
		}
		const QString aName = privA->getViewportName();

		//C9 包络计数器（生命周期挂栈上上下文对象，函数返回即断开）
		QObject c9Ctx;
		int aboutCount = 0;
		int activatedCount = 0;
		QObject::connect(bus, &MechCommon::mMechGlobalSignals::viewportUserSwitchAboutToActivate,
			&c9Ctx, [&aboutCount](int) { ++aboutCount; });
		QObject::connect(bus, &MechCommon::mMechGlobalSignals::viewportUserSwitchActivated,
			&c9Ctx, [&activatedCount](int) { ++activatedCount; });

		//视口切换一律走统一入口（fromViewPage 区分点击/视图页双击两条被测路径）
		auto switchTo = [&](int id, bool byViewPage) {
			VMManager->activateViewportByUser(id, byViewPage);
			settleInLoop(250);
		};
		//页签切换走 Ribbon 宿主接口（与点击页签同一 switchMenuBarWindow 语义）
		auto setTab = [&](const QString& name) {
			if (ribbon) ribbon->switchToPage(name);
			settleInLoop(200);
		};
		auto currentTab = [&ribbon]() {
			return ribbon ? ribbon->currentTabText() : QString();
		};
		//C4 集合五族总数（PostSetStore 按当前会话发放，面板同源）
		auto totalSetCount = []() -> int {
			const auto store = MIOFile::findPostSetStore(QString());
			if (!store) return 0;
			return (int)(store->partSets().size() + store->nodeSets().size()
				+ store->elementSets().size() + store->faceSets().size()
				+ store->edgeSets().size());
		};

		switchTo(aID, false);   //复位到 A

		//C1（D5）：A 停在"结果" → 点击切到 B（前处理，无包络）→ 切回 A：页签="结果"
		setTab(QString::fromUtf8("结果"));
		switchTo(bID, false);
		switchTo(aID, false);
		{
			const QString tab = currentTab();
			addCheck(QString::fromUtf8("C1_A结果页签按视口恢复"),
				tab == QString::fromUtf8("结果"),
				QString::fromUtf8("A=%1 当前页签=%2").arg(aName, tab));
		}

		//C2（D5）：A 停在临时页"云图" → 切走（临时页被模式重建移除）→ 切回：重插并激活
		setTab(QString::fromUtf8("云图"));
		switchTo(bID, false);
		switchTo(aID, false);
		{
			const QString tab = currentTab();
			addCheck(QString::fromUtf8("C2_临时页云图重插并激活"),
				tab == QString::fromUtf8("云图"),
				QString::fromUtf8("当前页签=%1").arg(tab));
		}

		//C7（D3）：把页签切到"主页"后对 A 再点一次（同视口）：页签仍是"主页"
		setTab(QString::fromUtf8("主页"));
		switchTo(aID, false);
		{
			const QString tab = currentTab();
			addCheck(QString::fromUtf8("C7_同视口点击不拽页签"),
				tab == QString::fromUtf8("主页"),
				QString::fromUtf8("当前页签=%1").arg(tab));
		}

		//C3（D6/D9）：逐个面板 打开（总线信号=点按钮同链）→ 切走 → 切回：挂载键=它
		const QList<QPair<QString, std::function<void()>>> panelOpens = {
			{ "cloud",          [&bus] { emit bus->click3DResultSig(); } },
			{ "vectorplot",     [&bus] { emit bus->clickPostVectorPlotSig(); } },
			{ "deformation",    [&bus] { emit bus->clickDeformationSig(); } },
			{ "isosurface",     [&bus] { emit bus->clickIsosurfacePanelSig(); } },
			{ "parray",         [&bus] { emit bus->clickPostParrayMimageSig(); } },
			{ "explode",        [&bus] { emit bus->clickPostExplodeSig(); } },
			{ "sectioncut",     [&bus] { emit bus->clickPostSectionCutSig(); } },
			{ "sectionforce",   [&bus] { emit bus->clickPostSectionForceSig(); } },
			{ "measure",        [&bus] { emit bus->clickPostMeasureToolSig(); } },
			{ "tag",            [&bus] { emit bus->clickPostTagSig(); } },
			{ "query",          [&bus] { emit bus->clickPostQuerySig(); } },
			{ "advancedquery",  [&bus] { emit bus->clickAdvancedQuerySig(); } },
			{ "curveextract",   [&bus] { emit bus->clickPostCurveExtractSig(); } },
			{ "export",         [&bus] { emit bus->clickPostExportWordSig(); } },
			{ "stepsequence",   [&bus] { emit bus->clickPostStepSequenceSig(); } },
			{ "envelope",       [&bus] { emit bus->clickPostEnvelopeSig(); } },
			{ "linear",         [&bus] { emit bus->clickLinearSuperpositionSig(); } },
			{ "scalar",         [&bus] { emit bus->clickScalarOperationSig(); } },
			{ "streamline",     [&bus] { emit bus->clickStreamLineSig(); } },
			{ "set",            [&bus] { emit bus->clickPostSetSig(); } },
			{ "coordinate",     [&bus] { emit bus->clickPostCoordinateCreateSig(0); } },
		};
		for (const auto& open : panelOpens)
		{
			switchTo(aID, false);       //确保在 A
			open.second();
			settleInLoop(300);
			if (open.first == QLatin1String("streamline")
				&& hub->currentMountedPanelKey() != QLatin1String("streamline"))
			{
				//流线图的菜单创建链有前置（slot_createStreamLine 要求源云图已有流线，
				//无流线样例提示"不支持"且不开面板）——改走树编辑入口 editStreamLine
				//（用户路径之二：树双击已有流线节点），验的是同一条恢复链
				hub->editStreamLine(aName);
				settleInLoop(300);
			}
			switchTo(bID, false);       //点击切到 B（前处理）
			switchTo(aID, false);       //点击切回 A：包络结束按记忆编辑态重开
			const QString mounted = hub ? hub->currentMountedPanelKey() : QString();
			addCheck(QString::fromUtf8("C3_%1_按视口重开").arg(open.first),
				mounted == open.first,
				QString::fromUtf8("挂载键=%1").arg(mounted));
		}

		//C4（D8）：步序列/坐标系/集合/测量——切走切回后对象条数不变
		const int storeKey = (getCVM && getCVM->getModelData())
			? getCVM->getModelData()->getModelDataID() : -1;
		{
			switchTo(aID, false);
			emit bus->clickPostStepSequenceSig();
			settleInLoop(300);
			const int before = (int)mPostDerivedCaseStore::instance().definitions(storeKey).size();
			switchTo(bID, false);
			switchTo(aID, false);
			const int after = (int)mPostDerivedCaseStore::instance().definitions(storeKey).size();
			addCheck(QString::fromUtf8("C4_步序列_定义条数不变"), before == after,
				QString::fromUtf8("前=%1 后=%2").arg(before).arg(after));
		}
		{
			switchTo(aID, false);
			emit bus->clickPostCoordinateCreateSig(0);
			settleInLoop(300);
			const int before = hub ? hub->coordinateTreeRecords().size() : -1;
			switchTo(bID, false);
			switchTo(aID, false);
			const int after = hub ? hub->coordinateTreeRecords().size() : -1;
			addCheck(QString::fromUtf8("C4_坐标系_记录条数不变"),
				before >= 0 && before == after,
				QString::fromUtf8("前=%1 后=%2").arg(before).arg(after));
		}
		{
			switchTo(aID, false);
			emit bus->clickPostSetSig();
			settleInLoop(300);
			const int before = totalSetCount();
			switchTo(bID, false);
			switchTo(aID, false);
			const int after = totalSetCount();
			addCheck(QString::fromUtf8("C4_集合_集合条数不变"), before == after,
				QString::fromUtf8("前=%1 后=%2").arg(before).arg(after));
		}
		{
			switchTo(aID, false);
			emit bus->clickPostMeasureToolSig();
			settleInLoop(300);
			const auto* measurePanel = hub ? hub->existingMeasureToolPanel() : nullptr;
			const int before = measurePanel ? measurePanel->sessionRecordCount() : -1;
			switchTo(bID, false);
			switchTo(aID, false);
			const auto* measurePanel2 = hub ? hub->existingMeasureToolPanel() : nullptr;
			const int after = measurePanel2 ? measurePanel2->sessionRecordCount() : -1;
			addCheck(QString::fromUtf8("C4_测量_记录条数不变"),
				before >= 0 && before == after,
				QString::fromUtf8("前=%1 后=%2").arg(before).arg(after));
		}

		//C5（D10）：自定义截屏（工具类不恢复）：切走切回后面板回落激活链结果（云图）
		switchTo(aID, false);
		emit bus->clickCustomScreenshotSig();
		settleInLoop(300);
		switchTo(bID, false);
		switchTo(aID, false);
		{
			const QString mounted = hub ? hub->currentMountedPanelKey() : QString();
			addCheck(QString::fromUtf8("C5_自定义截屏回落云图"),
				mounted == QString::fromUtf8("cloud"),
				QString::fromUtf8("挂载键=%1").arg(mounted));
		}

		//C6（D4）：activateViewportByID 程序化切走切回：面板是激活链的结果，不恢复
		switchTo(aID, false);
		emit bus->clickPostSectionCutSig();
		settleInLoop(300);
		VMManager->activateViewportByID(bID);
		settleInLoop(250);
		VMManager->activateViewportByID(aID);
		settleInLoop(250);
		{
			const QString mounted = hub ? hub->currentMountedPanelKey() : QString();
			addCheck(QString::fromUtf8("C6_程序化切换不恢复面板"),
				mounted == QString::fromUtf8("cloud"),
				QString::fromUtf8("挂载键=%1").arg(mounted));
		}

		//C8（绑定正确性）：截面剖切在 A 打开 → 切走切回 → 面板会话复用（同实例）且
		//绑定跟随当前视口。注：脚本前置只保证一个后处理视口（B 为前处理），计划原文
		//"A、B 先后打开截面剖切"的双后处理形态在单结果会话下不可构造，此处以
		//"同实例复用+挂载键正确"作绑定正确性的可达断言（双后处理场景留真机走查）
		switchTo(aID, false);
		emit bus->clickPostSectionCutSig();
		settleInLoop(300);
		const QWidget* beforeWidget = MechCommon::panelHostRef()
			? MechCommon::panelHostRef()->mainWidget() : nullptr;
		switchTo(bID, false);
		switchTo(aID, false);
		emit bus->clickPostSectionCutSig();
		settleInLoop(300);
		{
			const QWidget* afterWidget = MechCommon::panelHostRef()
				? MechCommon::panelHostRef()->mainWidget() : nullptr;
			const QString mounted = hub ? hub->currentMountedPanelKey() : QString();
			addCheck(QString::fromUtf8("C8_截面剖切会话复用且绑定A"),
				mounted == QString::fromUtf8("sectioncut")
				&& beforeWidget != nullptr && beforeWidget == afterWidget,
				QString::fromUtf8("挂载键=%1 同实例=%2")
				.arg(mounted).arg(beforeWidget == afterWidget ? "是" : "否"));
		}

		//C9（D11）：包络计数——点击切前处理视口为零对；视图页方式恰好一对
		switchTo(aID, false);
		aboutCount = 0;
		activatedCount = 0;
		switchTo(bID, false);
		addCheck(QString::fromUtf8("C9_点击切前处理视口包络为零"),
			aboutCount == 0 && activatedCount == 0,
			QString::fromUtf8("AboutTo=%1 Activated=%2").arg(aboutCount).arg(activatedCount));
		switchTo(aID, false);   //复位回 A（本轮计入下轮前清零）
		aboutCount = 0;
		activatedCount = 0;
		switchTo(bID, true);
		addCheck(QString::fromUtf8("C9_视图页切前处理视口恰好一对"),
			aboutCount == 1 && activatedCount == 1,
			QString::fromUtf8("AboutTo=%1 Activated=%2").arg(aboutCount).arg(activatedCount));
		switchTo(aID, false);   //收尾复位到 A

		//——汇总——
		int failed = 0;
		QJsonArray checkArr;
		for (const ViewportE2ECheck& c : checks)
		{
			if (!c.pass) ++failed;
			QJsonObject o;
			o.insert("name", c.name);
			o.insert("pass", c.pass);
			o.insert("detail", c.detail);
			checkArr.append(o);
		}
		QJsonObject result;
		result.insert("pass", failed == 0);
		result.insert("total", checks.size());
		result.insert("failed", failed);
		result.insert("checks", checkArr);
		//逐项明细落盘（out 参数给出路径时）：报告只存概要，这是失败定位的唯一明细
		if (!checkOut.isEmpty())
		{
			QFile f(checkOut);
			if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
			{
				f.write(QJsonDocument(result).toJson(QJsonDocument::Indented));
			}
		}
		if (failed > 0)
		{
			error = QString::fromUtf8("视口上下文 E2E 未全过：%1/%2 项失败")
				.arg(failed).arg(checks.size());
		}
		return QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Compact));
	}
}
