#pragma once
#pragma execution_character_set("utf-8")

// =============================================================================
// 曲线模块 - 三维数据查询截面核心（CurveCore，纯逻辑无 GUI 依赖，R53/T53-1 建；
// R55/T55-1 扩方程截取与点列表截取）
//
// 三维数据查询页（mSectionQuery3DPage）截面查询的算法单一实现：输入一条网格
// 类三维曲线的三列数组（x/y/z 等长，行主序摊平）+网格行列数（rows*cols）+
// 截面条目 mSectionEntry，输出切片三数组，供页面接线与画布切割线/路径折线
// 覆盖层消费；无 GUI 依赖，可离屏单测（workspace tools/sectionquerytest）。
//
// 语义对齐 HyperGraph 2024 Data Query 面板截面行为（需求
// 20261118-三维数据查询页切割面与截面曲线接入.md；CurveReadMe §5.13.1 R53
// 条；20261118 用户拍板"仅阶次截取"——HG 原生 Order 型需 Input/Time 源向量，
// 本项目网格数据无阶次分析概念，"阶次截取"落地为**按 X 坐标值截取**）：
//   - 张量网格装配口径（mDefine3DCurveDlg 装配注释为准，"从文件新建三维图"
//     弹窗同口径）：xs[r*cols+c]=X 轴第 c 值、ys[r*cols+c]=Y 轴第 r 值、
//     zs 行主序（行=Y 纵轴、列=X 横轴）；rows*cols==点数 才是规则网格。
//   - 解析列 resolveColumn(v,tol)：列代表值=该列**全部有限点** X 均值（列内
//     无有限点=NaN 不达标），取与 v 差绝对值**最小且 ≤tol** 的列；并列取
//     列下标最小者；无达标列返回 -1。rows/cols 无效（rows*cols≠点数或任一
//     为 0）恒 -1（条带退化 rows=0 与曲线类型 1 由调用方按 isUsableGrid
//     过滤，本层再防御一道）。
//   - 切片装配 assembleSlice：按解析列依**行下标序**装配切片三数组（该列自
//     上而下的点序=截面点序，对齐 HG 切割线自上而下）；保留全部行（非有限
//     点=断口，既有 NaN 断口渲染口径——引擎破洞渲染/折线分段断开），坐标
//     取各点实值（不插值不清洗）。
//   - 截面条目 mSectionEntry=视图态数据面（{类型,截取值,容差,勾选激活态,
//     方程表达式,点集}，不含 GUI 类型）：页面为唯一编辑者经工厂
//     setSections(chartId,sections) 分桶下发（广播+持久分桶+新视图回放），不进
//     命令栈、不写文档、不序列化。R55 类型扩展（0 阶次/1 方程/2 点列表）：
//     类型是每截面项属性，各类型字段集并存（切类型不丢已录参数），解析按
//     type 分流（assembleEntrySlice 统一入口）。
//   - 方程截取（R55，对齐 HG Type=Equation）：X(t)/Y(t) 参数曲线在网格 XY
//     平面沿线取样——t∈[0,1] 均匀 201 点，表达式经自研求值引擎
//     mCurveExpressionEvaluator::evaluate 一元求值（**变量绑定口径探查留痕
//     （T55-1 评审记录）**：自研引擎一元求值唯一自由变量为 "x"（2D 数学页/
//     evaluateGrid "x"+"y" 既有约定），方程参数变量沿用 "x"——t 采样序列经
//     xSamples 喂入，X/Y 表达式写作 f(x)，空 refs=纯参数表达式（含曲线引用
//     p1w1c1.y 直接报"引用向量无数据"，方程截取不开放曲线引用）；路径点依序
//     取最近列（按 px 对列代表值）/最近行（按 py 对行代表值）→ 网格 Z（最近
//     者胜，无容差，HG 原生即最近邻口径）；非有限（求值断口/网格断口）→
//     断口分段；可用判据=有限样本≥2。
//   - 点列表截取（R55，对齐 HG Type=Point List）：依序过点折线，段间按网格
//     分辨率补采样（步数=两端点最近格行列距最大值）取最近网格 Z，用户点处
//     Z 取用户输入值（需求拍板口径）；重复点（与前一点 X/Y 全等）合并；
//     非有限→断口；有效点数（去重后）<2 → 不可用。
//   - 非有限防御与 mPointSeekCore 同款（qIsFinite 口径：NaN/±inf 任一即
//     断口点，不参与均值统计/行序装配保留原值）。
// 精度约定：算法全程 double 域（qIsFinite/直接比较，差值不经 abs 容差化——
//   "恰等于容差"按 ≤ 精确判定达标）；消费方（切片曲线 setSeriesData/'f',4
//   格式化）同为 double 口径。
// =============================================================================

#include "../PostCurveGlobal.h"

//QT
#include <QVector>
#include <QString>

namespace PostCurve
{
	//截面条目（视图态，数据面不含 GUI 类型）：页面为唯一编辑者，变更统一经
	//工厂 setSections(chartId,sections) 下发；勾选激活态=画布切割线（路径折线）
	//绘制与创建截面曲线的参与判据。R55 起类型是每截面项属性：0 阶次消费
	//{value,tolerance}、1 方程消费{eqX,eqY}、2 点列表消费{points}——各类型
	//字段集并存（切换类型不丢已录参数，重编辑随动）
	struct POSTCURVE_EXPORT mSectionEntry
	{
		//截取类型（R55）：0 阶次（R53 按 X 坐标值±容差取列，出厂默认保持
		//R53 口径）/1 方程（XY 平面参数曲线 X(t)/Y(t) 沿线取样）/2 点列表
		//（过点折线取样）
		enum Type
		{
			kOrder = 0,
			kEquation = 1,
			kPointList = 2,
		};

		//点列表点（R55）：px/py=网格 XY 平面路径点、pz=用户输入 Z（切片装配
		//时用户点处直接取用，段间才取最近网格 Z——需求拍板口径）
		struct PathPoint
		{
			double px = 0.0;
			double py = 0.0;
			double pz = 0.0;
			bool operator==(const PathPoint& o) const
			{
				return px == o.px && py == o.py && pz == o.pz;
			}
			bool operator!=(const PathPoint& o) const { return !(*this == o); }
		};

		int type = kOrder;        //截取类型（kOrder/kEquation/kPointList）
		double value = 0.0;       //截取值 v（阶次截取=按 X 坐标值截取）
		double tolerance = 0.15;  //容差 tol（列代表值与 v 差绝对值的达标上限）
		bool active = true;       //勾选激活态（默认勾选=新增即激活）
		QString eqX;              //方程截取 X(t) 表达式（自由变量 x=参数 t∈[0,1]）
		QString eqY;              //方程截取 Y(t) 表达式（同上）
		QVector<PathPoint> points;   //点列表点集（依序过点折线）

		mSectionEntry() = default;
		//R53 兼容构造（阶次项；type 缺省 kOrder——R53 探针/页面既有调用点零改动）
		mSectionEntry(double v, double tol, bool on)
			: value(v), tolerance(tol), active(on) {}
		bool operator==(const mSectionEntry& o) const
		{
			return type == o.type && value == o.value && tolerance == o.tolerance
				&& active == o.active && eqX == o.eqX && eqY == o.eqY
				&& points == o.points;
		}
		bool operator!=(const mSectionEntry& o) const { return !(*this == o); }
	};

	class POSTCURVE_EXPORT mSectionQueryCore
	{
	public:
		//点数（三列等长口径的最小值；三列空/不齐时以最短列为准，越界安全，
		//mPointSeekCore::pointCount 同款防御）
		static int pointCount(const QVector<double>& xs, const QVector<double>& ys,
			const QVector<double>& zs);

		//网格类曲线可用性（页面收集/覆盖层绘制/创建切片共用单一判据）：
		//plot3dType∈{0 瀑布,2 曲面,3 柱状} 且 rows>0/cols>0 且
		//rows*cols==点数（三列最短防御）。曲线类型 1 与条带退化 rows=0 者不可用
		static bool isUsableGrid(int plot3dType, int rows, int cols,
			const QVector<double>& xs, const QVector<double>& ys,
			const QVector<double>& zs);

		//列代表值：第 col 列全部有限点 X 均值（xs[r*cols+col] 逐行统计，非有限
		//点不入统计）；列内无有限点返回 NaN（不达标）。rows/cols 无效或 col
		//越界返回 NaN
		static double columnRepresentativeX(int rows, int cols,
			const QVector<double>& xs, const QVector<double>& ys,
			const QVector<double>& zs, int col);

		//解析列（截面→网格列的单一映射）：rows/cols 无效（rows*cols≠点数或
		//任一为 0）恒 -1；逐列代表值与 v 差绝对值最小且 ≤tol 者胜出（tol<0
		//或非有限恒 -1；并列取列下标最小者=首个达标最小差）；无达标列返回 -1
		static int resolveColumn(int rows, int cols,
			const QVector<double>& xs, const QVector<double>& ys,
			const QVector<double>& zs, double v, double tol);

		//切片装配：按解析列 col 依行下标序装配切片三数组（该列自上而下点序；
		//保留全部行——非有限点=断口，坐标取各点实值）。rows/cols 无效或 col
		//越界输出空数组（防御不崩）
		static void assembleSlice(int rows, int cols,
			const QVector<double>& xs, const QVector<double>& ys,
			const QVector<double>& zs, int col,
			QVector<double>& outX, QVector<double>& outY, QVector<double>& outZ);

		//--- 路径类截取（R55，方程/点列表；详见文件头数学口径） ---

		//方程路径取样：t∈[0,1] 均匀 kEquationPathSamples 点，eqX/eqY 经自研
		//引擎一元求值（自由变量 x=参数 t，空 refs=纯参数表达式，含曲线引用
		//报错）。任一表达式为空/求值失败 → false + 中文 errMsg（outPx/outPy
		//清空）；成功时两数组等长（逐值 ±inf 已由引擎清洗为 NaN 断口，数学域
		//NaN 保留）
		static bool sampleEquationPath(const QString& eqX, const QString& eqY,
			QVector<double>& outPx, QVector<double>& outPy, QString& errMsg);

		//路径切片装配（方程截取后半段，亦可直喂外部路径点）：路径点依序取
		//最近列（按 px 对列代表值）/最近行（按 py 对行代表值）→ 网格 Z（最近
		//者胜无容差；并列取下标最小）。输出 per-point (outX,outY,outZ)=
		//（px,py,取样 Z）三等长数组——供页面按横/纵坐标 combo 取分量（X=路径
		//px/Y=路径 py/Z=取样值）；非有限路径点/对应网格 Z 非有限 → 该点
		//outZ=NaN 断口（outX/outY 保留原值）；有限样本<2 → false + 中文
		//errMsg（输出清空）；网格无效同样 false
		static bool assemblePathSlice(int rows, int cols,
			const QVector<double>& xs, const QVector<double>& ys,
			const QVector<double>& zs,
			const QVector<double>& pathX, const QVector<double>& pathY,
			QVector<double>& outX, QVector<double>& outY, QVector<double>& outZ,
			QString& errMsg);

		//点列表切片装配：去重（与前一点 px/py 全等者合并，NaN 恒不等不合并）
		//后有效点数<2 → false + 中文 errMsg；依序过点折线装配——用户点处
		//outZ=用户输入 pz、段间按网格分辨率补采样（步数=两端点最近格行列距
		//最大值；端点不可解析时退化为直连）取最近网格 Z；非有限分量点=断口
		//（outZ=NaN，坐标保留原值）；有限样本<2 → false + errMsg（输出清空）
		static bool assemblePointListSlice(int rows, int cols,
			const QVector<double>& xs, const QVector<double>& ys,
			const QVector<double>& zs,
			const QVector<mSectionEntry::PathPoint>& pts,
			QVector<double>& outX, QVector<double>& outY, QVector<double>& outZ,
			QString& errMsg);

		//统一入口（页面新增判据/画布覆盖层/创建链共用单一实现）：按条目类型
		//解析切片——kOrder=resolveColumn+assembleSlice；kEquation=
		//sampleEquationPath+assemblePathSlice；kPointList=assemblePointListSlice。
		//失败返回 false + 中文 err（errMsg 可空指针，默认 nullptr 兼容仅判
		//成败的调用方），输出三数组清空
		static bool assembleEntrySlice(const mSectionEntry& entry, int rows, int cols,
			const QVector<double>& xs, const QVector<double>& ys,
			const QVector<double>& zs,
			QVector<double>& outX, QVector<double>& outY, QVector<double>& outZ,
			QString* errMsg = nullptr);

		//方程路径取样点数常量（HG 教程口径 t∈[0,1] 均匀 201 点）
		static const int kEquationPathSamples = 201;

	private:
		mSectionQueryCore() = delete;   //静态工具类，不可实例化（mPointSeekCore 同款）

		//rows/cols 网格口径有效性：rows>0/cols>0 且 rows*cols==点数（三列最短
		//防御；resolveColumn/assembleSlice/columnRepresentativeX 共用）
		static bool validGrid(int rows, int cols, const QVector<double>& xs,
			const QVector<double>& ys, const QVector<double>& zs);

		//行代表值：第 row 行全部有限点 Y 均值（columnRepresentativeX 行维度
		//镜像，口径同款——非有限点不入统计/行内无有限点=NaN；路径最近邻解析
		//"最近行"判据用）
		static double rowRepresentativeY(int rows, int cols,
			const QVector<double>& xs, const QVector<double>& ys,
			const QVector<double>& zs, int row);
	};
}
