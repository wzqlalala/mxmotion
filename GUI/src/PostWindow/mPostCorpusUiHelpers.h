#pragma once
// mPostCorpusUiHelpers —— 面板迁移共享 helper（P4-b 中稳组 T1 立、T2 扩充）。
//
// 角色：把"工况/帧显示名/变量条目"以及"变量五口帧锚、isMag 推断、分量/层表
// 规则、位移族曲线分流"这些各面板都要用的 q 查询套路收成一份共用实现，供
// 曲线（T1）与曲线提取（T2）等面板换源复用。全部只读：入参是查询接口 q
//（postbridge::PostCorpusQuery 薄壳），不碰旧数据结构 mPostDataBase。
// T1 三件签名按任务书 Interfaces 区一字不差；T2 位移族三件自 mPostCurve.cpp
// 搬移非复制（原名保留：isDisplacementFamily/compoIndexOf/displacementCurveValue）。
//
// 术语首现：q 的"文件帧"是结果文件里写死的帧（帧号恒为 1..frames().count()），
// "派生帧"是 GUI 里步序列/包络算出来的内存帧（帧号在文件帧号段之上单调发放，
// 删除只打墓碑、号不回收，所以派生帧号恒大于 frames().count()）。
#include "mpostwindow_global.h"

#include <QHash>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QVector>
#include <utility>
#include <vector>

namespace postbridge
{
	class PostCorpusQuery;
	struct FrameVariableMetadata;
}

namespace MxPostStruct
{
	struct Vec3;   // 位移族取值用（完整定义经 PostBridge 头链入，见 cpp）
}

namespace MIOFile
{
	class CurveKey;   // 位移族取值的组合键（分量/层/复部，PostCurveStruct.h）
}

namespace PostData
{
}

namespace PostWindow
{
	// 工况分组：caseName → 该工况的帧号表（组内升序；组间=升序帧遍历的首见序，
	// 与旧 mPostDataBase::getAllCaseNames 的去重顺序一致）。只收文件帧——
	// 派生帧按帧号上限过滤，对齐旧 getAllCaseNames 不枚举派生工况的口径。
	// q 无效（未导入/无桥会话）= 空 vector，调用方按无工况处理（fail-soft）。
	MPOSTWINDOW_EXPORT std::vector<std::pair<QString, std::vector<int>>>
		qCaseGroups(const postbridge::PostCorpusQuery& q);

	// 帧显示名。串规则逐字符复刻旧 mPostDataBase::getCaseFrameNames
	//（mPostDataBase.cpp:1179）："帧名 + \":Time = \" + 科学计数 3 位"。
	// 帧名 q 元数据不携带（q-quickstart 附录 A.1：db 那套帧显示串由 GUI 侧
	// 自持），本 helper 定义帧名=工况内 1 起序号——与旧链 mMxdbThread/
	// native/vtk 的 setCaseFrameName 序号规则一致，经典多文件链的标准文件名
	// 后缀（xxx_1.mxdb 取 "1"）在通常命名下同为工况内序号。帧不在任何工况组
	//（元数据缺工况名/派生帧）时帧名退化为帧号字符串；元数据缺失=空串。
	MPOSTWINDOW_EXPORT QString qFrameDisplayName(const postbridge::PostCorpusQuery& q, int frame);

	// 按名查帧变量条目：frames().metadata(frame)->variables 遍历，命中返回
	// 条目指针（指向 q 内部，随 q 的 shared_ptr 保活，勿跨 q 生命周期持有），
	// 未命中/帧无元数据/q 无效 = nullptr。分量/层/类型/复数字段（compoNames/
	// layerNames/varType/compoComplex）由调用方直读。
	MPOSTWINDOW_EXPORT const postbridge::FrameVariableMetadata*
		qVariableEntry(const postbridge::PostCorpusQuery& q, int frame, const QString& varName);

	// ===== 以下为 P4-b 中稳组 T2 提升的共享件（自 mPostCurve.cpp 搬移非复制，
	// 曲线/曲线提取两面板共用；注释随件搬） =====

	// 变量五口帧锚（生产路径）：首个含该变量的活跃帧条目（ids() 升序扫描）。
	// 旧 getVariableType/getVariableCompos/getVariableLayer/isVarCompoComplex 四口
	// 都是"全帧扫描、首帧命中"取数（mPostDataBase.cpp 逐口同构），本函数把同一
	// 帧锚口径收成一份。q 无效/未命中 = nullptr。
	MPOSTWINDOW_EXPORT const postbridge::FrameVariableMetadata*
		qFirstVariableEntry(const postbridge::PostCorpusQuery& q, const QString& varName);

	// "计算矢量模"判定复刻（MxProjector.cpp inferMagForVariable 同式）：q 元数据
	// 的 isMag 只携带文件原值，而 db 的 _isMag=原值||推断（搬运层复刻过推断）。
	// 分量表要追加 "Mag" 伪分量、复数判定有 isMag 特例，都在"推断生效后的
	// isMag"上判定，所以 GUI 侧要补这段推断。
	MPOSTWINDOW_EXPORT bool qInferMagGui(const postbridge::FrameVariableMetadata& v);

	// isMag 生效值 = 文件原值 || GUI 推断（对齐 db _isMag 口径）。
	MPOSTWINDOW_EXPORT bool qMagEffective(const postbridge::FrameVariableMetadata& v);

	// 分量表追加规则（对齐 db getVariableCompos :1305-:1320）：ElementNodalForce
	// 原样返回；isMag 生效且声学三变量（AcousticPress/AcousticPress_dB/
	// AcousticGPA）补 "Pressure"；其余 isMag 生效变量补 "Mag"。
	// baseCompos 传基础分量名表（元数据 compoNames 或曲线提取兜底合成的
	// C0..Cn），追加规则只看变量名与 isMag 生效值。
	MPOSTWINDOW_EXPORT QStringList qCompoNamesWithGuiRules(const QString& varName,
		const QStringList& baseCompos, bool magEffective);

	// 分量表：条目 compoNames + GUI 侧追加规则（规则见上）。
	MPOSTWINDOW_EXPORT QStringList qCompoNamesOf(const postbridge::FrameVariableMetadata& entry);

	// 分量显示名映射（2026-11-26 向量图"分量"批自 mPost3DResultPanel::componentDisplayText
	// 提升共享）：仅映射文件分量名 X/Y/Z（值层 gate 集）——柱系(1) X→R/Y→T/Z→Z、
	// 球系(2) X→R/Y→T/Z→P；Mag/Mises/Pressure 等其余名原样返回。coordType 口径=
	// 云图 currentCoordinateType（0=全局/直角，1=柱，2=球）。
	MPOSTWINDOW_EXPORT QString componentDisplayTextByCoordType(const QString& queryName, int coordType);

	// 层表：条目 layerNames 摊平、首见去重。旧口是集合并集（toSet().toList()
	// 序不定）——两侧内容一致、顺序可能不同（探针 known-diff：仅序差）。
	MPOSTWINDOW_EXPORT QStringList qLayerNamesOf(const postbridge::FrameVariableMetadata& entry);

	// "该分量按复数处理"判定（2026-11-25 派生工况全变量物化抽成共享件，显示链
	// 的复部下拉可用性与派生工况引擎的取值复部模式同用一条规则）：旧口特例
	//（mPostDataBase.cpp:1419）——isMag 生效且无逐分量复数表时整个变量按复数
	// 处理；否则按分量名查 compoComplex（查无=false）。
	MPOSTWINDOW_EXPORT bool qCompoComplexEffective(const postbridge::FrameVariableMetadata& entry,
		const QString& compo);

	// ===== 位移族曲线分流（P4-b 中稳组 T1 修复波立、T2 提升共享） =====
	// 口径核实（出处）：mxdb 位移段=每实体 6 标量 [R0 R1 R2 V0 V1 V2]（显式
	// v05+ 为 3 标量仅 R 部，MxdbReaderBase::readDisplacementValuesCommon），
	// 旧曲线链对位移变量无特判——经通用变量读把它读成 realValues=[R0,R1,R2]/
	// imagValues=[V0,V1,V2]（布局同构可直读），分量名=文件分量名系（实测
	// R0/R1/R2，PostCorpus.cpp 位移装载注释同观察）。q 的 valueAt 承载不了
	// 位移族（文档钉死），分流走 node(真实号).displacement(f)——它只发 R 部
	// Vec3，V 部（虚部）q 无口，复部按取值件注释折算。
	MPOSTWINDOW_EXPORT bool isDisplacementFamily(const QString& varName,
		const postbridge::FrameVariableMetadata* entry);

	// 元数据分量表按名查位（旧链 compoi=_compoNames.indexOf 同构，首见胜）。
	MPOSTWINDOW_EXPORT int compoIndexOf(const postbridge::FrameVariableMetadata& entry,
		const QString& compo);

	// 位移曲线一个组合键的取值：分量→R 部槽位（槽 0/1/2 对应 Vec3 x/y/z），
	// "Mag"/"Mag cos(wt+phase)" 伪分量=三槽合量（isMag 生效才供，旧链 guard
	// 同款）；复部按虚部恒 0 折算——虚部=0、幅值=|实值|、相位=atan2(0,re)
	// 折 0°/180°。ok=false 的情形（分量越位、非 isMag 变量要 Mag 合量）与
	// 旧链的判定相同，旧链同样不出值。known-diff：复数位移语料（V 部非零）的
	// 虚部/幅值/相位、Mag 合量曲线与旧链有差，探针如实红、白名单钉
	// （T1 报告 H 条）。
	MPOSTWINDOW_EXPORT bool displacementCurveValue(const postbridge::FrameVariableMetadata& entry,
		const MIOFile::CurveKey& ck, const MxPostStruct::Vec3& d, double& out);

	// ===== 以下为 P4-b 中稳组 T3 增（动画面板两块 _frameTimes 双镜像统一） =====

	// 帧时间表（q 侧派生）：frames().ids() 活跃帧逐帧取 metadata(f)->
	// timeOrFreqValue。元数据缺失的帧（未登记/墓碑）不进表——时间未知如实缺，
	// 不落 0 充数。q 无效 = 空表。替代旧链"序号 i+1 当帧号 + getFrameTime(i+1)"
	// 的填表式：号段有洞语料（删派生工况后）旧链会错位，本表按真实帧号如实。
	MPOSTWINDOW_EXPORT QMap<int, double> qFrameTimes(const postbridge::PostCorpusQuery& q);

	// 时间→最近帧号：原 mPostAnimationPanel/mPostGenerateAnimationPanel 两份
	// getClosestFrame 逐字镜像收成一份（首尾帧夹逼+全表最近邻，全等取首见，
	// 空表=-1）。帧时间表由调用方持有（两面板 _frameTimes 镜像继续存在，
	// 仅填充源统一为 qFrameTimes）。
	MPOSTWINDOW_EXPORT int qClosestFrame(const QMap<int, double>& frameTimes, double inputTime);

	// ===== 以下为 P4-b 收口批 G1 增（登记态读侧单源化） =====

	// 某帧当前登记的变量名（db 复合名格式：变量名与分量名都非空且分量名不含
	// 变量名时拼 "变量名 分量名"，否则裸变量名——expectedResultVarName 同规则）。
	// 读侧单源化换源件：q 就绪走 valueSelectionFor（q v1.5 登记态读回）逐字段
	// 取回再拼名；q 空（native/vtk 语料、201/202 旧格式单文件链）回落
	// db->getResultVarNameByFrameID 保行为。登记面与 db _resultVarNames 的同步
	// 依据：readCloudData 尾部成对双写（setComponeValues 与
	// registerPostBridgeValueSelection 同函数先后脚）、派生工况物化镜像同步登记
	// 值选择（mPostDerivedCaseEngine）。未登记帧两侧都出空串。db 侧"无名写入
	// 即抹名"的失效路径（标量运算等）在 corpus 登记面对应"空名覆盖登记"
	//（mPostScalarOperation 调用点同位补），读回拼名=空串，等值判定同样失配。
	// 说明：本件是共享头第一个带 db 参的调用（既有纪律"不碰 mPostDataBase"
	// 为纯 q 面而立；G1 读侧换源在 3D 结果/测量/强度报告三面板同形，db 回落
	// 收成一份共用，仍然只读）。
	MPOSTWINDOW_EXPORT QString qRegisteredResultVarName(const postbridge::PostCorpusQuery* q,
		int frame);

	// ===== 以下为 P4-b 收口批 X1 增（native/vtk 断供期的文件分类件） =====

	// VTK 系结果文件判定（.vtk/.vtp/.vtu/.vtm/.pvtp/.pvtu）——原
	// MIOFile::mIOVtkFile::isVtkFile 的后缀规则原样收拢。X1 断供窗口内导入入口
	// 只用它把 VTK 文件从多选里分类出来报"后续版本恢复"，不再建读取器；
	// W3/W4 恢复导入时分类继续走本件。
	bool isVtkResultFile(const QString& fileName);

	// 原生求解器结果文件判定（OP2/RST/RTH/ODB/H3D 后缀或 d3plot 主文件名）——
	// 原 MIOFile::mIONativeFile 家族后缀规则原样收拢，用途同上。
	bool isNativeResultFile(const QString& fileName);

	// ===== 以下为 X1 1c 增（面板身份换键·过渡折回） =====

	// 按名折回 db（manager 首命中——文件名/条目名任一相等取第一个；无当前视口
	// /未命中=空指针）。面板批换键（getPostDatabase 领取收敛）期间的共同过渡件：
	// 各文件的 db 直读回落（帧模型/旧值面）经此单点领取；1d 残链清扫后随 db 侧

	// 当前库折回（空参=manager 首库语义）。同上过渡件

	// 按 caseId 折回（manager 的 int 重载直转发；消费面=信号带 caseid 直查库的
	// 面板）。同上过渡件

	// ===== 以下为 Python 批量命令增（自 mPostCurveExtract::slot_drawClicked 抽出共享） =====
	// 时间历程曲线提取结果：names 为 id×组合键 首见序的曲线名表
	//（"Time-<变量>_<分量[-层]>-ID<号>"）；xValues 为全帧共享 X 序列（帧时间/
	// 频率）；yValues 名→Y 序列（帧缺失/值不在场的 id 不落点，序列可短于 X）；
	// varType 取首帧命中条目域（0 节点/1 单元）；displacementFamily 标记位移族
	//（值走 node().displacement(f) 分流，见下 isDisplacementFamily 注）。
	struct TimeHistoryResult
	{
		QStringList names;
		QVector<double> xValues;
		QHash<QString, QVector<double>> yValues;
		int varType = -1;
		bool displacementFamily = false;
	};

	// 时间历程曲线提取（q 即席读主体，原 mPostCurveExtract::slot_drawClicked 内联
	// 实现抽出——面板与 Python 批量命令 API_Curve_ExtractBatch 共用一条读值链）：
	// 帧循环 × 组合键，X=metadata(f)->timeOrFreqValue，Y=valueAt(f,...) 行按域键查
	//（节点域=真实号经 node().continuousId() 换连续号，单元域=真实单元号直用）；
	// 位移族例外走 node(真实号).displacement(f) 按分量槽折算（displacementCurveValue）。
	// ids=节点/单元真实号；帧锚定"该帧变量在场"（不在场=X/Y 都不落点）。
	// q 无效/变量查无=空结果（names 空），调用方按"曲线生成失败"处理。
	MPOSTWINDOW_EXPORT TimeHistoryResult extractTimeHistoryCurves(
		const postbridge::PostCorpusQuery& q, const QString& variable,
		const QList<int>& ids, const QList<MIOFile::CurveKey>& keys);

	// ===== 以下为 2026-11-26 增（结果语料的模型持有登记） =====

	// 把结果名登记到模型（导入完成/结果更新把结果名绑到模型视口之后调用，仅 GUI
	// 线程）：先替持有表里模型已不存在的旧持有补一次释放——会话恢复开始时直接清空
	// 全部旧模型，不经删除漏斗，没人替它们调 release，不补则它们的语料留到进程
	// 退出；再做本次登记。删除路径的释放在 mPostTreeView::slot_removePostModelTree
	//（MIOFile::releasePostResultsOfModel）。契约全文见 mIMxdbFileNewChain.h
	void bindPostResultToModel(const QString& postName, int modelDataID);
}
