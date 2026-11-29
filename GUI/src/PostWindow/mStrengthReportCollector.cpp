#include "mStrengthReportCollector.h"
#include "mIMxdbFileNewChain.h"   // findPostCorpusQuery（X1 件2）
#include "mPostCorpusUiHelpers.h"        // qCaseGroups（X1 件2）
#include "PostBridge/PostCorpusQuery.h"  // q 完整类型（valid/parts/nodeCount）
#include "mStrengthReportConfig.h"
#include "mStrengthReportAutoPreview.h"   //三期批次 B：AssemblyResult 装配合并口（前向声明实体）

#include <QApplication>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QScreen>
#include <QSet>
#include <QTimer>

#include <algorithm>
#include <limits>

#include "mViewportModelManager.h"   //getCVM/VMManager 宏（PreData，只读调用）
#include "mViewportModel.h"
#include "mPostGUIData.h"            //getGUIDataByPostRender→_cloudFrame 当前帧号
#include "mModelData.h"              //ModelData::mModelData::getManager/getAllNames
#include "mPostDataManager.h"        //Physical_Post 管理器头（db 取数链已随 X1 库族退役；现无直接调用，防传递依赖缺口暂留）
#include "mxr/view/REBUILD_PostRend.h"   //REBUILD_PostRend：getPostRenderWidget/getPostDataName
#include "mxr/view/CCSMRendWidget.h"     //【前处理视口截图支持】getPreRenderWidget 完整类型
#include "PreViewportWidget.h"           //【前处理视口截图支持】getPreViewportWidget 完整类型
#include "mPhysicalFieldEnum.h"      //MxFunctions::Physical_Post/Physical_Material
using namespace PostData;


using namespace MechPreData;
using namespace MxFunctions;

namespace StrengthReport
{
	namespace
	{

		//首期 software_name 默认常量（D-24① 单键单值；页签①可录入覆盖并随项目配置记忆）。
		//产品名采集通道首期未定义，取批次 1 样例数据集同值保持引擎链路一致
		const QString& defaultSoftwareName()
		{
			static const QString name = QStringLiteral("迈曦CAE");
			return name;
		}

		//【改版模板适配批 2026-11-19】前处理软件名称内置默认常量（改版模板
		//"（前后处理软件名称）"锚点契约：默认 MxSim、GUI 可改——GUI 未填时
		//发射侧兜底；槽级缺项策略=keep_blank，常量兜底保证 GUI 链路恒有值）
		const QString& defaultPrepostSoftwareName()
		{
			static const QString name = QStringLiteral("MxSim");
			return name;
		}

		//D3-1（C-4 裁定）：v06+ 无材料部件产生的默认材料占位名——不过滤逐字进清单
		const QString& defaultMaterialName()
		{
			static const QString name = QStringLiteral("default");
			return name;
		}

		//缺项策略覆盖键枚举（FR-211；与 tdrrules.MISSING_POLICY_ENUM/页签④三选一同集）
		bool isMissingPolicyEnumValue(const QString& policy)
		{
			static const QStringList enumValues
			{ QStringLiteral("dash_and_warn"), QStringLiteral("keep_highlight"),
			  QStringLiteral("block_export") };
			return enumValues.contains(policy);
		}

		//数据集键值取数（undefined→显式 null）：QJsonObject::insert 对 Undefined 值按
		//删除键处理，配置值对象缺失键必须归一为显式 null 才能保住"键位在、值 null"
		//的契约形状（02 §4.2/09 §4.1——null 才走缺项策略，键缺失同效但形状漂移）
		QJsonValue jsonValueOrNull(const QJsonObject& obj, const QString& key)
		{
			const QJsonValue v = obj.value(key);
			return v.isUndefined() ? QJsonValue(QJsonValue::Null) : v;
		}

		//——二期批次 C（C-5，09 §0.2/R2-5）：logo 翻转 RAII 栈守卫——
		//构造=按水印开关期望态强制复位（E2.5：防上次异常残留；带水印档=复位可见、
		//无水印档=临时隐藏）；析构=恢复可见+请求重绘（异步，不阻塞返回）。
		//栈对象生命周期覆盖抓空/落盘失败/异常全部早退路径（一期 :282-285 isNull
		//早退即漏恢复点；C++ 无 finally）。仅调用 mBaseRend::setLogoVisible 既有
		//透传接口（mBaseRend.h:188，渲染库零修改）；rend 为空=守卫不激活（调用方告警）。
		//【前处理视口截图支持 2026-11-19】门面类型放宽 REBUILD_PostRend*→mBaseRend*：
		//前处理渲染控件 CCSMRendWidget 同继承 mBaseRend（setLogoVisible 同一基类接口），
		//logo 翻转链前处理来源零改动复用
		class LogoFlipGuard
		{
		public:
			LogoFlipGuard(bool hideDuringCapture, mxr::mBaseRend* rend, QWidget* repaintTarget)
				: _rend(rend), _target(repaintTarget)
			{
				if (_rend == nullptr)
					return;   //门面不可达：按带水印抓（调用方经 warn 告警，开关失效）
				//进入抓取前强制复位为当前开关期望态（E2.5）
				_rend->setLogoVisible(!hideDuringCapture);
			}
			~LogoFlipGuard()
			{
				if (_rend == nullptr)
					return;
				_rend->setLogoVisible(true);   //无水印仅限抓取瞬间——恢复产品水印交付观感
				if (_target != nullptr)
					_target->update();   //恢复像素（异步，不阻塞返回——09 步10）
			}
			LogoFlipGuard(const LogoFlipGuard&) = delete;
			LogoFlipGuard& operator=(const LogoFlipGuard&) = delete;

		private:
			mxr::mBaseRend* _rend = nullptr;
			QWidget* _target = nullptr;
		};

		//【补丁 2026-11-20：前处理抓图空白（只有坐标轴无模型，用户实测 2026-11-19）
		//像素多样性粗检】画面近单色判定：把帧缩采样到中心 40×40 并按 3bit/通道
		//量化数颜色——空场景（背景渐变+坐标轴细线）量化色约个位数到十几档，带
		//模型/载荷云图的帧显著更多。仅作 pre 链"场景就绪"粗检（重试退出判据+
		//超时告警），不作硬闸（合法空场景照常落盘，如实披露不臆断）。
		bool frameLooksContentRich(const QPixmap& pm)
		{
			if (pm.isNull() || pm.width() <= 0 || pm.height() <= 0)
				return false;
			QImage img = pm.toImage();
			const int cw = qBound(8, img.width() / 2, img.width());
			const int ch = qBound(8, img.height() / 2, img.height());
			const int cx0 = (img.width() - cw) / 2;
			const int cy0 = (img.height() - ch) / 2;
			img = img.copy(cx0, cy0, cw, ch)
				.scaled(40, 40, Qt::IgnoreAspectRatio, Qt::FastTransformation)
				.convertToFormat(QImage::Format_RGB32);
			QSet<QRgb> colors;
			for (int y = 0; y < img.height(); ++y)
			{
				const QRgb* line = reinterpret_cast<const QRgb*>(img.constScanLine(y));
				for (int x = 0; x < img.width(); ++x)
					colors.insert(line[x] & 0x00E0E0E0);   //3bit/通道量化抗渐变噪
			}
			return colors.size() >= 24;
		}
	}

	QString mStrengthReportCollector::currentProjectId()
	{
		//项目标识=模型级（D-12/V-05）：当前后处理数据名（postRend→getPostDataName）。
		//做文件名净化（Windows 非法字符替换 '_'），空视口返回空串由调用方兜底
	REBUILD_PostRend* postRend = getCVM->getPostRenderWidget();
	if (postRend == nullptr)
		return QString();
	const QString name = postRend->getPostDataName();
	if (name.isEmpty())
		return QString();
	//CB-13：净化规则与 Config::configFilePath 共用 sanitizeProjectId 唯一实现——
	//配置目录与截图目录两处项目标识形态必须一致（非法字符替换 '_'、结尾点剥离、段内点保留）
	return mStrengthReportProjectConfig::sanitizeProjectId(name);
}

	QJsonObject mStrengthReportCollector::collectModelStats(const QString& softwareName, QString& err)
	{
		err.clear();
		QJsonObject stats;
		stats.insert(QStringLiteral("software_name"),
			softwareName.isEmpty() ? defaultSoftwareName() : softwareName);
		// X1 件2：模型统计读数源（db _nodedata/getElementAmount）随库族退役——
		// q 侧 nodeCount 有口、单元计数可 parts 枚举，统计口径换 q。
		REBUILD_PostRend* postRend = getCVM->getPostRenderWidget();
		const auto q = MIOFile::findPostCorpusQuery(QString());
		if (postRend == nullptr || q == nullptr || !q->valid())
		{
			stats.insert(QStringLiteral("node_count"), QJsonValue());
			stats.insert(QStringLiteral("element_count"), QJsonValue());
			err = QStringLiteral("模型统计不可用（无激活后处理视口或后处理数据）");
			return stats;
		}
		int elementCount = 0;
		for (int partId : q->parts(1))
			elementCount += static_cast<int>(q->part(1, partId).elementIds().size());
		stats.insert(QStringLiteral("node_count"), q->nodeCount());
		stats.insert(QStringLiteral("element_count"), elementCount);
		return stats;
	}

	QStringList mStrengthReportCollector::collectCaseNames()
	{
		// X1 件2：工况名表换 q 工况分组键（与集合面板同口径；q 空按空表）
		QStringList names;
		const auto q = MIOFile::findPostCorpusQuery(QString());
		if (q && q->valid())
			for (const auto& g : PostWindow::qCaseGroups(*q))
				names << g.first;
		return names;
	}

	QStringList mStrengthReportCollector::collectDerivedCaseNames()
	{
		//【docx-report-5fixes FR-E1】派生工况名表（声明见 Collector.h 注）：
		//q 口径与 collectCaseNames 完全同源（同 q 实例——T2 结论：向导清单内部
		//自动段/派生段严格一致）；derivedCaseNames 仅枚举已物化派生帧的工况
		QStringList names;
		const auto q = MIOFile::findPostCorpusQuery(QString());
		if (q && q->valid())
		{
			for (const std::string& n : q->derivedCaseNames())
				names << QString::fromStdString(n);
		}
		return names;
	}

		QJsonObject mStrengthReportCollector::collectCaseLoads()
	{
		//T-09 实测列集键位（表7：工况/端面载荷[gridSpan=2]/外压(MPa)/温度）。
		//首期通道未核实→全 null（03 §4.5：通道缺失键=null，E1 标缺，不静默填错）
		QJsonObject loads;
		loads.insert(QStringLiteral("position"), QJsonValue());
		loads.insert(QStringLiteral("end_load"), QJsonValue());
		loads.insert(QStringLiteral("pressure"), QJsonValue());
		loads.insert(QStringLiteral("temperature"), QJsonValue());
		return loads;
	}

	mStrengthReportCollector::MaterialList mStrengthReportCollector::collectMaterialNames(
		QString& err)
	{
		err.clear();
		MaterialList list;
		//①主通道（FR-201）：db 材料→零件映射随库族退役删（材料名族 q 冻结面
		// known-gap 深化，X2 手测）；走②模型侧兜底。
		//②兜底通道：模型侧统一入口（mModelData.cpp:154-163→getAllMatNames）——仅建模
		//模型在役时有值（纯后处理态不可达=登记语义降级，09 §0.1）；有序清单保持返回序
		if (ModelData::mModelData* modelData = getCVM->getModelData())
		{
			const QStringList names = modelData->getAllNames(Physical_Material);
			for (const QString& name : names)
			{
				if (!name.isEmpty() && !list.names.contains(name))
					list.names.append(name);   //保序去重（清单语义防御）
			}
			if (!list.names.isEmpty())
			{
				list.source = QStringLiteral("模型数据");
				list.ok = true;
				return list;
			}
		}
		//③双空降级（FR-202，E2.1）：materials=[]+聚合告警 1 条（调用方并入 buildDataset
		//errs 汇总），导出继续、表8=表头+0 行组（一期降级形态）
		err = QStringLiteral("材料数据不可得（结果文件无材料信息且模型侧无材料清单），"
			"表8 按无数据行组输出");
		return list;
	}

	//二期形状入口（兼容锚）：nullptr=不并装配结果，发射形状与二期逐字节一致（R3-2 锚）
	QJsonDocument mStrengthReportCollector::buildDataset(const mStrengthReportProjectConfig& cfg,
		QString& err)
	{
		return buildDataset(cfg, err, nullptr);
	}

	QJsonDocument mStrengthReportCollector::buildDataset(const mStrengthReportProjectConfig& cfg,
		QString& err, const AssemblyResult* autoValues)
	{
		err.clear();
		QStringList errs;

		QJsonObject meta;
		//五键首期未被模板短语消费（schema 预留——H-05/C3-05）；date 取当前日期。
		//CB-08：空值发 null 不发空串——与 manual_fields 同口径（空串会被引擎当作
		//绑定值执行替换清槽，null 才走缺项策略；meta.* 未来被容器绑定时同此语义）
		meta.insert(QStringLiteral("title"),
			cfg.projectSubject.isEmpty() ? QJsonValue() : QJsonValue(cfg.projectSubject));
		meta.insert(QStringLiteral("author"), QJsonValue());
		meta.insert(QStringLiteral("company"), QJsonValue());
		meta.insert(QStringLiteral("date"),
			QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd")));
		meta.insert(QStringLiteral("calc_file"), QJsonValue());

		//三期批次 B 装配合并口（FR-325/13 §3）：meta.title/author/calc_file——仅"自动"来源
		//且非 null 注入（录入值已由上方 config 发射=E3-7 优先级；null=走缺项策略 CB-08）。
		//autoValues==nullptr 时本段零执行=二期形状逐字节兼容锚（R3-2 退化一致性）
		const auto assemblyItem = [autoValues](const QString& key) -> AutoValue
		{
			return autoValues != nullptr
				? autoValues->items.value(key) : AutoValue();
		};
		{
			const AutoValue title = assemblyItem(QStringLiteral("meta.title"));
			const AutoValue author = assemblyItem(QStringLiteral("meta.author"));
			const AutoValue calcFile = assemblyItem(QStringLiteral("meta.calc_file"));
			if (title.source.startsWith(QStringLiteral("自动")) && !title.value.isNull())
				meta.insert(QStringLiteral("title"), title.value);
			if (author.source.startsWith(QStringLiteral("自动")) && !author.value.isNull())
				meta.insert(QStringLiteral("author"), author.value);
			if (calcFile.source.startsWith(QStringLiteral("自动")) && !calcFile.value.isNull())
				meta.insert(QStringLiteral("calc_file"), calcFile.value);
		}

		QString statsErr;
		const QJsonObject modelStats = collectModelStats(cfg.softwareName, statsErr);
		if (!statsErr.isEmpty())
			errs.append(statsErr);

		//cases[]：自动采集工况名+人工载荷类型+手动工况（FR-01 自动段+手动段，见下
		//合并口）；loads 首期全 null；results=页签②录入值
		//或 null（二期 FR-241 录入版 Q2-3=A：四键从"恒 null"转录入值——键位在、未录值
		//null 走缺项策略标缺+按工况聚合告警，C7/D-4"绝不静默填错值"口径不变；
		//当前模型不存在的历史录入条目不发射——08 §2.3 持久化口径）
		//批次 B：逐工况扫描结果索引（按工况名匹配——CaseScan.caseName 与 collectCaseNames
		//同源 getAllCaseNames）
		QMap<QString, const AssemblyResult::CaseScan*> scanByCase;
		if (autoValues != nullptr)
		{
			for (const AssemblyResult::CaseScan& scan : autoValues->cases)
				scanByCase.insert(scan.caseName, &scan);
		}
		const AutoValue casesLoadType = assemblyItem(QStringLiteral("cases.load_type"));

		const QStringList caseNames = collectCaseNames();
		//【手动工况导出补链 2026-11-19（用户实测：GUI 手动添加工况二→导出件无该章）】
		//FR-01 导出章序=自动段+手动段——此前 cases[] 只发 collectCaseNames()（结果
		//文件自动段），cfg.manual_cases 从未进入 dataset.cases→引擎 instantiate_loop
		//按 len(cases) 克隆循环章（N=1 只出一章）+表 7 行数/结论章号 N+6 全随之错。
		//合并口径=rebuildCaseList 既有语义（mStrengthReportDlg.cpp rebuildCaseList）：
		//手动段按 manual_cases 序尾随；空名/重名跳过（重名防双章+逐工况数据键串档）。
		//【docx-report-5fixes FR-E1 三段合成】章序 Q2=A=自动→派生→手动——本函数与
		//Dlg::rebuildCaseList 同构两处实现（O-5：改一处必改另一处，S6 断言两侧一致）；
		//【审计R1 C-03】派生×手动重名提示判定式两侧一致（下方 manualDupWarn 显式
		//派生段成员判定 derivedSeg 与 Dlg dupPairs 同式：n∈派生段∧n∈手动段∧n∉自动段
		//∧n∉derived_excluded），改动须双侧同步
		QStringList mergedCaseNames = caseNames;
		//派生段（插自动段后）：derived_excluded 剔除（FR-E4"不导出"）先于重名判定——
		//【O-4 定案】被排除派生名让位同名手动工况按清单序自然顶替导出（contains
		//判定在剔除后执行）；派生 vs 自动重名跳过+errs 汇总告警（FR-E3）
		QStringList derivedDupWarn;
		QStringList derivedSeg;   //【审计R1 C-03】实际进合并清单的派生名（显式成员集）
		for (const QString& n : collectDerivedCaseNames())
		{
			if (cfg.derived_excluded.contains(n))
				continue;
			if (mergedCaseNames.contains(n))
			{
				derivedDupWarn.append(n);   //清单序首个保留=结果文件工况
				continue;
			}
			mergedCaseNames.append(n);
			derivedSeg.append(n);
		}
		if (!derivedDupWarn.isEmpty())
		{
			errs.append(QStringLiteral("派生工况 %1 与结果文件工况重名，报告清单保留结果文件工况")
				.arg(derivedDupWarn.join(QStringLiteral("、"))));
		}
		//手动段（既有）：contains 跳过语义天然实现 T5 首保留（派生段在前=派生/手动
		//重名时导出保留派生章）。与自动段重名=既有静默跳过（不告警）；仅"与派生段
		//重名且非自动名"才发 T5 提示条目（NFR1：无派生工况时本段与现状逐行为一致）
		QStringList manualDupWarn;
		for (const QString& n : cfg.manual_cases)
		{
			if (n.isEmpty())
				continue;
			if (mergedCaseNames.contains(n))
			{
				//【审计R1 C-03】显式派生段成员判定（derivedSeg）替代原
				//mergedCaseNames+!caseNames 间接比较——与 GUI 侧 dupPairs 同式：
				//手动表内重复项不再误判为"与派生重名"；与自动段重名=既有静默跳过
				if (derivedSeg.contains(n))
					manualDupWarn.append(n);
				continue;
			}
			mergedCaseNames.append(n);
		}
		if (!manualDupWarn.isEmpty())
		{
			errs.append(QStringLiteral("手动工况 %1 与派生工况重名，导出清单暂保留派生工况章"
				"（请改名其中之一：手动工况可在向导清单点[改名]；派生工况名请在派生工况面板修改）")
				.arg(manualDupWarn.join(QStringLiteral("、"))));
		}
		QJsonArray cases;
		int seq = 1;
		for (const QString& name : mergedCaseNames)
		{
			QJsonObject one;
			one.insert(QStringLiteral("seq"), seq++);
			one.insert(QStringLiteral("name"), name);
			//load_type：录入＞默认句（"规则层默认句"来源）＞null（E3-7/E3-11）
			{
				const AutoValue lt = casesLoadType;
				if (!cfg.loadType.isEmpty())
					one.insert(QStringLiteral("load_type"), cfg.loadType);
				else if (lt.source == QStringLiteral("规则层默认句") && !lt.value.isNull())
					one.insert(QStringLiteral("load_type"), lt.value);
				else
					one.insert(QStringLiteral("load_type"), QJsonValue());
			}
			one.insert(QStringLiteral("loads"), collectCaseLoads());
			const QJsonObject entered = cfg.caseResults.value(name);
			const AssemblyResult::CaseScan* scan = scanByCase.value(name, nullptr);
			//results 四键取值序（FR-325）：录入＞自动（扫描值非 null）＞null——键位恒在、
			//未录值 null 走缺项策略（C7/D-4 口径不变）
			auto pick = [&entered, scan](const char* key, const AutoValue& scanVal) -> QJsonValue
			{
				const QJsonValue enteredVal = jsonValueOrNull(entered, QLatin1String(key));
				if (!enteredVal.isNull())
					return enteredVal;   //录入＞自动（E3-7）
				//PA-04：Undefined 判定补全——AutoValue 空值虽经 NSDMI 归一 Null（消根），
				//此处仍双判 isUndefined 防御：QJsonObject::insert(Undefined)=删键，会破坏
				//"键位恒在、未录值 null=二期锚（R3-2）"契约形状
				if (!scanVal.value.isNull() && !scanVal.value.isUndefined())
					return scanVal.value;
				return QJsonValue(QJsonValue::Null);
			};
			static const AutoValue emptyAuto;
			const AutoValue& stress = scan != nullptr ? scan->stressPeak : emptyAuto;
			const AutoValue& disp = scan != nullptr ? scan->dispMax : emptyAuto;
			const AutoValue& buck = scan != nullptr ? scan->buckling : emptyAuto;
			QJsonObject results;
			results.insert(QStringLiteral("stress_peak"), pick("stress_peak", stress));
			results.insert(QStringLiteral("displacement_max"), pick("displacement_max", disp));
			results.insert(QStringLiteral("buckling_mode"), pick("buckling_mode", buck));
			//reserve_factor 工况位：【表8 工况化 2026-11-19】取值序=录入＞自动
			//（scan->reserve=材料库极限÷该工况应力峰值，AutoAssembly finishReserve
			//逐工况参考口径——多材料=首材料极限，warn 随值透传）＞null（除零/缺边
			//不编造，导出标缺"-"）。原口径（恒录入/null，工况位不落自动值）废止；
			//材料级保守侧发射口径（materials[].reserve_factor=全工况最大峰值）不变
			{
				const AutoValue& resv = scan != nullptr ? scan->reserve : emptyAuto;
				results.insert(QStringLiteral("reserve_factor"),
					pick("reserve_factor", resv));
			}
			one.insert(QStringLiteral("results"), results);
			//【手动工况导出补链 2026-11-19·applyCaseExtras 发射面收口】工况级录入
			//（页签①/②按工况键控）逐工况并入 cases[] 子树——引擎 resolve(case.texts.*)
			//与 _case_table_matrix(cases[].tables[槽键=anchor.match]) 的既定消费形状
			//（工况级 manual 槽补丁 2026-11-18 设计面；此前 Collector 侧从未落地=
			//GUI 逐工况录入静默丢失，手动/自动工况同面）。键面与 GUI 写穿同源：
			//caseTexts="<工况>|<bind>"、caseTables="<工况>|<表格槽键>"（矩阵
			//{"rows","kinds","deleted_rows"} compact JSON 串原样透传，引擎只读 rows）。
			//空值不发（与 manual_fields 口径一致：texts 叶缺失=引擎按槽级缺项标缺，
			//不空串替换）；无录入=零插入=旧数据集发射形状逐字节一致（零漂移锚）。
			{
				QJsonObject texts;
				const QString tp = name + QStringLiteral("|");
				for (auto it = cfg.caseTexts.constBegin();
					it != cfg.caseTexts.constEnd(); ++it)
				{
					if (!it.key().startsWith(tp)
						|| it.value().trimmed().isEmpty())
						continue;
					const QString bind = it.key().mid(tp.size());
					if (bind == QStringLiteral("case.load_type"))
						one.insert(QStringLiteral("load_type"),
							it.value().trimmed());   //录入＞默认句（E3-7 同序）
					else if (bind.startsWith(QStringLiteral("case.texts.")))
						texts.insert(
							bind.mid(QStringLiteral("case.texts.").size()),
							it.value().trimmed());
				}
				if (!texts.isEmpty())
					one.insert(QStringLiteral("texts"), texts);
				QJsonObject tables;
				for (auto it = cfg.caseTables.constBegin();
					it != cfg.caseTables.constEnd(); ++it)
				{
					if (!it.key().startsWith(tp)
						|| it.value().trimmed().isEmpty())
						continue;
					const QJsonDocument d = QJsonDocument::fromJson(
						it.value().toUtf8());
					if (d.isObject())
						tables.insert(it.key().mid(tp.size()), d.object());
				}
				if (!tables.isEmpty())
					one.insert(QStringLiteral("tables"), tables);
			}
			cases.append(one);
		}

		//materials[]：二期 FR-201/202 材料通道——name=采集值（D3-1 "default"不过滤、
		//D3-2 min(partId) 定序）、allowable_stress=schema 预留键 null（02 §4.2 不展示）、
		//max_stress/reserve_factor=页签②录入值或 null（引擎行组 grow/shrink 一期已备，
		//materials=[]→表8 表头+0 行组一期行为零变化，08 §2.1 兼容口径）
		//【docx-report-5fixes FR-A1/A3】手动材料段尾随（manual_materials，重名/空名
		//跳过）：手动元素增发 source 键（字面"手动添加"——T4 已证引擎对 materials[]
		//元素无键白名单、未声明 leaf 从不被读=引擎零改动安全）；自动元素无 source 键
		//=现状逐字节（NFR1 退化一致性锚；O-7 收窄口径：仅手动元素发）
		QJsonArray materials;
		QString matErr;
		const MaterialList matList = collectMaterialNames(matErr);
		//【审计R1 C-06】双空降级告警改判：抑制判据以"合并后实际发出的手动材料数"
		//为准（原判据 manual_materials 非空即抑制——全部手动项与自动段重名被跳过时
		//materials=[] 且告警/信息条目双静默，违反"降级必告警"；前置计算 manualMats
		//供本判据与下方手动段共用）
		QStringList manualMats;
		for (const QString& matName : cfg.manual_materials)
		{
			if (matName.isEmpty() || matList.names.contains(matName)
				|| manualMats.contains(matName))
				continue;
			manualMats.append(matName);
		}
		//自动双空且实际手动材料为空才发"材料数据不可得"——用户已手动建材料源
		//（实际发出>0）时不再误报（FR-A3③/02 §2.1 既有口径语义保持）
		if (!matList.ok && !matErr.isEmpty() && manualMats.isEmpty())
			errs.append(matErr);   //FR-202：双空降级聚合告警恰 1 条，导出继续
		for (const QString& matName : matList.names)
		{
			const QJsonObject vals = cfg.materialValues.value(matName);
			QJsonObject one;
			one.insert(QStringLiteral("name"), matName);
			one.insert(QStringLiteral("allowable_stress"), QJsonValue(QJsonValue::Null));
			one.insert(QStringLiteral("max_stress"),
				jsonValueOrNull(vals, QStringLiteral("max_stress")));
			//reserve_factor：录入＞自动（FR-324 自动计算值=保守侧 limit÷全工况最大峰值；
			//材料级发射口径，12 §2.3）
			{
				const QJsonValue enteredRf =
					jsonValueOrNull(vals, QStringLiteral("reserve_factor"));
				if (!enteredRf.isNull())
					one.insert(QStringLiteral("reserve_factor"), enteredRf);
				else if (autoValues != nullptr
					&& autoValues->materialReserves.contains(matName)
					&& !autoValues->materialReserves.value(matName).value.isNull())
				{
					one.insert(QStringLiteral("reserve_factor"),
						autoValues->materialReserves.value(matName).value);
				}
				else
					one.insert(QStringLiteral("reserve_factor"), QJsonValue());
			}
			materials.append(one);
		}
		//手动材料段（FR-A1/A3）：合并口径与 rebuildCaseEntryTables 同构（自动段+
		//手动段尾随，重名/空名跳过）；来源可辨不冒充自动采集值（C7 铁律）——
		//元素 source 键+errs 信息条目双通道（FR-A3③）。manualMats 已在上方双空
		//告警判据处计算（C-06 前置合并面）
		if (!manualMats.isEmpty())
		{
			errs.append(QStringLiteral("材料行集含 %1 条手动添加材料：%2（强度极限为用户录入，未自动采集）")
				.arg(manualMats.size())
				.arg(manualMats.join(QStringLiteral("、"))));
		}
		for (const QString& matName : manualMats)
		{
			const QJsonObject vals = cfg.materialValues.value(matName);
			QJsonObject one;
			one.insert(QStringLiteral("name"), matName);
			one.insert(QStringLiteral("allowable_stress"), QJsonValue(QJsonValue::Null));
			one.insert(QStringLiteral("max_stress"),
				jsonValueOrNull(vals, QStringLiteral("max_stress")));
			//reserve_factor：手动材料无自动侧（材料库极限不涉手动行）——录入值或 null
			one.insert(QStringLiteral("reserve_factor"),
				jsonValueOrNull(vals, QStringLiteral("reserve_factor")));
			one.insert(QStringLiteral("source"), QStringLiteral("手动添加"));
			materials.append(one);
		}

		//images[]：仅收录有图片路径的槽（key/path/caption 形状完整性——tdrrules 数组元素
		//形状存在性校验）；无图槽不出现在数组→引擎按槽级 missing_policy（U-04 允许缺项）。
		//【工况感知 03 §3.1-31】键扩维发射：无"|case|"段键=通配/单工况条目（现状形态）；
		//"槽键|case|<工况名>"=具体工况条目（case 字段条目，引擎按 (key,当前实例工况名)
		//匹配优先）。发射序契约：通配条目在前、case 条目按清单序在后（新 GUI+旧引擎
		//偏斜时旧引擎按 key 取首条=通配条目，行为同现状）
		QJsonArray images;
		QList<QPair<QString, QString>> caseImgEntries;   //(键,工况名)
		//【补丁 2026-11-20：缺陷④】已发射基条目登记（通配=槽键；具体=槽键|case|工况，
		//与 subsCase 桶键同形）——孤儿子图桶补发射判据（见下方补发射段）
		QSet<QString> emittedWildKeys;
		QSet<QString> emittedCaseKeys;
		//【Q1 语义修订：动态子图 2026-11-19】【补丁 2026-11-19 恢复：merge2 合流
		//冲突误消本段（a414281d0 ⑤冲突纠正只留团队侧）→动态子图导出整链失效
		//（images[] 恒无 subs，追加写入链断——用户实测"只能截图一次"伴生缺陷）】
		//子图键归并发射：imagePaths 键"<key>#<序>"（含 |case| 变体）→归并为该键
		//条目的 subs 数组（序号升序，path+caption；题注键="<key>#<序>" 无 case 段）。
		//一个图号=一个图片位置（digest 合并单一槽），子图列表运行时动态生成；
		//旧数据面（无 # 键）零发射差异（零漂移锚）
		QMap<QString, QMap<int, QPair<QString, QString>>> subsWild;   //基键→(序→(path,caption))
		QMap<QString, QMap<int, QPair<QString, QString>>> subsCase;   //基键|case|工况→同上
		for (auto it = cfg.imagePaths.constBegin();
			it != cfg.imagePaths.constEnd(); ++it)
		{
			const int hash = it.key().indexOf(QLatin1Char('#'));
			if (hash <= 0)
				continue;
			QString rest = it.key().mid(hash + 1);
			QString ownerCase;
			const int csep = rest.indexOf(QStringLiteral("|case|"));
			if (csep >= 0)
			{
				ownerCase = rest.mid(csep + QStringLiteral("|case|").size());
				rest = rest.left(csep);
			}
			int idx = -1;
			if (rest.size() == 1 && rest.at(0) >= QLatin1Char('a')
				&& rest.at(0) <= QLatin1Char('z'))
				idx = rest.at(0).toLatin1() - 'a';
			else if (rest.size() > 1 && rest.startsWith(QLatin1Char('s')))
			{
				bool ok = false;
				const int n = rest.mid(1).toInt(&ok);
				if (ok && n > 26)
					idx = n - 1;
			}
			if (idx < 0 || it.value().isEmpty() || !QFile::exists(it.value()))
				continue;
			//【图片槽工况化 2026-11-20】子图题注读：完整路径键（含"|case|<工况>"
			//尾段，工况化存储形态）优先，空=回退剥尾段旧键（legacy：工况化前题注键
			//恒无尾段——描述不随路径键工况化而丢失，每工况独立题注契约）
			const QString capKey = it.key().left(hash + 1) + rest;
			QString cap = cfg.imageCaptions.value(it.key());
			if (cap.isEmpty())
				cap = cfg.imageCaptions.value(capKey);
			auto& bucket = ownerCase.isEmpty()
				? subsWild[it.key().left(hash)]
				: subsCase[it.key().left(hash) + QStringLiteral("|case|") + ownerCase];
			bucket.insert(idx, qMakePair(it.value(), cap));
		}
		const auto attachSubs = [&subsWild, &subsCase](QJsonObject& img,
			const QString& baseKey, const QString& ownerCase)
		{
			const QString lookup = ownerCase.isEmpty()
				? baseKey : baseKey + QStringLiteral("|case|") + ownerCase;
			const QMap<QString, QMap<int, QPair<QString, QString>>>& src =
				ownerCase.isEmpty() ? subsWild : subsCase;
			const auto bIt = src.constFind(lookup);
			if (bIt == src.constEnd())
				return;
			QJsonArray subs;
			for (auto sIt = bIt->constBegin(); sIt != bIt->constEnd(); ++sIt)
			{
				QJsonObject one;
				one.insert(QStringLiteral("path"), sIt->first);
				one.insert(QStringLiteral("caption"),
					sIt->second.isEmpty() ? QJsonValue() : QJsonValue(sIt->second));
				subs.append(one);
			}
			img.insert(QStringLiteral("subs"), subs);
		};
		for (auto it = cfg.imagePaths.begin(); it != cfg.imagePaths.end(); ++it)
		{
			const QString path = it.value();
			if (path.isEmpty() || !QFile::exists(path))
				continue;
			if (it.key().contains(QLatin1Char('#')))
				continue;   //【Q1 动态子图】子图键已归并 subs，不单发
			const int sep = it.key().indexOf(QStringLiteral("|case|"));
			if (sep > 0)
			{
				caseImgEntries.append(qMakePair(it.key(), path));
				continue;
			}
			QJsonObject img;
			img.insert(QStringLiteral("key"), it.key());
			img.insert(QStringLiteral("path"), path);
			//CB-05：题注空值发 null 不发空串——空串会把模板既有题注文字清空，
			//null 才按该槽 missing_policy 走缺项（与 manual_fields 同口径）
			const QString caption = cfg.imageCaptions.value(it.key());
			img.insert(QStringLiteral("caption"),
				caption.isEmpty() ? QJsonValue() : QJsonValue(caption));
			attachSubs(img, it.key(), QString());   //【Q1 动态子图】
			emittedWildKeys.insert(it.key());   //【补丁 2026-11-20：缺陷④】基条目已发射
			images.append(img);
		}
		//【补丁 2026-11-20：用户验收实测缺陷④图3/4/5 子图不落 docx】孤儿子图桶补发射
		//（通配段——发射序契约"通配在前、case 在后"因此插在 caseImgEntries 之前）。
		//断点：图号槽抓取/导入全量落"<key>#<序>"子图键（含 |case| 变体；基键经
		//migrateLegacyFigureImageKeys 一次性迁移后不再存在）——上方"子图键已归并
		//subs 不单发"跳过子图键，而归并目标（基键条目）恒缺→images[] 整槽缺发→
		//引擎 image_subs(key) 查无条目恒 []→图号位全落缺项策略=docx 无图（Tab3
		//"已就绪"与导出脱节）。现=无基条目的子图桶各补一条目：path=首个有效子图
		//路径兜底（动态分支不消费 path，仅保形状完整性），caption=null（子图题注在
		//subs[i].caption，CB-08 口径），subs 经 attachSubs 同一归并口；已有基条目
		//=attachSubs 已并入，跳过防重复发射
		for (auto bIt = subsWild.constBegin(); bIt != subsWild.constEnd(); ++bIt)
		{
			if (emittedWildKeys.contains(bIt.key()) || bIt->isEmpty())
				continue;
			QJsonObject img;
			img.insert(QStringLiteral("key"), bIt.key());
			img.insert(QStringLiteral("path"), bIt->constBegin().value().first);
			img.insert(QStringLiteral("caption"), QJsonValue(QJsonValue::Null));
			attachSubs(img, bIt.key(), QString());
			images.append(img);
		}
		for (const auto& entry : caseImgEntries)
		{
			const int sep = entry.first.indexOf(QStringLiteral("|case|"));
			const QString slotKey = entry.first.left(sep);
			const QString ownerCase = entry.first.mid(
				sep + QStringLiteral("|case|").size());
			QJsonObject img;
			img.insert(QStringLiteral("key"), slotKey);
			img.insert(QStringLiteral("path"), entry.second);
			const QString caption = cfg.imageCaptions.value(slotKey);
			img.insert(QStringLiteral("caption"),
				caption.isEmpty() ? QJsonValue() : QJsonValue(caption));
			img.insert(QStringLiteral("case"), ownerCase);
			attachSubs(img, slotKey, ownerCase);   //【Q1 动态子图】
			emittedCaseKeys.insert(entry.first);   //【补丁 2026-11-20：缺陷④】基条目已发射
			images.append(img);
		}
		//【补丁 2026-11-20：缺陷④】孤儿子图桶补发射（具体工况段）：同上通配段断点，
		//key/case 维持引擎匹配序（具体>通配、字段级回退）
		for (auto bIt = subsCase.constBegin(); bIt != subsCase.constEnd(); ++bIt)
		{
			if (emittedCaseKeys.contains(bIt.key()) || bIt->isEmpty())
				continue;
			const int sep = bIt.key().indexOf(QStringLiteral("|case|"));
			if (sep <= 0)
				continue;   //桶键形制防御（构造面保证非空，不达=跳过不发射）
			const QString slotKey = bIt.key().left(sep);
			const QString ownerCase = bIt.key().mid(
				sep + QStringLiteral("|case|").size());
			QJsonObject img;
			img.insert(QStringLiteral("key"), slotKey);
			img.insert(QStringLiteral("path"), bIt->constBegin().value().first);
			img.insert(QStringLiteral("caption"), QJsonValue(QJsonValue::Null));
			img.insert(QStringLiteral("case"), ownerCase);
			attachSubs(img, slotKey, ownerCase);
			images.append(img);
		}

		//manual_fields（U-06 单元类型补录/D-24② 对象名）：空值一律填 null 而非空串——
		//空串会被引擎当作绑定值执行替换（清空槽位），null 才走缺项策略（D-24② XXX 保留原文+告警）
		QJsonObject manual;
		//批次 B 优先级合并（E3-7/E3-11）：录入（cfg）＞自动/默认句（装配结果，仅"自动"或
		//"规则层默认句"来源且非 null）＞null。element_type 对象类型=FR-311 自动值
		auto mergedManual = [&manual, &assemblyItem](const char* key,
			const QString& entered, const QJsonValue& autoVal)
		{
			QJsonValue v = entered.isEmpty() ? QJsonValue(QJsonValue::Null)
				: QJsonValue(entered);
			if (v.isNull() && !autoVal.isNull() && !autoVal.isUndefined())
				v = autoVal;
			manual.insert(QLatin1String(key), v);
		};
		{
			const AutoValue constraint = assemblyItem(QStringLiteral("manual_fields.constraint_desc"));
			const AutoValue loadCase = assemblyItem(QStringLiteral("manual_fields.load_case_desc"));
			const AutoValue loadType = assemblyItem(QStringLiteral("manual_fields.load_type"));
			const AutoValue calcMethod = assemblyItem(QStringLiteral("manual_fields.calc_method"));
			const AutoValue elementType = assemblyItem(QStringLiteral("manual_fields.element_type"));
			const AutoValue subject = assemblyItem(QStringLiteral("manual_fields.project_subject"));
			mergedManual("constraint_desc", cfg.constraintDesc, constraint.value);
			mergedManual("load_case_desc", cfg.loadCaseDesc, loadCase.value);
			mergedManual("load_type", cfg.loadType, loadType.value);
			mergedManual("calc_method", cfg.calcMethod, calcMethod.value);
			mergedManual("element_type", cfg.elementType, elementType.value);
			mergedManual("project_subject", cfg.projectSubject, subject.value);
			//【改版模板适配批 2026-11-19】新键契约两键发射：prepost 未填=内置
			//默认常量 MxSim 兜底（恒非空串发射）；solver 未填=显式 null（引擎
			//按槽级 keep_blank 导出留空——CB-08 空值发 null 口径）
			manual.insert(QStringLiteral("prepost_software_name"),
				cfg.prepostSoftwareName.isEmpty()
					? QJsonValue(defaultPrepostSoftwareName())
					: QJsonValue(cfg.prepostSoftwareName));
			manual.insert(QStringLiteral("solver_software_name"),
				cfg.solverSoftwareName.isEmpty()
					? QJsonValue(QJsonValue::Null)
					: QJsonValue(cfg.solverSoftwareName));
		}

		//conclusion.verdict：D2-2/C-2 材料级 min 口径（09 §0.4/08 §2.3）——本次发射
		//materials[] 中已录 reserve_factor 的最小值（数值，引擎 render_conditional/
		//_eval_when 分支即用，引擎零改动）；无任何录入→null（结论句整句走槽级缺省
		//文案 D-4）。仅统计发射集合（当前模型材料）——历史失配条目不参与推导
		QJsonObject conclusion;
		{
			bool hasRf = false;
			double minRf = 0.0;
			for (const QJsonValue& v : materials)
			{
				const QJsonValue rf = v.toObject().value(QStringLiteral("reserve_factor"));
				if (rf.isDouble())
				{
					const double d = rf.toDouble();
					if (!hasRf || d < minRf)
					{
						minRf = d;
						hasRf = true;
					}
				}
			}
			conclusion.insert(QStringLiteral("verdict"),
				hasRf ? QJsonValue(minRf) : QJsonValue(QJsonValue::Null));
			//conclusion.pass/fail 分支文案（FR-26 措辞激活配套，08 §2.3 三态语义）：
			//容器条件措辞槽 branches use=conclusion.pass/fail 自数据集取文案（BUG-01
			//校验器同口径）——无此键则 verdict 分支命中后仍落槽级 missing_text，三态
			//不可见。文案=一期样例数据集权威字面（htsy 模板原句派生，{manual_fields.
			//project_subject} 全限定引用由引擎 H-14 展开）；对象名未录时句子无法成文
			//→不发射（verdict 分支落 missing_text=一期 D-4 形态，缺项预警已提示补录）。
			//未声明该键族的容器：多余键被引擎忽略（O-7 未知键无消费路径），无害
			//批次 A 遗留占位接线（批次 B 收口，任务项⑤）：conclusion.pass/fail 激活门随
			//自动对象名扩展——对象名=录入（cfg）或装配"自动"值非 null 时均可成文
			//（{manual_fields.project_subject} 引用由上方 mergedManual 注入值解析，引擎
			//H-14 展开链零改动）；对象名完全不可得=句子无法成文→不发射（分支落
			//missing_text=一期 D-4 形态）。未声明该键族的容器：多余键被忽略无害（O-7）
			const AutoValue subjectItem = assemblyItem(QStringLiteral("manual_fields.project_subject"));
			const bool subjectAvailable = !cfg.projectSubject.isEmpty()
				|| (!subjectItem.value.isNull() && subjectItem.value.isString());
			if (subjectAvailable)
			{
				conclusion.insert(QStringLiteral("pass"),
					QStringLiteral("通过有限元计算分析，{manual_fields.project_subject}"
						"在设计载荷下结构稳定性和强度均满足设计要求，计算结果总结如下："));
				conclusion.insert(QStringLiteral("fail"),
					QStringLiteral("通过有限元计算分析，{manual_fields.project_subject}"
						"在设计载荷下强度剩余系数低于 1.0，结构不满足设计要求，需进一步评估。"));
			}
		}

		QJsonObject dataset;
		dataset.insert(QStringLiteral("meta"), meta);
		dataset.insert(QStringLiteral("model_stats"), modelStats);
		dataset.insert(QStringLiteral("cases"), cases);
		dataset.insert(QStringLiteral("materials"), materials);
		dataset.insert(QStringLiteral("images"), images);
		dataset.insert(QStringLiteral("manual_fields"), manual);
		dataset.insert(QStringLiteral("conclusion"), conclusion);
		//missing_policy_override（FR-211/212，Q2-7=A 映射）：页签④三选一值直发射
		//（08 §2.2 映射表：dash/keep 照常导出真覆盖；block=预检拒绝在 GUI 侧、此处
		//发射 block_export 为导出中新缺项的引擎兜底）；空值/未知值不发射=容器语义
		//不变（一期数据集兼容锚，09 §4.1）
		//【BUG-304 语义定版 2026-11-20】发射面保持无条件直发射（单值无法表达逐槽
		//语义）；槽级显式 missing_policy（伴生表/向导编辑声明）优先于本覆盖键的
		//逐槽裁决在引擎 _slot_policy 统一解析序落地（槽级＞override＞L5——本键仅
		//对未声明槽级策略的槽生效；htsy 全槽无声明=发射消费行为零变化）
		if (isMissingPolicyEnumValue(cfg.missingPolicy))
			dataset.insert(QStringLiteral("missing_policy_override"), cfg.missingPolicy);

		if (!errs.isEmpty())
			err = errs.join(QStringLiteral("\n"));
		return QJsonDocument(dataset);
	}

	bool mStrengthReportCollector::saveViewportScreenshot(const QString& slotKey,
		QWidget* hideDuringGrab, bool watermarkOff, QString& outPath, QString& err, QString* warn,
		const QString& fileNameHint, const QString& viewportSource, const QString& projectIdHint)
	{
		//【补丁 2026-11-19 恢复：merge2 合流冲突误消图号命名分支（a414281d0 ⑤以
		//Q_UNUSED 兼容锚替代）→全部抓取恒落 <槽键>/pic_N.png，GUI 图号命名日志与
		//落盘名脱节、动态子图落盘无 a/b/c 图号隔离面】FR-13①：Hint 非空→图号命名
		//落盘（图6.png/图6a.png…）；Hint 空=旧命名 pic_N 降级（FR-13③ 兼容锚不变）
		outPath.clear();
		err.clear();
		if (warn != nullptr)
			warn->clear();
		//【前处理视口截图支持 2026-11-19】来源分流：pre=激活前处理视口（与用户运行时
		//切视口同链——VMManager::activatePreViewport，mViewTreeFunction 静态同名包装
		//的既有一例），裁剪基准=前处理渲染控件 CCSMRendWidget（继承 mBaseRend→QWidget，
		//mapToGlobal/width/height 与 post 链 REBUILD_PostRend 同族可用）；logo 翻转门面
		//统一按 mBaseRend::setLogoVisible（两渲染控件同一基类接口）。post=既有链零变化
		//【前处理跨模型激活修复 2026-11-19】实测断点：后处理上下文中 _currentViewportModel
		//是后处理模型——既有 activatePreViewport 只扫当前模型（恒空操作），getCVM 派生
		//getter 同因返空 →"无前处理视口"恒失败。改 activatePreViewportGlobal（跨模型
		//扫描+按视口ID激活，容器换入→slot_viewportActivated 自动恢复当前模型到前处理侧）。
		//两条副作用配套：①落盘项目标识必须在激活前快照（currentProjectId 依赖当前模型
		//的后处理 rend——激活后取必为空→误落 default 目录）；②抓取完成后恢复原激活视口
		//（用户上下文还原，防对话框停在前处理侧的级联状态搅动）
		const bool preSource = viewportSource.compare(QStringLiteral("pre"),
			Qt::CaseInsensitive) == 0;
		//入口现场快照（post 链零消费零变化；pre 链在激活前取得，调用方已切换的经 Hint 传入）
		const QString snapProjectId = !projectIdHint.isEmpty()
			? projectIdHint : currentProjectId();
		const int prevActiveViewportId = preSource ? VMManager->currentViewportID() : -1;
		QWidget* subwin = nullptr;
		mxr::mBaseRend* flipRend = nullptr;   //logo 翻转门面（post=PostRend/pre=CCSMRendWidget）
		if (preSource)
		{
			VMManager->activatePreViewportGlobal();   //bool 返回——激活结果经下方取件复核
			subwin = getCVM->getPreViewportWidget();
			mxr::CCSMRendWidget* preRend = getCVM->getPreRenderWidget();
			flipRend = preRend;
			if (subwin == nullptr && preRend != nullptr)
				subwin = preRend;   //容器取不到回退渲染控件本体（防遮挡预热/更新目标仍在）
			if (subwin == nullptr)
			{
				//激活已发生（跨模型切换）但取件失败→先还原用户上下文再报错，
				//防当前模型滞留前处理侧（项目标识/视口联动连锁搅动）
				if (prevActiveViewportId > 0 && prevActiveViewportId != VMManager->currentViewportID())
					VMManager->activateViewportByID(prevActiveViewportId);
				err = QStringLiteral("无前处理视口，无法抓取");
				return false;
			}
			if (watermarkOff && preRend == nullptr && warn != nullptr)
			{
				//同 post 链 09 §0.2 步3 失败语义：渲染门面不可达→按带水印抓并告警不阻断
				*warn = QStringLiteral("渲染组件不可用，本次按带水印抓取（本次未去除水印）");
			}
		}
		else
		{
			//获取当前激活视口（样板 mPostExportWord.cpp:2849 slot_savePictureButton）——09 步1
			subwin = getCVM->activatePostViewport();
			if (subwin == nullptr)
			{
				err = QStringLiteral("无激活后处理视口，无法抓取");
				return false;
			}
			//渲染门面（logo 翻转只调用既有透传接口——渲染库零修改）；不可达=按带水印抓并告警
			flipRend = getCVM->getPostRenderWidget();
			if (watermarkOff && flipRend == nullptr && warn != nullptr)
			{
				//09 §0.2 步3 失败（rend 为空）→直接按带水印抓（开关失效告警，不阻断）
				*warn = QStringLiteral("渲染组件不可用，本次按带水印抓取（本次未去除水印）");
			}
		}
		if (slotKey.isEmpty())
		{
			//pre 链已发生跨模型激活→同样先还原用户上下文再报错（与上方取件失败同口径）
			if (preSource && prevActiveViewportId > 0
				&& prevActiveViewportId != VMManager->currentViewportID())
				VMManager->activateViewportByID(prevActiveViewportId);
			err = QStringLiteral("截图槽键为空");
			return false;
		}
		//【补丁 2026-11-20：用户验收实测缺陷③图4 前处理抓图空白】pre 激活后补预热
		//等待（与后处理链 150ms 隐窗等待同款定值）。断点：激活链=容器布局换入
		//（setActiveViewport→applyLayout→setVisible→sig_viewportShown 异步补渲染）→
		//paintGL→DWM 合成上屏存在时差——下方既有 warmup grab() 只渲染离屏帧缓冲
		//不推屏，紧随的 grabWindow(0) 全屏裁到的是旧合成帧/空白（Tab3 手动链此前
		//无任何激活后等待直达本函数=实测空白根因；批量链自带 200ms 防抖+本等待
		//叠加更稳）。update+processEvents 推一轮绘制，短等待让画面真正呈现再抓；
		//用户已在前处理视口态=幂等无害（单槽一次性操作，时长增量可忽略）
		if (preSource)
		{
			subwin->update();
			QApplication::processEvents();
			QEventLoop preWarmLoop;
			QTimer::singleShot(150, &preWarmLoop, &QEventLoop::quit);
			preWarmLoop.exec();
		}
		//T-21-③ 首图预热（09 步2）：离屏抓取强制视口完成一次 OpenGL 渲染合成（帧缓冲/DWM
		//后备存储有内容），防首图发黑；不触碰屏幕、不调用 winId（winId 强制本地化致界面
		//闪黑——mPostExportWord.cpp:366-375 先例）
		subwin->grab();
		//C-5：RAII 守卫包络（09 步3/9/10）——构造=按开关期望态复位（无水印档即翻转隐藏），
		//析构=恢复可见+update()；守卫声明于全部早退路径之前，任何 return 均经析构收口
		const LogoFlipGuard guard(watermarkOff, flipRend, subwin);
		if (watermarkOff && flipRend != nullptr)
		{
			//09 步5-6：翻转后显式 update+processEvents 保险一轮——保证至少一次含翻转的
			//paintGL 合成进 DWM（setLogoVisible 生效条件：翻转后必须发生一次 paintGL）
			subwin->update();
			QApplication::processEvents();
		}
		//T-21-② 防遮挡时序（09 步4/8，B14）：grabWindow 抓屏幕合成像素，对话框与视口矩形
		//重叠必入图——先隐对话框→处理一轮事件循环（等真正从屏幕消失）→抓→恢复
		const bool needRestore = hideDuringGrab != nullptr && hideDuringGrab->isVisible();
		if (needRestore)
		{
			hideDuringGrab->hide();
			QApplication::processEvents();
			//DWM 合成滞后（D-4 同源）：hide 指令到合成画面真正消失有时差，
			//单轮 processEvents 后立即抓屏会把本弹窗截入画面（2026-11-16 用户实测）——
			//等待一拍再抓；抓图路径总时长增量可忽略（单槽一次性操作）
			QEventLoop hideLoop;
			QTimer::singleShot(150, &hideLoop, &QEventLoop::quit);
			hideLoop.exec();
		}
		//裁剪基准=渲染控件本体：REBUILD_PostRend/CCSMRendWidget 均继承 mBaseRend(QWidget)，
		//其全局几何才是可见 GL 视口；activate*Viewport 返回的容器在单视口重构后几何不代表
		//可见视口（2026-11-16 用户实测裁剪偏移实证，crop 尺寸恒 640×480）。rend 为空回退容器
		QWidget* grabHost = (flipRend != nullptr) ? flipRend : subwin;
		//截图（09 步7）：抓取桌面整屏后裁剪出视口区域（回移 c4426b875 方案）。grabWindow(0)
		//拿到的是 DWM 合成后的最终画面（带水印档含两层 logo 水印，与运行时显示一致；无水印
		//档此刻屏幕为 logo 已隐藏的合成帧），且不需要目标窗口原生句柄，不会触发 winId()
		//本地化致界面闪黑。B20：QScreen 取目标窗口所在屏（Qt 5.13 无 QWidget::screen()，
		//用 screenAt 按窗口全局坐标定位，双屏不同缩放场景与目标窗口所在屏一致；取不到退回主屏兜底）
		QScreen* screen = QGuiApplication::screenAt(grabHost->mapToGlobal(QPoint(0, 0)));
		if (screen == nullptr)
			screen = QGuiApplication::primaryScreen();
		QPixmap fullScreen = screen->grabWindow(0);
		QPoint topLeft = grabHost->mapToGlobal(QPoint(0, 0));
		qreal dpr = fullScreen.devicePixelRatio();
		QRect pixelRect(static_cast<int>(topLeft.x() * dpr), static_cast<int>(topLeft.y() * dpr),
			static_cast<int>(grabHost->width() * dpr), static_cast<int>(grabHost->height() * dpr));
		QPixmap picture = fullScreen.copy(pixelRect);
		//【补丁 2026-11-20：前处理抓图空白（只有坐标轴无模型，用户实测 2026-11-19）】
		//根因定性：激活链（容器换入→setVisible→shownRequested→refreshViewportRender
		//updatePaint 异步补渲染）之后前处理场景重建非同步完成——GL 上下文重挂后模型
		//几何分批重上屏，坐标轴先出、模型后到；激活后定值等待（对齐链 200ms 防抖+本
		//函数 pre 分支 150ms）不足以等到模型帧，屏幕裁剪抓到"背景+坐标轴"过渡帧（用户
		//所见载荷图=激活重绘前的稳定画面）。GL 回读路径（widget->grab() 直读帧缓冲）
		//经核实不可用：渲染后端 GL 内容非 QOpenGLWidget 子件合成形态（mBaseRend.cpp:141
		//"QOpenGLWidget 子件透明合成实测不可达"先例），离屏 grab() 拿不到真实帧（既有
		//预热 grab 亦仅触发绘制不取像素）——维持屏幕裁剪路径（与后处理链同源，窗口
		//本地化历史 c4426b875/B20 全保留）。修复=对最终裁剪帧像素多样性粗检+自适应
		//重试：近单色（仅背景渐变+坐标轴=模型未上屏）→update 推绘+等 150ms 重抓，
		//至多样性达标或上限（8 轮≈1.2s）；超时仍近单色→照常落盘+非阻断告警（合法
		//空场景同走此路径，如实披露不臆断）。重试窗口内对话框保持隐藏/视口保持激活
		//（show/restore 均在本段之后）——探测帧与最终帧同源同态。仅 pre 链，post 零触碰
		if (preSource && !frameLooksContentRich(picture))
		{
			const int kPreReadyRetryMax = 8;
			for (int retry = 0;
				retry < kPreReadyRetryMax && !frameLooksContentRich(picture); ++retry)
			{
				grabHost->update();
				QApplication::processEvents();
				QEventLoop preReadyLoop;
				QTimer::singleShot(150, &preReadyLoop, &QEventLoop::quit);
				preReadyLoop.exec();
				QScreen* retryScreen = QGuiApplication::screenAt(
					grabHost->mapToGlobal(QPoint(0, 0)));
				if (retryScreen == nullptr)
					retryScreen = QGuiApplication::primaryScreen();
				QPixmap retryFull = retryScreen->grabWindow(0);
				QPoint retryTopLeft = grabHost->mapToGlobal(QPoint(0, 0));
				const qreal retryDpr = retryFull.devicePixelRatio();
				picture = retryFull.copy(QRect(
					static_cast<int>(retryTopLeft.x() * retryDpr),
					static_cast<int>(retryTopLeft.y() * retryDpr),
					static_cast<int>(grabHost->width() * retryDpr),
					static_cast<int>(grabHost->height() * retryDpr)));
			}
			if (warn != nullptr && !frameLooksContentRich(picture))
			{
				*warn = QStringLiteral("前处理视口画面可能未就绪（截图仅含背景/坐标轴，"
					"未见模型）——请确认前处理视口已显示模型后重新抓取");
			}
		}
		if (needRestore)
		{
			hideDuringGrab->show();
			QApplication::processEvents();
		}
		//【前处理跨模型激活修复 2026-11-19】抓取已完成→恢复原激活视口（用户上下文还原：
		//防主界面停留前处理视口+对话框项目/视口联动停在前处理侧）。恢复链与激活对称：
		//activateViewportByID→容器换入→slot_viewportActivated（currentViewportChanged
		//→对话框 slot_viewportChanged 链按恢复后的项目上下文收敛）。logo 恢复不受影响：
		//LogoFlipGuard 析构 setLogoVisible(true) 已改渲染态，隐藏期间挂起的 update 被丢弃
		//无害——重显时 sig_viewportShown→refreshViewportRender 重出帧即按新态合成
		if (preSource && prevActiveViewportId > 0
			&& prevActiveViewportId != VMManager->currentViewportID())
		{
			VMManager->activateViewportByID(prevActiveViewportId);
		}
		if (picture.isNull())
		{
			//C-5 早退路径：守卫析构已完成 logo 恢复+update()
			err = QStringLiteral("视口抓取失败（画面为空）");
			return false;
		}
		//落盘目录（B17 层级）：appDir/Report/strength-report-images/<项目标识>/<slotKey>/
		//（独立于既有 post-images，E10 防互染；项目标识空=视口已关，落 default 兜底）
		//【前处理跨模型激活修复】取激活前快照（snapProjectId）——激活后 currentProjectId
		//依赖当前模型的后处理 rend 必为空；Hint 调用方传同值，post 链两路取值等价零变化
		QString projectId = snapProjectId;
		if (projectId.isEmpty())
			projectId = QStringLiteral("default");
		QString baseDir;
		QString filename;
		if (!fileNameHint.isEmpty())
		{
			//【工况感知/FR-13①/03 §2.5】图号命名分支：Hint 非空→落项目根目录、
			//文件名=净化(Hint).png、同名覆盖（一槽一当前图，不进槽键子目录——
			//旧产物原位保留不迁移，可追溯性=映射表保留槽键+调用方日志净化映射 FR-13②）
			baseDir = QCoreApplication::applicationDirPath()
				+ QStringLiteral("/Report/strength-report-images/%1").arg(projectId);
			QString name = fileNameHint;
			static const QString illegal = "\\/:*?\"<>|";
			for (QChar& ch : name)
			{
				if (illegal.contains(ch))
					ch = QChar::fromLatin1('_');
			}
			filename = name.trimmed() + QStringLiteral(".png");
		}
		else
		{
			//旧命名分支（Hint 空=缺省参数，与一期行为逐字节一致——兼容锚）
			baseDir = QCoreApplication::applicationDirPath()
				+ QStringLiteral("/Report/strength-report-images/%1/%2").arg(projectId, slotKey);
			QDir dir(baseDir);
			if (!dir.exists())
				dir.mkpath(baseDir);
			//PNG 固定格式（A-07）+跨重名计数（样板 mPostExportWord.cpp:513-522）
			const QStringList namelist = dir.entryList(QStringList{ QStringLiteral("*.png") }, QDir::Files);
			int namei = namelist.size() + 1;
			filename = QStringLiteral("pic_%1.png").arg(namei);
			while (namelist.contains(filename))
			{
				++namei;
				filename = QStringLiteral("pic_%1.png").arg(namei);
			}
		}
		QDir baseDirObj(baseDir);
		if (!baseDirObj.exists())
			baseDirObj.mkpath(baseDir);
		outPath = baseDir + QStringLiteral("/") + filename;
		if (!picture.save(outPath, "PNG"))
		{
			//C-5 早退路径：守卫析构已完成 logo 恢复+update()
			err = QStringLiteral("截图保存失败：%1").arg(outPath);
			outPath.clear();
			return false;
		}
		return true;
		//函数尾=LogoFlipGuard 析构收口（09 步9/10：恢复 logo 可见+update 恢复像素）——
		//正常/早退路径统一经此，无遗漏恢复点（C-5）
	}

	void mStrengthReportCollector::restoreViewportLogo()
	{
		//C-5 兜底复位（E2.5）：主对话框关闭/导出完成调用一次——防异常残留把产品水印
		//长期丢失（水印是对外交付观感承诺）。渲染门面不在位=无事可做
		REBUILD_PostRend* rend = getCVM->getPostRenderWidget();
		if (rend == nullptr)
			return;
		rend->setLogoVisible(true);
		rend->update();   //请求重绘恢复屏幕合成像素（异步，不阻塞调用方）
	}
}
