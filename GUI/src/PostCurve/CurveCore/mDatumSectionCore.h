#pragma once
#pragma execution_character_set("utf-8")

// =============================================================================
// 曲线模块 - 三维基准页平面切割核心（CurveCore，纯逻辑无 GUI 依赖，R60/T60-1 建；
// R61/T61-1 扩网格法向 Z 等值线提取与贪心最近邻链）
//
// 三维基准页「创建截面曲线」（R60）的算法单一实现：勾选的基准面（轴对齐平面,
// 法向 X/Y/Z + 该轴坐标，数据面 CurveDatumPlane3DData——normalAxis 0=X/1=Y/2=Z，
// 平面位置取法向轴对应坐标）切割当前三维图内容生成 2D 截面曲线。核心层先行、
// 页面接线 T60-2/T61-2。四路切割能力：
//   1. 三维曲线平面交点 intersectCurvePlane（任意法向）：输入一条三维曲线的
//      三列数组（顶点序）+法向轴+平面位置，逐相邻点对线性插值求交，输出交点
//      三坐标数组（按源曲线段序），供页面按横/纵坐标下拉取分量；
//   2. 网格最近列/行切片 assembleGridSlice（法向 X/Y）：网格类三维曲线按最近
//      列/行装配切片三数组，装配后末段统一接贪心最近邻链（R61 拍板，见下）
//      ——法向 Z 走等值线提取 extractContourPoints（R61 新增，本函数对法向 Z
//      维持 false+中文 errMsg，页面按轴分流调用）。
//   3. 网格法向 Z 等值线提取 extractContourPoints（R61/T61-1 新增）：网格类
//      三维曲线按等值高度 pos（=基准面法向 Z 坐标）做 marching squares 逐
//      cell 提取等值线交点，输出**散点集**（完整环与边界不完整弧同为散点，
//      不聚合成环），供页面接链后出 2D 截面曲线（R64 起接
//      chainPointsByColumnScan；对齐 HG：峰顶下方切
//      出完整菱形环、靠近峰顶/网格边缘切出不完整菱形弧段）。
//   4. 贪心最近邻链 chainPointsByNearestY（R61/T61-1 新增）：散点三数组统一
//      连接成一条 2D 曲线点序（拍板口径见数学口径段），等值线散点与网格
//      切片点序共用同一实现。
//   5. X 主序列扫描链 chainPointsByColumnScan（R64/T64-1 新增）：散点按 X
//      升序为主键、Y 升序为次键稳定排序成一条 2D 曲线点序——等值线散点的
//      连接口径（对标 HG Y-X 图逐列竖线）；chainPointsByNearestY 自 R64 起
//      仅余网格法向 X/Y 切片链消费。
// 无 GUI 依赖，可离屏单测（workspace tools/datumsctiontest）。
//
// 需求出处：20261120-三维基准页单选基准与平面创建截面曲线.md（R60）；
//   20261120-R61-网格法向Z等值线切割与点云贪心最近邻连接.md（R61，四项拍板：
//   ①网格法向 Z 补齐（marching squares 等值线）；②只出 2D 曲线不做 3D 点云
//   显示；③贪心最近邻链（起点=同法向坐标组 Y 最小，每步跳 Y 最近，Y 并列比
//   X，单链链完）；④三维曲线逐源曲线各自连线维持不变）。
//   20261123-R64-截面曲线按X主序列扫描连接对齐HG.md（R64：等值线散点连接改
//   X 主序链；口径由项目经理依离线复现证据拟定，待用户实机确认）。
//   截面/切片装配口径
//   与 mSectionQueryCore（R53/R55 数据查询截面核心）同源。
//
// 数学口径：
//   - 曲线平面交点（自洽口径，断言覆盖）：逐相邻点对 (p1,p2) 取法向分量差
//     d1=coord(p1)-pos、d2=coord(p2)-pos；段任一端点任一分量非有限（NaN/±inf）
//     → 整段跳过（qIsFinite 口径，mSectionQueryCore 同款）。交点产出三规则：
//       a. 起点：d1==0 → p1 计为交点（顶点恰在平面上随其后段产出）；
//       b. 终点：d1!=0 且 d2==0 → p2 计为交点（末顶点恰在平面上无后段触发，
//          由前段产出；段间共享顶点被前后两段双计，交给去重口径收敛）；
//       c. 穿越：d1!=0 且 d2!=0 且 d1*d2<0 → t=d1/(d1-d2)∈(0,1) 插值出交点
//          （交点三坐标全部线性插值，不取整不清洗）。
//     相切（d1 与 d2 同号，含同侧不穿越）不产点；单点曲线（点数<2）无相邻
//     点对 → 空输出。去重口径=相邻交点三坐标分量全等（==精确比较）者只保留
//     首个——端点恰在平面上的共享段（前段按终点规则+后段按起点规则产出同一
//     顶点，相邻全等去重为一）。
//   - 网格切片口径与 mSectionQueryCore 行/列代表值**同源，勿双头维护**：列
//     代表值=该列全部有限点 X 均值（直接复用 mSectionQueryCore::
//     columnRepresentativeX，public）；行代表值=该行全部有限点 Y 均值
//     （mSectionQueryCore::rowRepresentativeY 为 private——不修改既有文件，
//     本类私有镜像实现同口径：非有限点不入统计/行内无有限点=NaN 不达标）。
//     最近列/行解析=代表值与 pos 差绝对值最小者胜（"最近者胜"无容差上限，
//     R55 路径最近邻先例），并列取下标小者（严格小于才替换=首个达标最小差
//     保留），代表值全非有限（全 NaN 列/行）不参与、无可用者 false。装配：
//     法向 X 复用 mSectionQueryCore::assembleSlice（按列依行下标序，保留非
//     有限断口原值）；法向 Y 按行依列下标序装配该行三数组（行维度镜像，同样
//     保留非有限断口原值，坐标取各点实值不插值不清洗）。网格有效性复用
//     mSectionQueryCore::isUsableGrid（plot3dType 0/2/3 且 rows*cols==点数，
//     三列最短防御）。
//   - 法向轴编码 0=X/1=Y/2=Z（与 CurveDatumPlane3DData::normalAxis 一致）；
//     网格 Z 值无列/行天然分组语义，法向 Z 不走列/行切片（assembleGridSlice
//     维持 false+中文 errMsg）——R61 起法向 Z 网格切割由等值线提取
//     extractContourPoints 承接，页面（T61-2）按法向轴分流调用。
//   - 网格法向 Z 等值线提取口径（R61，marching squares 逐 cell，散点输出不
//     聚合环）：网格有效性复用 isUsableGrid 同口径（plot3dType 0/2/3 且
//     rows*cols==点数三列最短防御）；pos 非有限 → 空输出。逐 cell（4 角下标
//     行主序 i=r*cols+c，角位顺时针 0=(r,c)/1=(r,c+1)/2=(r+1,c+1)/3=(r+1,c)）：
//       a. case 编码=位 k=角 k 满足 z>=pos（"≥平面"计高位，== 精确比较口径，
//          顶点恰在平面上的角计高位，行为确定）；
//       b. 四角同侧（case 0/15）无等值线穿过不产点；边交点=两端角位跃迁
//          （位不同）的网格边上线性插值 t=(pos-za)/(zb-za)∈[0,1]（位不同
//          蕴含 za!=zb 不除零；角恰在平面上时 t 取 0/1=顶点本身），交点三
//          坐标 (x,y) 插值、z=pos（交点恒在基准面上）；每 cell 产出的交点
//          直接进散点池，相邻 cell 共享边的交点双计（散点口径不去重——
//          去重/聚合留给贪心链收敛，HG 图 2 观感即散点）；
//       c. 鞍点二义性消解（case 5/10 对角同值）：按 cell 中心均值
//          centerMean=(z0+z1+z2+z3)/4 与 pos 比较决定两条等值线在 cell 内的
//          对角配对（centerMean>=pos 配对……口径注释留痕）——散点输出口径
//          下两种配对产出的边交点集恒等（四边全部跃迁各产一点），配对仅
//          影响环拓扑聚合；R61 拍板不聚合环、统一交贪心链，故 centerMean
//          留痕不参与散点输出，鞍点散点行为确定；
//       d. NaN 断口：cell 任一角非有限（qIsFinite 口径）→ 整 cell 跳过
//          （断口 cell 不产点，等值线在 NaN 断口处自然断开）；
//       e. 网格无效/pos 非有限/无交点 → 空输出（可用判据=outX 非空，
//          intersectCurvePlane 同款）。
//   - 贪心最近邻链口径（R61 拍板③，散点统一连接成一条 2D 曲线点序）：
//       a. 起点=与法向坐标相同的点组中 Y 最小者：法向分量理论同值，同值组
//          取**精确 == 组**（容差化不做）；参考值取法向分量最小值（严格
//          同值时=该公共值，与"首点值/众数"等价；非严格同值时天然落到
//          "以最小法向分量者的 Y 最小点为起点"回退口径，一规则覆盖两拍板
//          分支）；组内起点选取=Y 最小者，Y 并列比 X，再并列取下标小者
//          （严格小于才替换）；非法法向轴（非 0/1/2）按全体同组处理；
//       b. 每步从当前点跳到剩余点中 Y 距离最近者（|ΔY| 最小），Y 差并列比
//          X 差（|ΔX|），再并列取下标小者（严格小于才替换=首个达标保留，
//          nearestRepIndex 同款口径）；Y 为唯一排序主键（X 仅并列裁决，
//          不做二维欧氏距离）；
//       c. 单链链完所有点（输出点数=输入点数，三数组等长按最短列防御）；
//          非有限分量点由比较律自然殿后（|Δ| 非有限按 +inf 计，有限点先
//          链完、非有限点收尾），全部非有限时取下标序（确定不崩）；
//       d. **理论局限备注（R61 拍板知悉）**：贪心最近邻链是局部规则，相邻
//          环稀疏/点分布病态时可能跨环连边（HG 图 3 锯齿即此观感）——以
//          用户拍板规则为准，不做环检测/避环修正。
//   - 法向 X/Y 切片点序统一（R61）：assembleGridSlice 的 X/Y 法向路径装配
//     后末段接贪心链（chainPointsByNearestY，法向轴随切片轴）——切片点共享
//     法向坐标（同列 X/同行 Y 恒等），链退化为按另一轴 Y 最近排序：规则
//     网格（行序=Y 升序）结果与 R60 行序一致，行为不劣化；Y 非升序网格
//     （含脏数据断口行）按链口径重排为拍板顺序（断口 NaN 点由比较律殿后，
//     断口原值保留不清洗）。
//   - X 主序列扫描链口径（R64，等值线散点连接成一条 2D 曲线点序）：
//       a. X、Y 均有限的点按 X 升序为主键、Y 升序为次键稳定排序，再并列按
//          原下标（!=/< 精确比较，-0.0 与 0.0 同键，差值不经容差化）；
//       b. X 或 Y 非有限的点不参与比较（NaN 不满足严格弱序），按原下标殿后
//          在全部有限点之后；
//       c. 输出点数=输入点数（三数组同步重排，三列不齐按最短列防御）；空直返、
//          单点原值直返；**不去重**（marching squares 共享边双计点保留，同键
//          相邻，零长度段无观感影响）；
//       d. 对标依据（工作区 tools/sectionrepro 离线复现，真实数据
//          3DSURFACE_p1w1s1.csv=151×151 z=sin(x)+cos(y)）：HG Y-X 图逐列
//          竖线=该列等值点 [minY,maxY]（151 列像素量测，下界最大偏差
//          0.021≈1px），列间连接线自上一列最高点到下一列最低点、覆盖整列高
//          （非牛耕往返）；R61"Y 主序贪心链"与之互为转置（Y-X 图呈横向扫掠）。
// 精度约定：算法全程 double 域（qIsFinite/== 直接比较，差值不经 abs 容差化，
//   "并列"按精确相等判定）；可用判据=曲线交点数≥1（outX 非空）/网格切片
//   函数返回 true/等值线散点数≥1（outX 非空）；消费方（T60-2/T61-2 页面）
//   按此判据决定截面曲线入列与否。
// =============================================================================

#include "../PostCurveGlobal.h"

//QT
#include <QVector>
#include <QString>

namespace PostCurve
{
	class POSTCURVE_EXPORT mDatumSectionCore
	{
	public:
		//三维曲线平面交点（任意法向）：逐相邻点对线性插值求交（口径见文件头）。
		//输入三数组按顶点序等长（三列不齐按最短列防御，mSectionQueryCore::
		//pointCount 同款）；normalAxis 0=X/1=Y/2=Z、pos=平面位置（法向轴分量
		//判据）。输出交点三坐标数组（等长、按源曲线段序；非法轴/pos 非有限/
		//点数<2/无交点 → 空输出，防御不崩）。可用判据=交点数≥1（outX 非空）
		static void intersectCurvePlane(const QVector<double>& xs,
			const QVector<double>& ys, const QVector<double>& zs,
			int normalAxis, double pos,
			QVector<double>& outX, QVector<double>& outY, QVector<double>& outZ);

		//网格最近列/行切片（法向 X/Y）：基准面（normalAxis+pos）对网格类三维
		//曲线取最近列（法向 X）或最近行（法向 Y）装配切片三数组，装配后末段
		//统一接贪心最近邻链（R61 拍板，法向轴随切片轴；规则网格行序=Y 升序
		//时结果与 R60 行序一致）。plot3dType/rows/cols 语义同 mSectionQueryCore::
		//isUsableGrid（0 瀑布/2 曲面/3 柱状且 rows*cols==点数）；失败（网格无效/
		//法向 Z 走等值线提取不入本函数/非法轴/pos 非有限/无可用列或行）返回
		//false+中文 errMsg（errMsg 可空指针，默认 nullptr 兼容仅判成败的调用
		//方），输出三数组清空。既有 API 签名不变（T61-2 页面零改动受益）
		static bool assembleGridSlice(int plot3dType, int normalAxis, double pos,
			int rows, int cols,
			const QVector<double>& xs, const QVector<double>& ys,
			const QVector<double>& zs,
			QVector<double>& outX, QVector<double>& outY, QVector<double>& outZ,
			QString* errMsg = nullptr);

		//--- R61/T61-1 扩展：网格法向 Z 等值线提取 + 贪心最近邻链 ---

		//网格法向 Z 等值线提取（marching squares 逐 cell，散点输出不聚合环）：
		//等值高度 pos（=基准面法向 Z 坐标）对网格类三维曲线提取等值线交点
		//散点集——完整环与边界不完整弧同为散点（对齐 HG 图 2 观感）。plot3dType/
		//rows/cols 语义同 assembleGridSlice；网格无效/pos 非有限/无交点 → 空输出
		//（可用判据=outX 非空，intersectCurvePlane 同款）；口径见文件头（鞍点
		//case 5/10 中心均值留痕、NaN 断口 cell 跳过、共享边交点双计不去重）。
		//输出三数组等长：交点 (x,y) 线性插值、z=pos（交点恒在基准面上），
		//供页面接 chainPointsByNearestY 后出 2D 截面曲线
		static void extractContourPoints(int plot3dType, int rows, int cols,
			const QVector<double>& xs, const QVector<double>& ys,
			const QVector<double>& zs, double pos,
			QVector<double>& outX, QVector<double>& outY, QVector<double>& outZ);

		//贪心最近邻链（R61 拍板③，散点统一连接成一条 2D 曲线点序）：起点=
		//与法向坐标相同（精确 == 组，参考值取法向分量最小值——严格同值时即
		//公共值，非严格同值时落"最小法向分量者的 Y 最小点"回退口径）点组中
		//Y 最小者（Y 并列比 X、再比下标）；之后每步跳剩余点中 Y 距离最近者
		//（|ΔY| 最小，并列比 |ΔX|、再比下标）；单链链完所有点（输出点数=输入
		//点数，三列不齐按最短列防御）；空/单点直返。理论局限（拍板知悉）：
		//稀疏散点可能跨环连边（HG 图 3 锯齿观感），见文件头备注。消费范围
		//（R64 起）：等值线路径改走 chainPointsByColumnScan，本链仅余
		//assembleGridSlice 法向 X/Y 切片消费（规则网格下两规则等价）
		static void chainPointsByNearestY(const QVector<double>& xs,
			const QVector<double>& ys, const QVector<double>& zs,
			int normalAxis,
			QVector<double>& outX, QVector<double>& outY, QVector<double>& outZ);

		//--- R64/T64-1 扩展：X 主序列扫描链（法向 Z 等值线散点专用） ---

		//X 主序列扫描链（R64，散点连接成一条 2D 曲线点序，对标 HG Y-X 图逐列
		//竖线）：X、Y 均有限的点按 X 升序为主键、Y 升序为次键稳定排序（再
		//并列按原下标；!=/< 精确比较，-0.0 与 0.0 同键）；X 或 Y 非有限的点
		//按原下标殿后；输出点数=输入点数，三数组同步重排，三列不齐按最短列
		//防御；空/单点直返。**不做去重**（marching squares 共享边双计点保留，
		//排序后相邻）。等值线路径专用——法向 X/Y 切片仍走
		//chainPointsByNearestY（规则网格下两规则等价）；入出参禁别名（clear
		//语义）同既有链 API；口径见文件头
		static void chainPointsByColumnScan(const QVector<double>& xs,
			const QVector<double>& ys, const QVector<double>& zs,
			QVector<double>& outX, QVector<double>& outY, QVector<double>& outZ);

	private:
		mDatumSectionCore() = delete;   //静态工具类，不可实例化（mSectionQueryCore 同款）

		//行代表值：第 row 行全部有限点 Y 均值——口径与 mSectionQueryCore::
		//rowRepresentativeY 同源（勿双头维护）：该函数为 private 不修改既有
		//文件，此处镜像实现（非有限点不入统计/行内无有限点=NaN 不达标；
		//调用方已经 isUsableGrid 校验网格，此处仅防御 row 越界）
		static double rowRepresentativeYOf(int rows, int cols,
			const QVector<double>& ys, int row);

		//最近者胜解析（列/行共用）：代表值与 pos 差绝对值最小者胜（无容差
		//上限，R55 路径最近邻口径），并列取下标小者（严格小于才替换=首个
		//达标最小差保留）；代表值非有限不参与；pos 非有限或全非有限 → -1
		static int nearestRepIndex(const QVector<double>& reps, double pos);
	};
}
