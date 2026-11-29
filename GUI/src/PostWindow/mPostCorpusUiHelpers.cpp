// mPostCorpusUiHelpers.cpp —— 实现与口径说明见同名头文件。换源背景：P4-b
// 面板迁移（旧数据结构 mPostDataBase 直访 → 查询接口 q），本文件的 helper
// 是曲线/曲线提取等面板共享的工况族、变量条目与变量五口查询套路。T2 起
// 变量五口帧锚、isMag 推断、分量/层表规则与位移族分流件自 mPostCurve.cpp
// 搬入共享（搬移非复制，两面板改引本文件）。
#include "mPostCorpusUiHelpers.h"

#include "PostBridge/PostCorpusQuery.h"
#include "PostCurveStruct.h"   // MIOFile::CurveKey（位移族取值组合键）
// X1 1c 过渡折回件（qDbByName/qCurrentPostDb）：视口管理与 manager 取道
#include "mPostDataManager.h"
#include "mModelData.h"
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mIMxdbFileNewChain.h"   // 结果语料的模型持有登记（bindPostResultToModel）

#include <QFileInfo>

#include <algorithm>
#include <cmath>
#include <limits>

namespace PostWindow
{
	std::vector<std::pair<QString, std::vector<int>>>
		qCaseGroups(const postbridge::PostCorpusQuery& q)
	{
		std::vector<std::pair<QString, std::vector<int>>> groups;
		if (!q.valid())
			return groups;

		const postbridge::PostCorpusQuery::FramesView fr = q.frames();
		// 文件帧数：文件帧帧号恒为 1..count；派生帧号在文件帧号段之上单调发放
		// 且永不回收，所以"帧号 <= count"就是文件帧全集，不需要 q 暴露派生标记。
		const int fileFrames = fr.count();
		for (int f : fr.ids())
		{
			if (f > fileFrames)
				continue; // 派生帧不进工况分组（旧 getAllCaseNames 过滤 _derived 同口径）
			const postbridge::FrameMetadata* md = fr.metadata(f);
			if (md == nullptr || md->caseName.empty())
				continue;
			const QString caseName = QString::fromStdString(md->caseName);
			auto it = std::find_if(groups.begin(), groups.end(),
				[&caseName](const std::pair<QString, std::vector<int>>& g)
				{ return g.first == caseName; });
			if (it == groups.end())
				groups.emplace_back(caseName, std::vector<int>{ f });
			else
				it->second.push_back(f); // ids() 升序无重复，组内天然升序
		}
		return groups;
	}

	QString qFrameDisplayName(const postbridge::PostCorpusQuery& q, int frame)
	{
		if (!q.valid())
			return QString();
		const postbridge::FrameMetadata* md = q.frames().metadata(frame);
		if (md == nullptr)
			return QString();

		// 帧名=工况内 1 起序号（规则出处见头注）。在工况分组里数它是第几帧；
		// 不落任何分组（如工况名为空）时退化为帧号字符串，保证显示串仍可反向
		// 解析出唯一帧。
		QString frameName = QString::number(frame);
		const std::vector<std::pair<QString, std::vector<int>>> groups = qCaseGroups(q);
		for (const auto& g : groups)
		{
			for (std::size_t i = 0; i < g.second.size(); ++i)
			{
				if (g.second.at(i) == frame)
				{
					frameName = QString::number(static_cast<int>(i) + 1);
					break;
				}
			}
		}

		// 串规则逐字符复刻 mPostDataBase::getCaseFrameNames 的时间分支
		//（mPostDataBase.cpp:1179）：帧名 + ":Time = " + 科学计数 3 位。
		// 原函数另有频率分支（:1174，":Frequency = "+模态频率），但其开关
		// _isFrequency 在现行导入链（MxProjector 搬运层）没有任何填充点——
		// 新链帧一律走时间分支，这里同样恒走时间分支保持逐字一致；若未来
		// 导入链 revived 模态频率帧，需连 q 元数据的频率值一起补。
		return frameName + ":Time = " + QString::number(md->timeOrFreqValue, 'E', 3);
	}

	const postbridge::FrameVariableMetadata*
		qVariableEntry(const postbridge::PostCorpusQuery& q, int frame, const QString& varName)
	{
		if (!q.valid())
			return nullptr;
		const postbridge::FrameMetadata* md = q.frames().metadata(frame);
		if (md == nullptr)
			return nullptr;
		const std::string name = varName.toStdString();
		for (const auto& v : md->variables)
		{
			if (v.name == name)
				return &v;
		}
		return nullptr;
	}

	const postbridge::FrameVariableMetadata*
		qFirstVariableEntry(const postbridge::PostCorpusQuery& q, const QString& varName)
	{
		if (!q.valid())
			return nullptr;
		for (int f : q.frames().ids())
		{
			const postbridge::FrameVariableMetadata* e = qVariableEntry(q, f, varName);
			if (e != nullptr)
				return e;
		}
		return nullptr;
	}

	bool qInferMagGui(const postbridge::FrameVariableMetadata& v)
	{
		if (v.nCompo < 2)
			return false;
		const QString varName = QString::fromStdString(v.name);
		static const char* scalarMarkers[] = {
			"vonMises", "mises", "Tresca", "tresca", "MaxPrincipal", "MidPrincipal",
			"MinPrincipal", "MaxShear", "Intensity", "Equivalent"
		};
		for (const char* marker : scalarMarkers)
		{
			if (varName.contains(QString::fromLatin1(marker), Qt::CaseInsensitive))
				return false;
		}
		int vectorHits = 0;
		for (const auto& comp : v.compoNames)
		{
			const QString name = QString::fromStdString(comp).trimmed();
			if (name == QLatin1String("X") || name == QLatin1String("Y") || name == QLatin1String("Z"))
				++vectorHits;
		}
		return vectorHits >= 3;
	}

	bool qMagEffective(const postbridge::FrameVariableMetadata& v)
	{
		return v.isMag || qInferMagGui(v);
	}

	QStringList qCompoNamesWithGuiRules(const QString& varName,
		const QStringList& baseCompos, bool magEffective)
	{
		QStringList cnames = baseCompos;
		if (varName == QLatin1String("ElementNodalForce"))
		{
			// 旧口对该变量原样返回，不追加伪分量
		}
		else if (magEffective && (varName == QLatin1String("AcousticPress")
			|| varName == QLatin1String("AcousticPress_dB") || varName == QLatin1String("AcousticGPA")))
		{
			cnames << QString("Pressure");
		}
		else if (magEffective)
		{
			cnames << QString("Mag");
		}
		return cnames;
	}

	QStringList qCompoNamesOf(const postbridge::FrameVariableMetadata& entry)
	{
		QStringList base;
		for (const auto& c : entry.compoNames)
			base << QString::fromStdString(c);
		return qCompoNamesWithGuiRules(QString::fromStdString(entry.name), base,
			qMagEffective(entry));
	}

	QString componentDisplayTextByCoordType(const QString& queryName, int coordType)
	{
		//A1：仅映射文件分量名（值层 gate 集）；Mag/Mises/Pressure 等其余名原样
		//（2026-11-26 自 mPost3DResultPanel::componentDisplayText 提升共享，云图/向量图分量行同源）
		if (coordType == 1) {
			if (queryName == "X") return "R";
			if (queryName == "Y") return "T";
			if (queryName == "Z") return "Z";
			if (queryName == "XX") return "RR";
			if (queryName == "YY") return "TT";
			if (queryName == "ZZ") return "ZZ";
			if (queryName == "XY") return "RT";
			if (queryName == "YZ") return "TZ";
			if (queryName == "XZ") return "RZ";
		} else if (coordType == 2) {
			if (queryName == "X") return "R";
			if (queryName == "Y") return "T";
			if (queryName == "Z") return "P";
			if (queryName == "XX") return "RR";
			if (queryName == "YY") return "TT";
			if (queryName == "ZZ") return "PP";
			if (queryName == "XY") return "RT";
			if (queryName == "YZ") return "TP";
			if (queryName == "XZ") return "RP";
		}
		return queryName;
	}

	QStringList qLayerNamesOf(const postbridge::FrameVariableMetadata& entry)
	{
		QStringList lnames;
		for (const auto& l : entry.layerNames)
		{
			const QString lname = QString::fromStdString(l);
			if (!lnames.contains(lname))
				lnames << lname;
		}
		return lnames;
	}

	bool qCompoComplexEffective(const postbridge::FrameVariableMetadata& entry, const QString& compo)
	{
		// 旧口特例（mPostDataBase.cpp:1419）：isMag 生效且无逐分量复数表时整个变量按复数处理
		if (qMagEffective(entry) && entry.compoComplex.empty())
			return true;
		// 旧口 QHash.value(compo)：查无分量名=缺省 false
		const int idx = compoIndexOf(entry, compo);
		return idx >= 0 && idx < static_cast<int>(entry.compoComplex.size())
			&& entry.compoComplex[static_cast<std::size_t>(idx)] != 0;
	}

	bool isDisplacementFamily(const QString& varName,
		const postbridge::FrameVariableMetadata* entry)
	{
		// 节点域常规变量 + 名字含 Displacement（不区分大小写，覆盖
		// Displacement(R) 与小写形态）——corpus 位移装载 findDisplacementChunk
		// 同款判定口径
		return entry != nullptr
			&& entry->resultType == 0 && entry->varType == 0
			&& varName.contains(QLatin1String("Displacement"), Qt::CaseInsensitive);
	}

	int compoIndexOf(const postbridge::FrameVariableMetadata& entry, const QString& compo)
	{
		for (std::size_t i = 0; i < entry.compoNames.size(); ++i)
		{
			if (QString::fromStdString(entry.compoNames[i]) == compo)
				return static_cast<int>(i);
		}
		return -1;
	}

	bool displacementCurveValue(const postbridge::FrameVariableMetadata& entry,
		const MIOFile::CurveKey& ck, const MxPostStruct::Vec3& d, double& out)
	{
		const bool magEffective = entry.isMag || qInferMagGui(entry);
		const bool isMagCompo = (ck.component == QLatin1String("Mag")
			|| ck.component == QLatin1String("Mag cos(wt+phase)"));
		const int compoi = compoIndexOf(entry, ck.component);

		// 旧链 guard（readTimeVarCurve :4179）：分量名查无命中、又不是可用的
		// Mag 合量时不出值。
		if (compoi < 0 && !isMagCompo && entry.nCompo > 0)
			return false;
		if (compoi < 0 && isMagCompo && !(magEffective && entry.nCompo == 3))
			return false;

		double realPart;
		if (isMagCompo && compoi < 0)
		{
			// 三槽合量：旧链 Mag=sqrt(Σre²+Σim²)、Mag cos=sqrt(Σre²)；q 只有
			// R 部，两者同为 sqrt(x²+y²+z²)（V 部差进 known-diff H）
			realPart = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
		}
		else
		{
			// 槽位：nCompo==0（分量表空，标量占位）落槽 0，与旧链 valindex=0 的
			// 取值判定相同；查名命中但越过三槽（文件分量多于 3）不出值，与旧链
			// valindex>=nval 的判定相同
			const int slot = (compoi >= 0) ? compoi : 0;
			if (slot > 2)
				return false;
			const double axes[3] = { d.x, d.y, d.z };
			realPart = axes[slot];
		}

		// 复部折算（虚部恒 0）：实部/空=实值；虚部=0；幅值=|实值|；相位=
		// atan2(0,re) 归 [0,360)（旧时间历程链公式族，re<0 得 180°）
		if (ck.cplx == QString("虚部"))
			out = 0.0;
		else if (ck.cplx == QString("幅值"))
			out = std::sqrt(realPart * realPart);
		else if (ck.cplx == QString("相位"))
		{
			const double PI = std::acos(-1.0);
			double phase = std::atan2(0.0, realPart) * 180.0 / PI;
			phase = std::fmod(phase, 360.0);
			if (phase < 0)
				phase += 360.0;
			if (std::abs(phase - 360.0) < 1e-10)
				phase = 0.0;
			out = phase;
		}
		else
			out = realPart;
		return true;
	}

	// ===== P4-b 中稳组 T3 增：动画面板帧时间件 =====

	QMap<int, double> qFrameTimes(const postbridge::PostCorpusQuery& q)
	{
		QMap<int, double> times;
		if (!q.valid())
			return times;
		for (int frame : q.frames().ids())
		{
			const postbridge::FrameMetadata* md = q.frames().metadata(frame);
			if (md == nullptr)
				continue;  // 元数据缺失的帧时间未知，不落 0 充数
			times.insert(frame, md->timeOrFreqValue);
		}
		return times;
	}

	int qClosestFrame(const QMap<int, double>& frameTimes, double inputTime)
	{
		if (frameTimes.isEmpty())
			return -1;

		// 获取首帧和末帧
		int firstFrame = frameTimes.firstKey();
		int lastFrame = frameTimes.lastKey();
		double firstTime = frameTimes.value(firstFrame);
		double lastTime = frameTimes.value(lastFrame);

		if (inputTime <= firstTime)
			return firstFrame;
		if (inputTime >= lastTime)
			return lastFrame;

		// 正常查找
		int bestFrame = -1;
		double minDiff = std::numeric_limits<double>::max();

		for (auto it = frameTimes.begin(); it != frameTimes.end(); ++it)
		{
			double diff = std::abs(it.value() - inputTime);
			if (diff < minDiff)
			{
				minDiff = diff;
				bestFrame = it.key();
			}
			if (diff == 0.0)
				return bestFrame;
		}
		return bestFrame;
	}

	QString qRegisteredResultVarName(const postbridge::PostCorpusQuery* q,
		int frame)
	{
		// G1 登记态读侧：q 就绪读登记拼名，q 空回落 db（口径全文见头文件
		// G1 段注释）。未登记帧 valueSelectionFor 返回 false，出空串——与
		// db 未登记帧的 .value() 缺省空串同判，调用方等值判定无需分支。
		if (q != nullptr && q->valid())
		{
			postbridge::PostCorpusQuery::ValueSelectionEntry sel;
			QString name;
			if (q->valueSelectionFor(frame, sel))
			{
				const QString varName = QString::fromStdString(sel.variable).trimmed();
				const QString compoName = QString::fromStdString(sel.component).trimmed();
				name = varName;
				if (!varName.isEmpty() && !compoName.isEmpty()
					&& !compoName.contains(varName, Qt::CaseInsensitive))
					name = varName + QStringLiteral(" ") + compoName;
			}
			return name;
		}
		// X1 件2：db 回落随库族退役——q 空按空串（未登记同判）。
		return QString();
	}
	// ===== P4-b 收口批 X1：native/vtk 断供期分类件（规则原样收拢自已删除的 mIOVtkFile/mIONativeFile 静态口） =====
	bool isVtkResultFile(const QString& fileName)
	{
		const QString suffix = QFileInfo(fileName.trimmed()).suffix().toLower();
		return suffix == QStringLiteral("vtk") ||
			suffix == QStringLiteral("vtp") ||
			suffix == QStringLiteral("vtu") ||
			suffix == QStringLiteral("vtm") ||
			suffix == QStringLiteral("pvtp") ||
			suffix == QStringLiteral("pvtu");
	}

	bool isNativeResultFile(const QString& fileName)
	{
		const QFileInfo fileInfo(fileName.trimmed());
		const QString suffix = fileInfo.suffix().toLower();
		return suffix == QStringLiteral("op2") ||
			suffix == QStringLiteral("rst") ||
			suffix == QStringLiteral("rth") ||
			suffix == QStringLiteral("odb") ||
			suffix == QStringLiteral("h3d") ||
			fileInfo.fileName().compare(QStringLiteral("d3plot"), Qt::CaseInsensitive) == 0;
	}

	// X1 件2：三折回 helper 随 db 库族退役删。

	// X1 件2：三折回 helper 随 db 库族退役删。

	// X1 件2：三折回 helper 随 db 库族退役删。

	// Python 批量命令增：时间历程曲线提取共享件（原 mPostCurveExtract::
	// slot_drawClicked 的 q 即席读主体抽出，口径逐字保留——曲线名/名序/位移族
	// 分流/连续号换算与面板链一致，面板与 API_Curve_ExtractBatch 共用）。
	TimeHistoryResult extractTimeHistoryCurves(
		const postbridge::PostCorpusQuery& q, const QString& variable,
		const QList<int>& ids, const QList<MIOFile::CurveKey>& keys)
	{
		TimeHistoryResult result;
		if (!q.valid() || ids.isEmpty() || keys.isEmpty())
			return result;

		const postbridge::FrameVariableMetadata* entry0 = qFirstVariableEntry(q, variable);
		if (entry0 == nullptr)
			return result;
		const int varType = entry0->varType;
		const bool dispFamily = isDisplacementFamily(variable, entry0);
		result.varType = varType;
		result.displacementFamily = dispFamily;

		QHash<int, int> cidOf;
		if (varType == 0 && !dispFamily)
			for (int id : ids)
				cidOf.insert(id, q.node(id).continuousId());

		QVector<double>& xvalues = result.xValues;
		QHash<QString, QVector<double>>& yvaluesD = result.yValues;
		for (int f : q.frames().ids())
		{
			const postbridge::FrameVariableMetadata* entry = qVariableEntry(q, f, variable);
			if (entry == nullptr)
				continue;
			const postbridge::FrameMetadata* fm = q.frames().metadata(f);
			if (fm == nullptr)
				continue;
			xvalues.append(fm->timeOrFreqValue);

			for (const MIOFile::CurveKey& ck : keys)
			{
				if (dispFamily && entry->varType == 0)
				{
					//位移族：分量经 R 部 Vec3 槽位折算（口径见 displacementCurveValue 注）
					for (int id : ids)
					{
						const MxPostStruct::Vec3 d = q.node(id).displacement(f);
						double v = 0.0;
						if (!displacementCurveValue(*entry, ck, d, v))
							continue;
						const QString cname = QString::fromUtf8("Time-%1_%2-ID%3")
							.arg(variable).arg(ck.toString()).arg(id);
						yvaluesD[cname].append(v);
					}
					continue;
				}
				const auto rows = q.valueAt(f, variable.toStdString(),
					ck.component.toStdString(), ck.layer.toStdString(),
					ck.cplx.toStdString()).rows();
				QHash<int, float> rowOf;
				for (const auto& kv : rows)
					rowOf.insert(kv.first, kv.second);
				for (int id : ids)
				{
					const int vkey = (varType == 0) ? cidOf.value(id, -1) : id;
					if (vkey < 0 || !rowOf.contains(vkey))
						continue;
					const QString cname = QString::fromUtf8("Time-%1_%2-ID%3")
						.arg(variable).arg(ck.toString()).arg(id);
					yvaluesD[cname].append(double(rowOf.value(vkey)));
				}
			}
		}

		//cname 名序（id 外层 key 内层的生成序，与面板链一致）
		for (int id : ids)
		{
			for (const MIOFile::CurveKey& ck : keys)
			{
				const QString cname = QString::fromUtf8("Time-%1_%2-ID%3")
					.arg(variable).arg(ck.toString()).arg(id);
				if (!yvaluesD.contains(cname))
					continue;
				result.names.append(cname);
			}
		}
		return result;
	}

	void bindPostResultToModel(const QString& postName, int modelDataID)
	{
		if (postName.isEmpty() || modelDataID < 0)
			return;
		// 模型存在性只能问视口管理器——本函数只在 GUI 线程的导入收尾链上调用
		auto* vmManager = MechPreData::mViewportModelManager::getInstance();
		for (int retainedID : MIOFile::postResultRetainingModelIDs())
		{
			if (retainedID != modelDataID && vmManager->getViewportModel(retainedID) == nullptr)
				MIOFile::releasePostResultsOfModel(retainedID);
		}
		MIOFile::retainPostResultForModel(postName, modelDataID);
	}
}
