// mPostBridgeAttach.h —— GUI 后处理显示链绑定渲染会话的单一分派口。
//
// X1 1d-D：MXR_POST_BRIDGE 开关拆——V2 成唯一路径。绑定=按名取桥会话登记表
// （findPostBridgeSession，新链导入完成时登记）直呼 REBUILD_PostRender::
// attachBridgeModel（会话真身=postbridge::PostCorpus，住 PostSourceBridge 仓
// 经 BasicData 安装树可见；V2 装载工厂，桥产物+值层直读）。无登记会话=false
// （沿旧 attachModel 空守卫口径）。幂等/换绑语义沿渲染侧入重载原样。
//
// 写回族（线性叠加/标量运算——结果写回值面 V2 无源）X1 起同走本助手绑定：
// 绑定 V2 出原图（运算值不可见=与 v2 现状逐位一致，G1 裁定①），写回值面
// 修复批另立任务在案。
#pragma once
#include "miofile_global.h"   // MIOFILE_EXPORT（跨模块符号导出）

#include "mxr/view/REBUILD_PostRender.h"   // 公开门面（PostDataRef 经其头链入）

#include <QHash>
#include <QList>
#include <QString>
#include <memory>

namespace postbridge
{
	class PostCorpus;   // 会话真身（完整定义见 BasicData 安装树 PostBridge/PostCorpus.h）
}

namespace MIOFile
{
	// 渲染会话绑定分派（语义见文件头注）。身份键=postName（后处理条目名，
	// 文件名/库名形态皆可——登记侧双键；空名=登记表首条）。
	MIOFILE_EXPORT bool attachPostModelDispatch(mxr::REBUILD_PostRender& render,
		const QString& postName, const QString& viewportName);

	// G1 c5 触发（R1 concern1 闭环）：值选择重登记（换变量）后失效渲染侧
	// V2 帧代理的值缓存。按库名枚举后处理视口逐个失效该帧代理（实现见 cpp）
	MIOFILE_EXPORT void invalidatePostRenderValueCaches(const QString& postName, int frame);

	// P3：当前渲染用户坐标系（PostWindow 消费端选择；名称+归一化定义一并登记）。
	// registerPostBridgeValueSelection 组装 ValueSelection 时按名消费：命中活跃
	// 定义 → coordinateSystem+内联几何随行（值层 MxValueSource 直角旋转/柱球逐
	// 节点基）；未命中 → 仅传名（值层回落文件坐标系目录，常为空目录→如实 error）。
	// GUI 侧在坐标系下拉选择/面板记录变更时经 hub::syncActiveCoordinateToBridge 同步。
	struct PostBridgeUserCoordinate
	{
		QString name;                    // 空=未激活（全局）
		int parameterization = 0;        // 0直角/1柱/2球
		double origin[3] = { 0, 0, 0 };
		double axes[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };   // 行主序、列=局部轴全局分量
		bool isValid() const { return !name.isEmpty(); }
	};
	MIOFILE_EXPORT void setActivePostBridgeUserCoordinate(const PostBridgeUserCoordinate& coord);
	MIOFILE_EXPORT const PostBridgeUserCoordinate& activePostBridgeUserCoordinate();

	// T7（2026-11-21 云图"使用跟踪坐标"向量图批）：按帧取"跟踪覆写后的用户系
	// 定义"——GUI 即席消费面（向量图不登记值选择、自取当帧随动定义旋场）。
	// def=活跃用户系（名与 csName 匹配才生效）；trackCoord=false=原样返回活跃
	// 定义（静态系口径），true=经 corpus effectiveUserCoordinate 走与云图登记
	// 链同款 Kabsch 拟合（帧缓存共享，零重复计算）。无登记会话/名不匹配/def
	// 未激活 = 活跃定义原样返回（isValid()=false 时调用方门内跳过旋转）
	MIOFILE_EXPORT PostBridgeUserCoordinate qEffectiveUserCoordinate(
		const QString& postName, int frameId, const QString& csName,
		bool trackCoord, const QList<int>& trackNodeIds);
	// V2 值选择登记（readCloudData 家族落值后调用）：把 GUI 本次读取的
	// 帧/变量/分量/层/复部登记到该库的桥会话（setResultVariable——V2 值层
	// 懒装载的查询条件）。T3b（P4-b 稳定组）起恒化：不再看 MXR_POST_BRIDGE
	// 开关，只要"会话在登记表"就登记——已迁面板从 q 取值，缺省环境若不登记，
	// q.value() 恒空、面板值族功能必失败（因果详见 cpp 注释）。
	// 无登记会话（旧库等未走新链导入、会话构建失败）仍静默 no-op，db 旧值
	// 面照常可用。坐标系列（9 参 global/local）当前真实调用恒 Global/空
	//（T5 侦察），按全局登记；局部系旋转值 V2 侧暂不支持。
	// X1 1c 起身份键=postName。
	// useCornerData（2026-11-21 云图"使用角点数据"）：登记携带角点态——值层
	// valuesFor 走 elementNodeQuery 双层口、frameResultType 报 2；GUI 门控保证
	// 仅角点变量（Stress(N)/Strain(N)）置位
	// trackCoord/trackNodeIds（2026-11-21 云图"使用跟踪坐标"）：登记携带跟踪
	// 态——值层 valuesFor 装载前按节点集（空=全模型）做 Kabsch 刚体拟合，覆写
	// 随动系 origin/axes（仅直角内联定义生效，柱/球/拟合失败 fail-soft 回静态
	// 系，见 PostCorpus.h ValueSelection 注）。GUI 门控保证仅自定义直角系置位
	// planish（2026-11-25 云图"简单磨平"）：登记携带磨平态——单元域登记（varType
	// ==1）时值层 valuesFor 把单元值平均到节点、frameResultType 报 0（渲染走节点
	// 插值）；GUI 仅在磨平方式≠"无"时置位。与角点态同开时值层按角点态优先
	MIOFILE_EXPORT void registerPostBridgeValueSelection(const QString& postName,
		int frameId, const QString& var, const QString& compo, const QString& layer,
		const QString& complexPart, int varType,
		const QString& coordinateName = QString("Global"),   // P3：坐标系名（Global/空=不旋转）
		bool useCornerData = false,
		bool trackCoord = false,
		const QList<int>& trackNodeIds = QList<int>(),   // 连续节点号（空=全模型）
		bool planish = false);

	// T3b 值登记观察口（永久检测点，MxdbShadowDriver T8 行消费）：走生产路径
	// registerPostBridgeValueSelection 登记一个可装载的普通结果变量，再经
	// findPostCorpusQuery 发放面取 q 读该帧值表。返回值行数（0=未观察到值：
	// 无会话/无可装载变量/登记或装载链断）。供冒烟驱动验证"缺省环境值登记
	// 也生效、q.value() 非空"；非 GUI 运行期消费面，面板不得调用。
	// X1 1c 起身份键=postName。
	MIOFILE_EXPORT int postBridgeValueProbe(const QString& postName);

	// 派生工况镜像登记取会话（批0 F1 修复波）：引擎把派生工况物化进 db 的同时，
	// 要把同一份数据镜像登记进 PostCorpus——V2 渲染链只从 corpus 取数，corpus
	// 不认识派生帧时，v2 视口切到派生工况看到的是空白。本助手判活三条件：
	// v2 开关（MXR_POST_BRIDGE）打开、该名在登记表里有桥会话（走了新链导入）、
	// manager 能按名折回 db（1c 过渡，镜像登记的前提=引擎已把数据写进 db；
	// 1d session-only 后物化目标本身换 corpus，本面随批收敛）。注意 T3b 起值
	// 登记 registerPostBridgeValueSelection 已恒化（摘了 v2 开关条件），本面
	// 刻意保留开关条件不动——消费方是活跃组的 v2 渲染派生帧，稳定组面板不查
	// 派生帧，恒化镜像=缺省环境物化多付一份内存语料而无人消费（因果详见 cpp
	// 注释）。任一条件不满足返回 nullptr，调用方跳过镜像即可——db 侧的写不受
	// 任何影响（db 写保持不动活到终批：未迁面板仍消费 db 侧）。返回的是会话
	// 真身 postbridge::PostCorpus 的强引用；调用方要调它的方法须自行 include
	// "PostBridge/PostCorpus.h"（本头只前向声明，保持轻依赖）。
	// X1 1c 起身份键=postName。
	MIOFILE_EXPORT std::shared_ptr<postbridge::PostCorpus>
		postBridgeCorpusOf(const QString& postName);

	// P4-b 收口批 G2：单元节点双层值表换源件——旧
	// getEleNodeResultDataByFrameID 的 q 对等读，mPost3DResult 拾取值标签
	//（showValue/eraseValue）与 mSelectInfoWindow 选择信息表（flag==2 门）
	// 三处消费共用。行为：q 就绪且该帧登记的值选择可服务（layer/complexPart
	// 空——flag==2 单元面值链 readCloudData 四参重载登记时两者恒空）时，走
	// q v1.6 elementNodeAt 按登记的变量/分量整帧双层读（角点语料，值与旧链
	// 写入 db 的表同源同算式）；其余情形（q 空/未登记/非角点变量/派生帧/读
	// 失败/登记带层或复部）经 manager 按名折回 db 读旧表（1c 过渡回落），与
	// 换源前逐位一致。名查无会话且折回不中=空表（旧口对空 db 不可调用，
	// 调用方本就先判空）。X1 1c 起身份键=postName。
	MIOFILE_EXPORT QHash<int, QHash<int, double>> qEleNodeResultDataByFrameID(
		const QString& postName, int frame);

	// 云图"使用角点数据"能力探测（2026-11-21 门控增）：该帧该变量的值源能否
	// 双层读（q elementNodeCapable 结构半边，零文件 IO）——mxdb=角点变量名集
	//（Stress(N)/Strain(N)），native=element_nodal 显式映射场。q 空/帧越界/
	// 派生帧=false。复选可用性门与读参（cornerActive）共用，名字集单一来源在
	// PSB（GUI 不再自带名单）
	MIOFILE_EXPORT bool qElementNodeCapable(const QString& postName, int frame,
		const QString& var);

	// P4-b X0：单元级显隐写族分派。旧链这族写 db（setEleVisual/setAllEleShow/
	// setEleReserveShow，落在 cell_info.is_show 加视口名簿记）；V2 会话改写渲染
	// 编辑口 IPostPartStateEditor（状态由各帧渲染代理自持，R2 落地），写完由
	// 调用方原有的 ImportOperate/UpdateMinMax 刷新链触发重绘。两类口径对应旧链
	// 两级调用：
	//   库级（setPostEleVisualDispatch/setPostAllEleShowDispatch/
	//     setPostEleReserveShowDispatch）= 旧 postDB->xxx
	//     ——db 侧会遍历 _modelDatabase 全帧同写；V2 侧 2026-11-23 起等价做法=
	//     按库名枚举消费该库的全部后处理视口，走各视口会话的单元显隐权威账本
	//     三路（账本落账+全部在册代理扇出+新装帧构造期重放，REBUILD_PostRender
	//     setElementsVisible/setAllElementsShown/setElementsReserveShown）——
	//     显隐跨帧保持且晚物化帧（未装载/被驻留预算逐出后重装）不再全显复活
	//    （用户实测"隐藏其他→下一帧模型恢复"的根治；帧域天然含派生帧号段，
	//     构造期重放不依赖帧号枚举）。
	//   帧级（setPostFrameXxx 口）= 旧 modelData->xxx（单帧模型直写；失效单元
	//     复位套路走这级）；V2 侧写各视口该帧号的帧代理。反选（ReserveShow）
	//     2026-11-23 拍板改走库级口（见 setPostEleReserveShowDispatch），
	//     帧级反选口保留但当前无 GUI 消费。帧级写不入账本：该帧被驻留预算
	//     逐出重装后随代理全显态一起消失=单帧语义自然结果。
	// 帧表里没有的帧号说明该帧代理还没物化（从未显示过或尚未装载）——库级口
	// 经账本+构造期重放覆盖此类帧（2026-11-23 起，与旧链全帧同写重新对齐）；
	// 帧级口仍跳过不写。viewportName 只有旧链回落分支消费（视口簿记
	// _viewEleDatamap 的键）；V2 分支状态按视口自持，簿记层随 db 单一副本消解。
	// X1 1c 起身份键=postName（V2 分支按名枚举视口+名键取会话；旧链回落经
	// manager 折回 db）。
	MIOFILE_EXPORT void setPostEleVisualDispatch(const QString& postName,
		const QString& viewportName, int partId, const QList<int>& eleIds, bool visible);
	MIOFILE_EXPORT void setPostAllEleShowDispatch(const QString& postName,
		const QString& viewportName);
	// 2026-11-23 反转显示修复新增的库级口：反选=补集翻转，库级账本三路口径
	//（与上面两库级口同款，见族注释）。拍板缘由：GUI 反转显示原走帧级口只写
	// 当前帧，播放动画换到其他帧（各帧状态自持、全显）后视觉失效；反转显示
	// 与"隐藏其他"的全隐中间步改走本口，与隐藏当前/显示全部拉齐库级口径。
	MIOFILE_EXPORT void setPostEleReserveShowDispatch(const QString& postName,
		const QString& viewportName);
	MIOFILE_EXPORT void setPostFrameEleVisualDispatch(const QString& postName,
		const QString& viewportName, int frame, int partId, int eleId, bool visible);
	MIOFILE_EXPORT void setPostFrameAllEleShowDispatch(const QString& postName,
		const QString& viewportName, int frame);
	MIOFILE_EXPORT void setPostFrameEleReserveShowDispatch(const QString& postName,
		const QString& viewportName, int frame);

	// X0 分派模式判读：本库的显隐写族是否走 V2 编辑口（判据与写族分派同一
	// 个 postBridgeCorpusOf 三条件，保证门侧判读与实际写径永远同侧）。消费面是
	// 调用方的"是否需要恢复/全显"判定门——例如树视图按 db 掩码数决定要不要补
	// 一次全显，V2 态这族写不再落 db、db 掩码恒为零，旧门会漏判；门侧加本判读
	// 后在 V2 态恒走恢复分支即可（写口幂等，没有隐藏单元时等于空操作）。
	// X1 1c 起身份键=postName。
	MIOFILE_EXPORT bool postBridgeElementEditsV2(const QString& postName);
}
