#include "mStrengthReportConfig.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStringList>

namespace StrengthReport
{
	//绑定键人话字典（00-绑定键整体方案 §4；键清单以 tdr_digest.py 键类型表与 Config
	//契约为准，说明措辞=UI-05 B 类模板原词——不新造术语）。case.results.* 兼容带
	//工况段的逐槽绑定形态（case.results.<工况>.<键>）按尾段查表；查不到返回空串
	namespace
	{
		//绑定键人话字典本体（bindingKeyDescription/bindingKeyKeys 同一数据源，勿复制）
		const QMap<QString, QString>& bindingKeyDict()
		{
			static const QMap<QString, QString> dict = {
			{ QStringLiteral("model_stats.software_name"), QStringLiteral("软件名称") },
			{ QStringLiteral("model_stats.node_count"), QStringLiteral("节点数") },
			{ QStringLiteral("model_stats.element_count"), QStringLiteral("单元数") },
			{ QStringLiteral("case.load_type"), QStringLiteral("载荷类型") },
			{ QStringLiteral("case.results.stress_peak"), QStringLiteral("应力峰值") },
			{ QStringLiteral("case.results.displacement_max"), QStringLiteral("位移最大值") },
			{ QStringLiteral("case.results.buckling_mode"), QStringLiteral("失稳模态阶次") },
			{ QStringLiteral("case.results.reserve_factor"), QStringLiteral("剩余系数") },
			//【R1-F8/A-F8】工况感知新键族登记（digest 数据字典 case.texts.*/case.tables.*
			//已登记——GUI 字典同步，步③下拉候选可达；尾段=作者自定义名）
			{ QStringLiteral("case.texts.*"), QStringLiteral("工况自定义文本") },
			{ QStringLiteral("case.tables.*"), QStringLiteral("工况自定义表格") },
			{ QStringLiteral("manual_fields.element_type"), QStringLiteral("单元类型") },
			{ QStringLiteral("manual_fields.constraint_desc"), QStringLiteral("约束形式描述") },
			{ QStringLiteral("manual_fields.load_case_desc"), QStringLiteral("加载形式描述") },
			{ QStringLiteral("manual_fields.calc_method"), QStringLiteral("计算方法") },
			{ QStringLiteral("manual_fields.project_subject"), QStringLiteral("对象名/报告标题") },
			//【改版模板适配批 2026-11-19】新键契约（digest 数据字典按槽产出登记同源）
			{ QStringLiteral("manual_fields.prepost_software_name"), QStringLiteral("前处理软件名称（默认 MxSim，可修改）") },
			{ QStringLiteral("manual_fields.solver_software_name"), QStringLiteral("求解器软件名称（客户自行输入，未填导出留空）") },
			};
			return dict;
		}
	}

	//绑定键人话字典（00-绑定键整体方案 §4；键清单以 tdr_digest.py 键类型表与 Config
	//契约为准，说明措辞=UI-05 B 类模板原词——不新造术语）。case.results.* 兼容带
	//工况段的逐槽绑定形态（case.results.<工况>.<键>）按尾段查表；查不到返回空串
	QString bindingKeyDescription(const QString& bindKey)
	{
		const QMap<QString, QString>& dict = bindingKeyDict();
		if (dict.contains(bindKey))
			return dict.value(bindKey);
		//【R1-F8/A-F8】工况自定义键族前缀匹配：case.texts.<自定义名>/case.tables.<自定义名>
		//按族显示人话（未知尾段不静默失实，tooltip 另见键名原文）
		if (bindKey.startsWith(QStringLiteral("case.texts.")))
			return dict.value(QStringLiteral("case.texts.*"));
		if (bindKey.startsWith(QStringLiteral("case.tables.")))
			return dict.value(QStringLiteral("case.tables.*"));
		if (bindKey.startsWith(QStringLiteral("case.results.")))
		{
			const QStringList segs = bindKey.split(QLatin1Char('.'));
			if (segs.size() > 3)
				return dict.value(QStringLiteral("case.results.") + segs.last());
		}
		return QString();
	}

	//字典全部键清单（与 bindingKeyDescription 同源；步③建议键名格下拉候选）。
	//【R2-G1】通配登记键（case.texts.*/case.tables.*）不外泄下拉候选：通配键仅作
	//bindingKeyDescription 前缀匹配的人话显示数据源（同文件族匹配分支），字面键作
	//bind 无消费语义（Collector 按 case.texts. 前缀命中会把"*"当自定义名发射形状
	//数据，语义悬空）；editable 手输兜底不受影响（未知键仍允许）
	QStringList bindingKeyKeys()
	{
		QStringList keys = bindingKeyDict().keys();
		for (int i = keys.size() - 1; i >= 0; --i)
		{
			if (keys.at(i).endsWith(QStringLiteral(".*")))
				keys.removeAt(i);
		}
		return keys;
	}

	namespace
	{
		//E2.2 录入值合法性判据（与页签②逐字段校验同口径，08 §2.3/09 §4.5）：
		//应力/位移=非负数值；剩余系数=正数；失稳模态阶次=正整数字符串（数据字典 string）
		bool saneNonNegative(const QJsonValue& v)
		{
			return v.isDouble() && v.toDouble() >= 0.0;
		}

		bool sanePositive(const QJsonValue& v)
		{
			return v.isDouble() && v.toDouble() > 0.0;
		}

		bool saneBuckling(const QJsonValue& v)
		{
			if (v.isNull())
				return true;
			if (!v.isString())
				return false;
			const QString s = v.toString().trimmed();
			if (s.isEmpty())
				return true;   //空串按未录清洗为 null
			static const QRegularExpression re(QStringLiteral("^[0-9]+$"));
			if (!re.match(s).hasMatch())
				return false;
			return s.toLongLong() > 0;
		}

		//单条历史录入清洗（E2.2：非法值→null；未知键剥离；输出恒为完整契约键位，
		//缺失键补 null——未录属正常形态不计清洗）。*changed=是否存在非法值/未知键
		QJsonObject sanitizeEntry(const QJsonObject& in,
			const QStringList& numericNonNegKeys, const QStringList& numericPosKeys,
			const QStringList& textKeys, bool* changed)
		{
			QStringList known;
			for (const QString& k : numericNonNegKeys)
				known.append(k);
			for (const QString& k : numericPosKeys)
				known.append(k);
			for (const QString& k : textKeys)
				known.append(k);
			bool dirty = false;
			for (auto it = in.begin(); it != in.end(); ++it)
			{
				if (!known.contains(it.key()))
					dirty = true;   //未知键剥离
			}
			QJsonObject out;
			for (const QString& key : numericNonNegKeys)
			{
				const QJsonValue v = in.value(key);
				const bool sane = saneNonNegative(v);
				out.insert(key, sane ? QJsonValue(v.toDouble()) : QJsonValue(QJsonValue::Null));
				dirty = dirty || (!sane && !v.isNull() && !v.isUndefined());
			}
			for (const QString& key : numericPosKeys)
			{
				const QJsonValue v = in.value(key);
				const bool sane = sanePositive(v);
				out.insert(key, sane ? QJsonValue(v.toDouble()) : QJsonValue(QJsonValue::Null));
				dirty = dirty || (!sane && !v.isNull() && !v.isUndefined());
			}
			for (const QString& key : textKeys)
			{
				const QJsonValue v = in.value(key);
				const bool sane = saneBuckling(v);
				const QString s = v.isString() ? v.toString().trimmed() : QString();
				//空/全空白串归一 null（空串会被引擎当绑定值清槽——CB-08/CB-05 同口径）；
				//非法形态→null
				out.insert(key, (sane && !s.isEmpty())
					? QJsonValue(s) : QJsonValue(QJsonValue::Null));
				dirty = dirty || (!sane && !v.isNull() && !v.isUndefined());
			}
			if (changed != nullptr)
				*changed = dirty;
			return out;
		}
	}
QString mStrengthReportProjectConfig::sanitizeProjectId(const QString& raw)
{
	//CB-13：净化规则唯一落点（Collector::currentProjectId 与本函数共用——目录名必须一致）。
	//非法字符替换 '_'；结尾点剥离；段内点保留（与既有截图目录 <项目标识> 形态对齐，
	//旧 Config 把段内点也替换 '_' 的口径作废——以截图目录 v1.2 形态为准统一）
	QString id = raw;
	static const QString illegal = "\\/:*?\"<>|";
	for (QChar& ch : id)
	{
		if (illegal.contains(ch))
			ch = QChar::fromLatin1('_');
	}
	//L6-04：trim 与结尾点剥离循环至不动点（trim 先于剥点时 "A ." → "A " 残留尾空格，
	//Win32 目录创建剥尾空格后与项目 "A" 互串——恰为 L5-04 要堵的共撞面）
	while (true)
	{
		const QString prev = id;
		id = id.trimmed();   //L5-04：首尾空白剥离（Win32 文件系统剥尾空格——"A "与"A"目录共撞致配置互串，与结尾点剥离同口径合并）
		while (id.endsWith(QLatin1Char('.')))
			id.chop(1);
		if (id == prev)
			break;
	}
	return id;
}

QString mStrengthReportProjectConfig::configFilePath() const
{
	//项目标识做文件名净化（sanitizeProjectId 唯一实现——CB-13 两处一致）
	QString id = sanitizeProjectId(_projectId);
	if (id.isEmpty())
		id = QStringLiteral("default");
		//B10：appDir/Report/ 既有习惯区（同 post-images 目录习惯）；D-12：路径带项目标识
		return QCoreApplication::applicationDirPath()
			+ QStringLiteral("/Report/strength-report/%1/project_config.json").arg(id);
	}

	bool mStrengthReportProjectConfig::load(QString& err)
	{
		err.clear();
		const QString path = configFilePath();
		QFile file(path);
		if (!file.exists())
		{
			//PA-01：无配置文件（首次使用/无配置新项目）≠"保持现状"——显式重置为默认
			//空配置再成功返回。单例对话框跨项目切换（CB-01）落到无文件分支时，残留旧
			//项目字段会：containerPath 触发自动加载 A 的容器、页签①回显 A 的录入值、
			//导出经 collectUiToConfig 把 A 的值持久化写入 B 的 project_config.json
			//（"A 串 B"并入持久化）。与下方损坏回退分支同构：重置前暂存项目标识
			//（BUG-05 同款——重置后 setProjectId(_projectId) 会取到空标识落 default/ 目录）
			const QString keepProjectId = _projectId;
			*this = mStrengthReportProjectConfig();
			setProjectId(keepProjectId);   //回退空配置后仍保留当前项目标识（D-12）
			return true;   //首次使用：空配置成功返回
		}
		if (!file.open(QIODevice::ReadOnly))
		{
			//R3P-02：读取失败分支与无文件/损坏分支同构重置——切项目（CB-01）时 B 的
			//存量配置被独占锁/ACL 拒读场景下，A 项目字段若残留会经回显/自动重校验/
			//导出落盘三链串入 B 会话（PA-01 同类"A 串 B"，后果同级）。keepProjectId
			//暂存（BUG-05 同款：重置后 setProjectId(_projectId) 取到空标识落 default/）
			const QString keepProjectId = _projectId;
			*this = mStrengthReportProjectConfig();
			setProjectId(keepProjectId);
			err = QStringLiteral("项目配置读取失败：%1（%2），已回退空配置")
					  .arg(path, file.errorString());
			return false;
		}
		const QByteArray data = file.readAll();
		file.close();

		QJsonParseError parseErr;
		const QJsonDocument doc = QJsonDocument::fromJson(data, &parseErr);
		//H-15：配置损坏→回退空配置+err 告警，不阻断对话框打开（调用方仅提示不阻止）
		if (parseErr.error != QJsonParseError::NoError || !doc.isObject())
		{
			err = QStringLiteral("项目配置损坏（%1：%2），已回退空配置")
					  .arg(path, parseErr.errorString());
			//BUG-05：重置前暂存项目标识——*this 重置后 _projectId 已为空值，
			//旧写法 setProjectId(_projectId) 取到空标识，后续 save 落 default/
			//目录，D-12 项目隔离在该损坏回退场景失效
			const QString keepProjectId = _projectId;
			*this = mStrengthReportProjectConfig();
			setProjectId(keepProjectId);   //回退空配置后仍保留当前项目标识（D-12）
			return false;
		}
		const QJsonObject obj = doc.object();
		lastSanitizedCount = 0;
		containerPath = obj.value(QStringLiteral("containerPath")).toString();
		outputPath = obj.value(QStringLiteral("outputPath")).toString();
		softwareName = obj.value(QStringLiteral("softwareName")).toString();
		constraintDesc = obj.value(QStringLiteral("constraintDesc")).toString();
		loadCaseDesc = obj.value(QStringLiteral("loadCaseDesc")).toString();
		loadType = obj.value(QStringLiteral("loadType")).toString();
		calcMethod = obj.value(QStringLiteral("calcMethod")).toString();
		elementType = obj.value(QStringLiteral("elementType")).toString();
		projectSubject = obj.value(QStringLiteral("projectSubject")).toString();
		//【改版模板适配批 2026-11-19】新键装载缺失=空默认（旧配置零丢失）；
		//prepost 未填=Collector 兜底发射默认常量 MxSim，solver 未填=keep_blank 留空
		prepostSoftwareName = obj.value(QStringLiteral("prepostSoftwareName")).toString();
		solverSoftwareName = obj.value(QStringLiteral("solverSoftwareName")).toString();
		missingPolicy = obj.value(QStringLiteral("missingPolicy")).toString();
		const QJsonObject paths = obj.value(QStringLiteral("imagePaths")).toObject();
		imagePaths.clear();
		for (auto it = paths.begin(); it != paths.end(); ++it)
			imagePaths.insert(it.key(), it.value().toString());
		const QJsonObject captions = obj.value(QStringLiteral("imageCaptions")).toObject();
		imageCaptions.clear();
		for (auto it = captions.begin(); it != captions.end(); ++it)
			imageCaptions.insert(it.key(), it.value().toString());
		//【前处理视口截图支持 2026-11-19】视口来源表装载：仅接受 "post"/"pre" 两枚举值
		//（其它值清洗剥离不阻断——E2.2 同精神）；键缺失=post 缺省，旧配置零迁移
		imageViewportSource.clear();
		const QJsonObject vpSrc = obj.value(QStringLiteral("imageViewportSource")).toObject();
		for (auto it = vpSrc.begin(); it != vpSrc.end(); ++it)
		{
			const QString v = it.value().toString();
			if (v == QStringLiteral("pre") || v == QStringLiteral("post"))
				imageViewportSource.insert(it.key(), v);
		}
		//二期批次 B：两组录入面装载（FR-241）——E2.2 非法历史值清洗为 null+计数
		//（黄字提示经页签②消息行呈现，不阻断）
		const QStringList caseNumKeys{ QStringLiteral("stress_peak"),
			QStringLiteral("displacement_max") };
		const QStringList casePosKeys{ QStringLiteral("reserve_factor") };
		const QStringList caseTextKeys{ QStringLiteral("buckling_mode") };
		const QJsonObject caseRes = obj.value(QStringLiteral("caseResults")).toObject();
		caseResults.clear();
		for (auto it = caseRes.begin(); it != caseRes.end(); ++it)
		{
			bool changed = false;
			caseResults.insert(it.key(), sanitizeEntry(it.value().toObject(),
				caseNumKeys, casePosKeys, caseTextKeys, &changed));
			if (changed)
				++lastSanitizedCount;
		}
		const QStringList matNumKeys{ QStringLiteral("max_stress") };
		const QStringList matPosKeys{ QStringLiteral("reserve_factor") };
		const QJsonObject matVals = obj.value(QStringLiteral("materialValues")).toObject();
		materialValues.clear();
		for (auto it = matVals.begin(); it != matVals.end(); ++it)
		{
			bool changed = false;
			materialValues.insert(it.key(), sanitizeEntry(it.value().toObject(),
				matNumKeys, matPosKeys, QStringList(), &changed));
			if (changed)
				++lastSanitizedCount;
		}
		//二期批次 C：去水印/试点/槽位映射/逐槽水印追溯装载（FR-231/FR-221/D3-3）。
		//映射帧标识非正整数的历史脏值直接丢弃（防御非法值入对齐抓取链——E2.2 同精神）
		watermarkOff = obj.value(QStringLiteral("watermarkOff")).toBool(false);
		semiAutoGrab = obj.value(QStringLiteral("semiAutoGrab")).toBool(false);
		slotFrameMap.clear();
		const QJsonObject frames = obj.value(QStringLiteral("slotFrameMap")).toObject();
		for (auto it = frames.begin(); it != frames.end(); ++it)
		{
			const int f = it.value().toInt(-1);
			if (f > 0)
				slotFrameMap.insert(it.key(), f);
		}
		imageWatermarks.clear();
		const QJsonObject wmMarks = obj.value(QStringLiteral("imageWatermarks")).toObject();
		for (auto it = wmMarks.begin(); it != wmMarks.end(); ++it)
		{
			if (it.value().isBool())
				imageWatermarks.insert(it.key(), it.value().toBool());
		}
		//三期批次 B（13 §4.2）：slotMappings 四元组装载（批次 C 消费面；批次 B 先落配置面）。
		//条目须为对象且 frame>0（缺 var/compo=帧维映射合法——批次 C 帧维应用语义）；
		//非法条目丢弃不阻断（E2.2 同精神）。O3-2 迁移：旧 semiAutoGrab=true 且无 autoCapture
		//键→迁移 true（开关合一，R3-9 行为语义变化点登记）
		slotMappings.clear();
		lastMappingDroppedCount = 0;   //LG-07：丢弃计数随本次 load 重置
		const QJsonObject mappings = obj.value(QStringLiteral("slotMappings")).toObject();
		for (auto it = mappings.begin(); it != mappings.end(); ++it)
		{
			const QJsonObject quad = it.value().toObject();
			if (quad.isEmpty())
				continue;   //空对象=该槽未映射语义（非丢弃，不计数）
			//LG-01（UB-03 save↔load 往返不对称）：合法条目两类——
			//①frame>0（任意四元组，原有口径）；②var=SolidColor 网格图伪变量无帧 quad
			//（采纳建议写入形态，帧维缺省=抓当前帧——消费面 mappingsFromConfig 的
			//frameOnly/frameId<=0 语义既有定义 Cap:106-107/325-332）。"采纳才落、落了
			//就在"——合法采纳映射不得跨会话被 frame>0 过滤静默丢弃；非法帧号仍清洗丢弃
			//（E2.2 同精神，防御非法值入切帧链）+丢弃计数黄字提示（LG-07）
			const bool frameOk = quad.value(QStringLiteral("frame")).toInt(-1) > 0;
			const bool solidNoFrame = quad.value(QStringLiteral("var")).toString()
				.compare(QStringLiteral("SolidColor"), Qt::CaseInsensitive) == 0;
			if (frameOk || solidNoFrame)
				slotMappings.insert(it.key(), quad);
			else
				++lastMappingDroppedCount;
		}
		const QJsonValue autoCaptureVal = obj.value(QStringLiteral("autoCapture"));
		const QJsonValue semiAutoVal = obj.value(QStringLiteral("semiAutoGrab"));
		if (autoCaptureVal.isBool() || autoCaptureVal.isDouble())
			autoCapture = autoCaptureVal.toBool(false);
		else if (semiAutoVal.isBool())
			autoCapture = semiAutoGrab;   //O3-2/R1-F8：旧开关迁移——true/false 皆尊重。
			                              //此前仅迁移 true：存量显式关（false）升版后开关静默
			                              //变开+叠加 D-07 自动采纳持久化通配映射（A 线 F7）。
			                              //键为 null/非布尔（手编配置，L5-03 类型门）或完全缺失
			                              //（无开关时代的配置）=落成员默认开（D-06）
		else
			autoCapture = true;   //无 autoCapture 键且旧开关键非布尔：按 D-06 默认开
		//——工况感知专项：手动工况/工况文本/工况表格装载（03 §3.1-3，照 caseResults 段
		//E2.2 类型门+清洗模式；键缺失=空默认，旧配置零丢失不阻断）
		manual_cases.clear();
		const QJsonValue manualArr = obj.value(QStringLiteral("manual_cases"));
		if (manualArr.isArray())
		{
			const QJsonArray arr = manualArr.toArray();
			for (const QJsonValue& v : arr)
			{
				const QString nm = v.toString().trimmed();
				if (!nm.isEmpty() && !manual_cases.contains(nm))
					manual_cases.append(nm);   //空名/重名清洗（E2.2 同精神）
			}
		}
		//【docx-report-5fixes】手动材料/派生排除两键装载（manual_cases 同款范式：
		//trim+去重+空名清洗；键缺失=空默认，旧配置零迁移零丢失 NFR1）
		manual_materials.clear();
		const QJsonValue matArr = obj.value(QStringLiteral("manual_materials"));
		if (matArr.isArray())
		{
			const QJsonArray arr = matArr.toArray();
			for (const QJsonValue& v : arr)
			{
				const QString nm = v.toString().trimmed();
				if (!nm.isEmpty() && !manual_materials.contains(nm))
					manual_materials.append(nm);
			}
		}
		derived_excluded.clear();
		const QJsonValue exclArr = obj.value(QStringLiteral("derived_excluded"));
		if (exclArr.isArray())
		{
			const QJsonArray arr = exclArr.toArray();
			for (const QJsonValue& v : arr)
			{
				const QString nm = v.toString().trimmed();
				if (!nm.isEmpty() && !derived_excluded.contains(nm))
					derived_excluded.append(nm);
			}
		}
		caseTexts.clear();
		const QJsonObject ctexts = obj.value(QStringLiteral("caseTexts")).toObject();
		for (auto it = ctexts.begin(); it != ctexts.end(); ++it)
		{
			const QString v = it.value().toString();
			if (!v.isEmpty())   //空值不发（录入空=未录，清洗剥离；CB-08 同口径）
				caseTexts.insert(it.key(), v);
		}
		caseTables.clear();
		const QJsonObject ctables = obj.value(QStringLiteral("caseTables")).toObject();
		for (auto it = ctables.begin(); it != ctables.end(); ++it)
		{
			//值=QJsonDocument(compact) 序列化串（save 恒写字符串形态）；手编配置
			//直写对象形态也接受（容错归一），rows 非数组=非法清洗剥离
			const QJsonValue v = it.value();
			QJsonDocument d;
			if (v.isString())
				d = QJsonDocument::fromJson(v.toString().toUtf8());
			else if (v.isObject())
				d = QJsonDocument(v.toObject());
			if (d.isObject() && d.object().value(QStringLiteral("rows")).isArray())
				caseTables.insert(it.key(),
					QString::fromUtf8(d.toJson(QJsonDocument::Compact)));
		}
		lastMappingMigratedCount = 0;   //O6：通配迁移提示计数随本次 load 重置
		for (auto it = slotMappings.begin(); it != slotMappings.end(); ++it)
		{
			//O6 零改写迁移：无"|case|"段的存量键=通配"全部自动工况"记录，原样
			//保留（键名零改写、配置文件零漂移），仅计数供黄字提示
			if (!it.key().contains(QStringLiteral("|case|")))
				++lastMappingMigratedCount;
		}
		return true;
	}

	bool mStrengthReportProjectConfig::save(QString& err)
	{
		err.clear();
		const QString path = configFilePath();
		const QString dir = QFileInfo(path).absolutePath();
		if (!QDir().mkpath(dir))
		{
			err = QStringLiteral("项目配置目录创建失败：%1").arg(dir);
			return false;
		}
		QJsonObject obj;
		obj.insert(QStringLiteral("containerPath"), containerPath);
		obj.insert(QStringLiteral("outputPath"), outputPath);
		obj.insert(QStringLiteral("softwareName"), softwareName);
		obj.insert(QStringLiteral("constraintDesc"), constraintDesc);
		obj.insert(QStringLiteral("loadCaseDesc"), loadCaseDesc);
		obj.insert(QStringLiteral("loadType"), loadType);
		obj.insert(QStringLiteral("calcMethod"), calcMethod);
		obj.insert(QStringLiteral("elementType"), elementType);
		obj.insert(QStringLiteral("projectSubject"), projectSubject);
		//【改版模板适配批 2026-11-19】新键持久化（D-12 按项目隔离落盘）
		obj.insert(QStringLiteral("prepostSoftwareName"), prepostSoftwareName);
		obj.insert(QStringLiteral("solverSoftwareName"), solverSoftwareName);
		obj.insert(QStringLiteral("missingPolicy"), missingPolicy);
		QJsonObject paths;
		for (auto it = imagePaths.begin(); it != imagePaths.end(); ++it)
			paths.insert(it.key(), it.value());
		obj.insert(QStringLiteral("imagePaths"), paths);
		QJsonObject captions;
		for (auto it = imageCaptions.begin(); it != imageCaptions.end(); ++it)
			captions.insert(it.key(), it.value());
		obj.insert(QStringLiteral("imageCaptions"), captions);
		//【前处理视口截图支持 2026-11-19】视口来源表持久化（D-12 按项目隔离落盘）
		QJsonObject vpSrc;
		for (auto it = imageViewportSource.begin(); it != imageViewportSource.end(); ++it)
			vpSrc.insert(it.key(), it.value());
		obj.insert(QStringLiteral("imageViewportSource"), vpSrc);
		//二期批次 B：两组录入面持久化（FR-241/D-12——按项目隔离落盘）
		QJsonObject caseRes;
		for (auto it = caseResults.begin(); it != caseResults.end(); ++it)
			caseRes.insert(it.key(), it.value());
		obj.insert(QStringLiteral("caseResults"), caseRes);
		QJsonObject matVals;
		for (auto it = materialValues.begin(); it != materialValues.end(); ++it)
			matVals.insert(it.key(), it.value());
		obj.insert(QStringLiteral("materialValues"), matVals);
		//二期批次 C：去水印/试点/槽位映射/逐槽水印追溯持久化（FR-231/FR-221）
		obj.insert(QStringLiteral("watermarkOff"), watermarkOff);
		obj.insert(QStringLiteral("semiAutoGrab"), semiAutoGrab);
		QJsonObject frames;
		for (auto it = slotFrameMap.begin(); it != slotFrameMap.end(); ++it)
			frames.insert(it.key(), it.value());
		obj.insert(QStringLiteral("slotFrameMap"), frames);
		QJsonObject wmMarks;
		for (auto it = imageWatermarks.begin(); it != imageWatermarks.end(); ++it)
			wmMarks.insert(it.key(), it.value());
		obj.insert(QStringLiteral("imageWatermarks"), wmMarks);
		//三期批次 B：slotMappings 四元组+autoCapture 总开关持久化（13 §4.2；autoCapture
		//以新键为准——O3-2 开关合一迁移后旧 semiAutoGrab 仅作读兼容保留）
		QJsonObject mappings;
		for (auto it = slotMappings.begin(); it != slotMappings.end(); ++it)
			mappings.insert(it.key(), it.value());
		obj.insert(QStringLiteral("slotMappings"), mappings);
		obj.insert(QStringLiteral("autoCapture"), autoCapture);
		//——工况感知专项：手动工况/工况文本/工况表格持久化（FR-01/FR-09；
		//三键 QMap 序稳定输出，D-12 按项目隔离落盘）
		obj.insert(QStringLiteral("manual_cases"),
			QJsonArray::fromStringList(manual_cases));
		//【docx-report-5fixes】手动材料/派生排除两键持久化（QStringList 序稳定输出，
		//D-12 按项目隔离落盘）
		obj.insert(QStringLiteral("manual_materials"),
			QJsonArray::fromStringList(manual_materials));
		obj.insert(QStringLiteral("derived_excluded"),
			QJsonArray::fromStringList(derived_excluded));
		QJsonObject ctexts;
		for (auto it = caseTexts.begin(); it != caseTexts.end(); ++it)
			ctexts.insert(it.key(), it.value());
		obj.insert(QStringLiteral("caseTexts"), ctexts);
		QJsonObject ctables;
		for (auto it = caseTables.begin(); it != caseTables.end(); ++it)
			ctables.insert(it.key(), it.value());
		obj.insert(QStringLiteral("caseTables"), ctables);

		const QJsonDocument doc(obj);
		QFile file(path);
		if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
		{
			err = QStringLiteral("项目配置写入失败：%1（%2）").arg(path, file.errorString());
			return false;
		}
		file.write(doc.toJson(QJsonDocument::Indented));
		file.close();
		return true;
	}

	void mStrengthReportProjectConfig::renameCase(const QString& oldName,
		const QString& newName)
	{
		//【补丁 2026-11-19：工况改名状态迁移统一】登记清单见头文件本函数注
		//（①caseTexts ②caseTables ③caseResults ④imagePaths ⑤slotMappings
		//⑥slotFrameMap ⑦manual_cases ⑧imageCaptions【图片槽工况化新增】；
		//逐族遍历改写=原 R1-F7 内联五段循环收拢单点）
		if (oldName.isEmpty() || newName.isEmpty() || oldName == newName)
			return;
		//①工况文本（"<旧>|<bind>"前缀形态）
		const QString op = oldName + QStringLiteral("|");
		const QString np = newName + QStringLiteral("|");
		for (auto it = caseTexts.begin(); it != caseTexts.end();)
		{
			if (it.key().startsWith(op))
			{
				caseTexts.insert(np + it.key().mid(op.size()), it.value());
				it = caseTexts.erase(it);
			}
			else
				++it;
		}
		//②工况表格（"<旧>|<槽键>"前缀形态；值=QJsonDocument(compact) 串原样搬）
		for (auto it = caseTables.begin(); it != caseTables.end();)
		{
			if (it.key().startsWith(op))
			{
				caseTables.insert(np + it.key().mid(op.size()), it.value());
				it = caseTables.erase(it);
			}
			else
				++it;
		}
		//③工况结果历史录入（精确键=工况名；R1-F7 原迁移面，防旧名孤儿误报
		//"历史录入不匹配"+同名重建假复活）
		if (caseResults.contains(oldName))
		{
			caseResults.insert(newName, caseResults.value(oldName));
			caseResults.remove(oldName);
		}
		//④⑤⑥"|case|<旧>"尾段形态（基键与动态子图键"<槽>#<序>|case|<旧>"统一
		//endsWith 匹配；通配键无尾段不命中——O6 存量语义零改写）
		const QString oc = QStringLiteral("|case|") + oldName;
		const QString nc = QStringLiteral("|case|") + newName;
		const auto renameSuffixKeys = [oc, nc](auto& map)
		{
			for (auto it = map.begin(); it != map.end();)
			{
				if (it.key().endsWith(oc))
				{
					map.insert(it.key().left(it.key().size() - oc.size()) + nc,
						it.value());
					it = map.erase(it);
				}
				else
					++it;
			}
		};
		renameSuffixKeys(imagePaths);    //④含动态子图键
		renameSuffixKeys(slotMappings);  //⑤
		renameSuffixKeys(slotFrameMap);  //⑥legacy
		renameSuffixKeys(imageCaptions); //【图片槽工况化 2026-11-20】⑧子图题注键：
		                                 //工况化后题注与路径键同形镜像（"<槽>#<序>|case|<工况>"
		                                 //尾段）——描述随改名迁移不串工况；剥尾段旧键
		                                 //（legacy 无尾段形态）不命中=零触碰
		//⑦manual_cases 原位替换（导出章序不变，R1-F7"非删旧建新"；兜底=旧名不在
		//表内则新名追加——与原 Dlg 内联实现同语义，防调用方清单/配置短暂失步漏名）
		const int midx = manual_cases.indexOf(oldName);
		if (midx >= 0)
			manual_cases[midx] = newName;
		else
			manual_cases.append(newName);
	}

	void mStrengthReportProjectConfig::renameMaterial(const QString& oldName,
		const QString& newName)
	{
		//【docx-report-5fixes FR-A2】材料改名状态迁移单点（登记清单见头文件本函数注：
		//①manual_materials ②materialValues；独立于 renameCase 工况七键族——材料无
		//工况维键，材料名不进 imagePaths/caseTexts 等工况键族）
		if (oldName.isEmpty() || newName.isEmpty() || oldName == newName)
			return;
		//①manual_materials 原位替换（行序不变；兜底=旧名不在表内则新名追加，
		//与 renameCase ⑦同语义，防调用方行集/配置短暂失步漏名）
		const int midx = manual_materials.indexOf(oldName);
		if (midx >= 0)
			manual_materials[midx] = newName;
		else
			manual_materials.append(newName);
		//②materialValues 键整体迁移（旧名条目→新名，值对象原样搬；改名后录入值
		//跨会话回显不丢——FR-A2③）
		if (materialValues.contains(oldName))
		{
			materialValues.insert(newName, materialValues.value(oldName));
			materialValues.remove(oldName);
		}
	}
}
