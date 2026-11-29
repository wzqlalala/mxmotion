#pragma once
//解决中文乱码
#pragma execution_character_set("utf-8")

#include "mpostwindow_global.h"

#include <QString>
#include <QVector>

namespace PostData
{
	class mPostDataBase;
	struct Compones;
}

namespace PostWindow
{
	/*
	* 统一取值请求（按需读取"帧×变量×分量"的完整参数面）：
	* 四条读取链路（OP2 等原生/VTK/老格式 mxdb/新格式 mxdb）的调用差异全部收敛到这里，
	* 调用方不再手写格式分支。coordinateName/userCoord 仅老格式 mxdb 消费（现行调用点
	* 恒 "Global"/空，字段保留对齐 readCloudData 形参面）；flattenStress 走磨平应力
	* 读取（readFlattenStress）；var=="ElementNodalForce" 的老格式 4 参特判由 provider 内部处理。
	*/
	struct ValueRequest
	{
		int frame = 0;                     //帧号
		QString var;                       //变量名
		QString compo;                     //分量名
		QString layer;                     //层名（空=跨层平均）
		QString complexMode;               //复数模式（实部/虚部/幅值/相位，空=非复数）
		QString coordinateName = QStringLiteral("Global");  //坐标系名（仅老格式 mxdb）
		QVector<double> userCoord;         //自定义坐标系参数（现行恒空）
		bool flattenStress = false;        //磨平应力读取
	};

	/*
	* 后处理按需取值统一接口（分发点收敛的适配层）：四种格式各一个适配器，工厂
	* valueProviderFor 按现行判定序（native→vtk→老mxdb→新mxdb）解析。
	* 两种取值形态（对应原两类调用点，语义差异是历史契约，迁移时逐点保持）：
	*  - publish：读数并写库（setComponeValues 发布链），云图/动画用——会覆盖
	*    "最后一次发布"云图态，消费方依赖 getComponeValues 回取；
	*  - fetch：只出参不污染云图当前显示态，查询/变形/自动测试用——native/VTK 无出参
	*    形态，实现为发布后回取快照（与原查询面板口径一致）；mxdb 两系走各自的出参重载。
	* reader 生命周期：全部经 mPost3DResultPanel 的池/注册表取（native/vtk 常驻注册表、
	* mxdb 双池），provider 本身轻量，调用方即建即毁。
	*/
	class MPOSTWINDOW_EXPORT IPostValueProvider
	{
	public:
		virtual ~IPostValueProvider() = default;

		//来源格式标识：调用方按历史契约选择失败策略（native/vtk 读失败=中止当前
		//流程[云图重绘 return/动画 return false]，mxdb 失败=报告后继续），不参与取值逻辑
		enum class SourceKind { Native, Vtk, MxdbLegacy, MxdbNew };
		virtual SourceKind sourceKind() const = 0;

		/*
		* fetch 键域选项（键域归一出口）：fetch 出参节点位（flag==0）键域现状——
		* native/vtk/老格式 mxdb=连续节点id、新格式 mxdb=真实id（readNewFormatScalarValues
		* 以 val.entityId 入键），单元位（flag!=0）四链路均为真实单元id。适配器只在
		* "源键域≠目标域"时换算节点位键（防对已是目标域的键二次映射——真实id 与连续id
		* 数值重叠时会错换），映射缺失的键保留原值；非 AsIs 时同时按位形回填
		* isNodeFace=（flag==0），消费方不再需要 per-格式补丁：
		*  - AsIs：默认，各链路现行键域原样出参，既有调用零变化；
		*  - RealId：节点位键归一真实节点id（连续id 源经帧模型 ids 表换算）；
		*  - ContinuousId：节点位键归一连续节点id（真实id 源经 nodeidmap 反查），
		*    与位移哈希/矢量哈希同域（变形/矢量图按变量取场）。
		*/
		enum class KeyDomain { AsIs, RealId, ContinuousId };

		//发布式：读数写库+登记最值（失败返回 false，不产生部分写入保证由各 reader 自带）
		virtual bool publish(const ValueRequest& req) = 0;

		//出参式：只填 out 不改云图当前显示态；keys 选节点位键域（默认 AsIs=现行口径）
		virtual bool fetch(const ValueRequest& req, PostData::Compones& out,
			KeyDomain keys = KeyDomain::AsIs) = 0;
	};

	/*
	* 按结果库解析取值 provider：native 注册表 → vtk 注册表 → getDataFlag()（老格式）
	* → 新格式兜底；库为空返回 nullptr。判定序与各面板现行分发一致（slot_showCloud 口径）。
	* 返回裸指针归调用方所有（即 new 即 delete，无父对象）
	*/
	MPOSTWINDOW_EXPORT IPostValueProvider* valueProviderFor(PostData::mPostDataBase* postDB);
}
