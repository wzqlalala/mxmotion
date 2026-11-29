#pragma once
#pragma execution_character_set("utf-8")

// =============================================================================
// 曲线模块 - 表达式求值器（"定义曲线-数学运算"来源的求值内核，设计图12）
//
// 求值链：自研引擎 mCurveMathExpression（词法/递归下降/AST，替代原 muParser）
//   + 函数目录 mCurveMathFunctions（《函数类型.xlsx》目录与实现唯一样）。
//   y = f(x)：自变量以标识符 "x" 直接出现在表达式中（采样点横坐标）；
//   曲线向量引用形如 "p1w1c1.y"（页p1 视口w1 第c1条曲线的 y 向量，大小写
//   不敏感），求值时按该曲线 x 数据线性插值到当前采样点（区间外取端点值）。
//   实现：引用名含 '.'，不在引擎变量名字符集内，求值前把每个引用
//   整体替换为下划线形式（p1w1c1.y -> p1w1c1__y）并按引用注册变量。
//
//   整向量函数裸 x 实参（R56）：saefilter(x, p1w1c1.y, 180) 形态里裸写
//   的 x/X 指代"完整 X 向量"（调用方传入 xVec——2D 弹窗=上方 X 行装配
//   数据，逐点采样抽稀不影响它）；绑定时取值序列与横坐标同为 xVec（其
//   本身就是横坐标轴，须升序），滤波等变换的输出虚拟向量随真实横坐标
//   采样逐点精确。同一表达式两种 x 语义并存合法：整向量函数实参位置的
//   x=整条向量，其余位置的 x 仍是逐点标量（替换只发生在实参位置）。
//   xVec 空（调用方未传）退化为 xSamples（末次装配路径本就是全量，行为
//   兼容既有调用方）。
//
// 向量函数：聚合（mean/rms/integral/... 现算成常量）与向量变换（delta/peaks
//   生成"虚拟向量"按引用同样插值）在求值前经 applyVecSubstitution 预替换，
//   支持嵌套（如 mean(delta(p1w1c1.y))）；未实现项（红色占位）求值直接报错。
//   虚拟向量的横坐标：缺省=首个向量实参的横坐标（同长同轴变换，采样逐点
//   精确）；输出落在新域的函数（频谱 bin/分箱等，目录 indexAxisOutput）无实数
//   横坐标，恒按采样索引对位——谱向量配 freq(...) 频率轴时不再被时间轴插值。
//   输出长度与横坐标不一致（拼接/求根/截取等变长结果）同样按索引取值。
// functionTable() 提供表达式构建器"函数"页的展示表（名称/签名/参数/说明/
//   分类/实现状态），适配自函数目录。
//
// X 行函数表达式（定义曲线 X 行/模板重放 X 侧）：evaluateVector 对整条表达式
//   做整向量求值——表达式整体是整向量函数（可嵌套链）时返回其自然长度的结果
//   向量（freq(p1w1c1.y) 得 M 点频率轴），仅由新域虚拟向量与标量复合时按最长者
//   取自然长度（fold(freq(p1w1c1.y))/2 得 M/2+1 点单边频率轴），其余形态在首个
//   引用的横坐标上逐点求值。X 向量确定后，Y 侧仍经 evaluate 在该向量上逐点求值，
//   谱类虚拟向量按索引对位即与频率轴逐点配对。
// =============================================================================

#include "PostCurveGlobal.h"

//QT
#include <QList>
#include <QString>
#include <QStringList>
#include <QVector>

namespace PostCurve
{
	//引用向量数据（调用方按文档结构解析 "pNwMcK.[x|y]" 后传入求值器）：
	//x 为该向量的自变量序列（升序），y 为取值序列（与 x 等长）。
	//曲线的 .x 与 .y 引用自变量同为曲线自身横坐标：.x 引用即"该曲线在给定
	//横坐标处的横坐标"（沿曲线逐点恒等于采样点），derivative(p.x, p.y) 一类
	//(indep, dep) 函数的输出虚拟向量因而落在真实横坐标上
	struct CurveRefData
	{
		QString ref;            //引用名（小写规范形式，如 "p1w1c1.y"）
		QVector<double> x;      //自变量序列
		QVector<double> y;      //取值序列

		//按曲线数据装配引用向量（定义曲线弹窗/模板重放共用唯一样）：isX=true
		//装配 "pNwMcK.x"（取值=曲线横坐标），否则 "pNwMcK.y"。ref 须为小写
		//规范形式
		static CurveRefData fromCurve(const QString& ref, const QVector<double>& xData,
			const QVector<double>& yData, bool isX)
		{
			CurveRefData d;
			d.ref = ref;
			d.x = xData;
			d.y = isX ? xData : yData;
			return d;
		}
	};

	class POSTCURVE_EXPORT mCurveExpressionEvaluator
	{
	public:
		//表达式构建器"函数"页的展示项
		struct MathFuncInfo
		{
			QString name;         //函数名（如 log10）
			QString signature;    //签名（如 "log10(x)"）
			QStringList params;   //参数名（按序）
			QStringList paramKinds;  //参数种类（与 params 一一同序，可含可选项）：整向量
			                         //函数为 "v" 曲线向量 / "s" 数值字面量；标量函数
			                         //沿用参数名
			QString description;  //功能说明
			QString category;     //分类
			bool implemented = true;   //是否当前可求值：false=未实现项（《函数类型.xlsx》
			                           //目录中尚不支持者），UI 红色标注、禁用插入、求值报"未实现"
		};
		static const QList<MathFuncInfo>& functionTable();
		static QStringList functionCategories();   //去重分类（按表序）

		//提取表达式中的曲线向量引用（p\d+w\d+c\d+\.[xy]，统一小写、去重保序）
		static QStringList extractRefs(const QString& expression);

		//采样求值：outY 与 xSamples 等长。refs 须覆盖表达式中的全部引用，
		//缺项/空数据/解析错误经 errMsg 带出（返回 false，outY 清空）。
		//xVec=整向量函数裸 x 实参绑定的完整 X 向量（R56，见文件头注释）；
		//空则退化为 xSamples。结果逐值清洗：±inf→NaN（数学域 NaN 保留），
		//非有限点数经 nonFiniteCount 带出（默认 nullptr 兼容既有调用方，R40）
		static bool evaluate(const QString& expression, const QList<CurveRefData>& refs,
			const QVector<double>& xSamples, QVector<double>& outY, QString& errMsg,
			int* nonFiniteCount = nullptr,
			const QVector<double>& xVec = QVector<double>());

		//二元网格求值（曲面 Z 侧数学来源）：rows=ys.size()（纵轴行）、
		//cols=xs.size()（横轴列）；outZ 行主序 outZ[r*cols+c]=f(xs[c], ys[r])
		//（行=Y、列=X，与"从文件新建三维图"矩阵表/Plot3D Row-Major 口径一致）。
		//表达式仅自变量 x/y（网格场景无曲线引用，refs 恒空——含引用直接报错）；
		//未实现函数预检/表达式为空/解析错误/异常经 errMsg 带出（返回 false，
		//outZ 清空、rows/cols 置 0）。常量表达式得到均匀网格，自然成立。
		//结果逐值清洗：±inf→NaN（数学域 NaN 保留），非有限单元数经
		//nonFiniteCount 带出（默认 nullptr 兼容既有调用方，R40）
		static bool evaluateGrid(const QString& expression, const QVector<double>& xs,
			const QVector<double>& ys, QVector<double>& outZ, int& rows, int& cols,
			QString& errMsg, int* nonFiniteCount = nullptr);

		//逐点配对二元求值（曲线 Z 侧数学来源）：调用方保证 xs.size()==ys.size()
		//（弹窗装配前已按行位配对截齐到较少者），逐点 z_i=f(xs[i], ys[i])，
		//out 与输入等长。表达式仅自变量 x/y（与 evaluateGrid 同口径：含曲线
		//引用直接报错）；未实现函数预检/空序列/空表达式/解析错误/异常经
		//errMsg 带出（返回 false，out 清空）。结果逐值清洗：±inf→NaN
		//（数学域 NaN 保留），非有限点数经 nonFiniteCount 带出（默认 nullptr）
		static bool evaluatePointwiseXY(const QString& expression,
			const QVector<double>& xs, const QVector<double>& ys,
			QVector<double>& outZ, QString& errMsg, int* nonFiniteCount = nullptr);

		//校验：取首个引用的起始横坐标（无引用取 0）试算一个点；xVec 同
		//evaluate（裸 x 实参仍按完整向量预替换，仅采样收为 1 点，R56）
	static bool validate(const QString& expression, const QList<CurveRefData>& refs,
		QString& errMsg, const QVector<double>& xVec = QVector<double>());

	//整向量求值（定义曲线 X 行的函数表达式/模板重放 X 侧，见文件头注释）：
	//out 为表达式的结果向量，长度随形态而定（自然长度或首个引用横坐标的
		//点数）。表达式无曲线向量引用且无整向量函数、引用缺数据/解析错误经
		//errMsg 带出（返回 false，out 清空）
	static bool evaluateVector(const QString& expression, const QList<CurveRefData>& refs,
		QVector<double>& out, QString& errMsg);
	};
}
