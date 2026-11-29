// =============================================================================
// qa_mCurveMath.cpp -- 独立 QA 正确性验证（QA 测试工程师，与开发者独立）
//
// 黄金值来源：tests/PostCurveMath/qa_reference.py（仅 Python 标准库独立计算，
// 教科书公式：statistics 矩、O(n²) 直接 DFT、I0 级数、fractions 法方程精确解、
// 2x2 特征值闭式 (tr±sqrt(tr²-4det))/2）。各断言注释注明公式。
//
// 与基础自测 tst_mCurveMath.cpp 相互独立：断言函数独立命名 checkQA 系列，
// 覆盖：141 项已实现函数（R63 起）的可数值断言子集 + 错误路径 + 边界。
// R63（20261120）Templex 语义对齐：cint/integral/delta/peaks/fold/fft 族/ifft/
// psd/coherence/polyfit/expfit/max/min 按官方 2025 htm 口径重写，相应用例
// 黄金值按新口径独立复算（Python O(n²) DFT/教科书公式，见 qa_reference.py）。
// 此前独立验证发现的缺陷（BUG-1 intersect 越界读 / B1 fcorr 滞后方向 /
// B2 expfit 参数错位）已由开发者修复，相应用例保留为"缺陷修复回归"检查。
// 本轮新增：官方 Templex htm 语义验证（cdf/invcdf/pdf/bins/suppress/mstep/
// frf 族/blockfft 族/psd5/asdcal/batch/irfilter/saefilter/nr/getval2/iffunc/
// array/resamp 族），黄金值见 qa_reference.py 第 10 节起的独立复算。
// =============================================================================
#include "mCurveMathExpression.h"
#include "mCurveMathFunctions.h"
#include "mCurveExpressionEvaluator.h"

//QT
#include <QList>
#include <QString>
#include <QVector>

//STL
#include <cmath>
#include <cstdio>
#include <limits>

using namespace PostCurve;

namespace
{
	int g_cases = 0;
	int g_failures = 0;
	const double kPi = 3.14159265358979323846;
	const double kNaN = std::numeric_limits<double>::quiet_NaN();

	void checkQA(bool ok, const char* what)
	{
		++g_cases;
		if (!ok)
		{
			++g_failures;
			std::printf("[FAIL] %s\n", what);
		}
	}

	void checkNearQA(double got, double want, const char* what, double eps = 1e-9)
	{
		++g_cases;
		if (!(std::fabs(got - want) < eps))
		{
			++g_failures;
			std::printf("[FAIL] %s: got %.17g, want %.17g (eps=%g)\n", what, got, want, eps);
		}
	}

	void checkContainsQA(const QString& got, const char* needle, const char* what)
	{
		++g_cases;
		if (!got.contains(QString::fromUtf8(needle)))
		{
			++g_failures;
			std::printf("[FAIL] %s: \"%s\" 不含 \"%s\"\n", what,
				got.toUtf8().constData(), needle);
		}
	}

	void checkVecNearQA(const QVector<double>& got, const QVector<double>& want,
		const char* what, double eps = 1e-9)
	{
		++g_cases;
		bool ok = (got.size() == want.size());
		if (ok)
			for (int i = 0; i < got.size(); ++i)
				if (!(std::fabs(got.at(i) - want.at(i)) < eps))
				{
					ok = false;
					break;
				}
		if (!ok)
		{
			++g_failures;
			std::printf("[FAIL] %s: size %d vs %d\n", what, got.size(), want.size());
			const int n = std::max(got.size(), want.size());
			for (int i = 0; i < n; ++i)
			{
				const double g = i < got.size() ? got.at(i) : kNaN;
				const double w = i < want.size() ? want.at(i) : kNaN;
				if (!(std::fabs(g - w) < eps))
					std::printf("       [%d] got %.17g, want %.17g\n", i, g, w);
			}
		}
	}

	//常量表达式求值；编译失败返回 NaN
	double evalConstQA(const char* expr)
	{
		mCurveMathExpression e;
		QString msg;
		if (!e.compile(QString::fromUtf8(expr), msg))
			return kNaN;
		return e.eval();
	}

	//预期编译失败
	bool compileFailQA(const char* expr, QString& msg)
	{
		mCurveMathExpression e;
		return !e.compile(QString::fromUtf8(expr), msg);
	}

	//测试引用集：注册 base+".y" 与 base+".x" 两个引用
	struct QARefSet
	{
		QList<CurveRefData> list;
		void add(const char* base, const QVector<double>& x, const QVector<double>& y)
		{
			CurveRefData ry, rx;
			ry.ref = QStringLiteral("%1.y").arg(QString::fromUtf8(base));
			ry.x = x;
			ry.y = y;
			rx.ref = QStringLiteral("%1.x").arg(QString::fromUtf8(base));
			rx.x = x;
			rx.y = x;
			list.push_back(ry);
			list.push_back(rx);
		}
	};
}

int main()
{
	setvbuf(stdout, nullptr, _IONBF, 0);
	std::printf("============ QA 独立正确性验证（黄金值: qa_reference.py） ============\n");

	// =============================================================================
	// 1. 表达式引擎标量黄金值（Python math 独立计算）
	// =============================================================================
	std::printf("--- 1. 引擎标量黄金值\n");
	checkNearQA(evalConstQA("sin(0.5)"), 0.479425538604203, "sin(0.5)");
	checkNearQA(evalConstQA("cos(0.5)"), 0.8775825618903728, "cos(0.5)");
	checkNearQA(evalConstQA("tan(0.25)"), 0.25534192122103627, "tan(0.25)");
	checkNearQA(evalConstQA("asin(0.3)"), 0.3046926540153975, "asin(0.3)");
	checkNearQA(evalConstQA("acos(0.3)"), 1.2661036727794992, "acos(0.3)");
	checkNearQA(evalConstQA("atan(0.3)"), 0.2914567944778671, "atan(0.3)");
	checkNearQA(evalConstQA("atan2(-1,-1)"), -2.356194490192345, "atan2(-1,-1)=-3pi/4");
	checkNearQA(evalConstQA("atan2(1,2)"), 0.4636476090008061, "atan2(1,2)");
	checkNearQA(evalConstQA("sinh(0.8)"), 0.888105982187623, "sinh(0.8)");
	checkNearQA(evalConstQA("cosh(0.8)"), 1.3374349463048447, "cosh(0.8)");
	checkNearQA(evalConstQA("tanh(0.8)"), 0.6640367702678489, "tanh(0.8)");
	checkNearQA(evalConstQA("asinh(1.2)"), 1.015973134179692, "asinh(1.2)");
	checkNearQA(evalConstQA("acosh(2.5)"), 1.5667992369724109, "acosh(2.5)");
	checkNearQA(evalConstQA("atanh(0.4)"), 0.42364893019360184, "atanh(0.4)");
	checkNearQA(evalConstQA("exp(1.5)"), 4.4816890703380645, "exp(1.5)");
	checkNearQA(evalConstQA("ln(7.5)"), 2.0149030205422647, "ln(7.5)");
	checkNearQA(evalConstQA("log(7.5)"), 2.0149030205422647, "log(7.5)=ln 别名");
	checkNearQA(evalConstQA("log10(250)"), 2.3979400086720375, "log10(250)");
	checkNearQA(evalConstQA("log2(10)"), 3.321928094887362, "log2(10)");
	checkNearQA(evalConstQA("sqrt(2)"), 1.4142135623730951, "sqrt(2)");
	checkNearQA(evalConstQA("e^2"), 7.38905609893065, "e^2");
	checkNearQA(evalConstQA("2^0.5"), 1.4142135623730951, "2^0.5");
	checkNearQA(evalConstQA("abs(-3.5)"), 3.5, "abs(-3.5)");
	checkNearQA(evalConstQA("cint(-2.7)"), -3, "cint(-2.7)=-3 就近取整（R63 官方口径）");
	checkNearQA(evalConstQA("cint(2.7)"), 3, "cint(2.7)=3");
	checkNearQA(evalConstQA("cint(-4.5)"), -5, "官方算例 cint(-4.5)=-5（0.5 远离零）");
	checkNearQA(evalConstQA("cint(4.5)"), 5, "官方算例 cint(4.5)=5");
	checkNearQA(evalConstQA("int(-2.7)"), -3, "int(-2.7)=-3 向下取整");
	checkNearQA(evalConstQA("floor(3.9)"), 3, "floor(3.9)");
	checkNearQA(evalConstQA("ceil(3.1)"), 4, "ceil(3.1)");
	checkNearQA(evalConstQA("round(2.6)"), 3, "round(2.6)=3");
	checkNearQA(evalConstQA("round(2.4)"), 2, "round(2.4)=2");
	checkNearQA(evalConstQA("round(-2.6)"), -3, "round(-2.6)=-3 (floor(x+0.5))");
	checkNearQA(evalConstQA("rint(-2.4)"), -2, "rint(-2.4)=-2");
	//缺陷修复回归：round 改 floor+余数比较，消除 x+0.5 浮点吞没
	checkNearQA(evalConstQA("round(0.49999999999999994)"), 0,
		"round(0.49999999999999994)=0（旧实现 x+0.5 吞没为 1）");
	checkNearQA(evalConstQA("round(-0.49999999999999994)"), 0,
		"round(-0.49999999999999994)=0");
	checkNearQA(evalConstQA("round(2.5)"), 3, "round(2.5)=3（.5 向 +∞）");
	checkNearQA(evalConstQA("dtor(30)"), 0.5235987755982988, "dtor(30)");
	checkNearQA(evalConstQA("rtod(2.5)"), 143.2394487827058, "rtod(2.5)");
	checkNearQA(evalConstQA("deg2rad(45)"), 0.7853981633974483, "deg2rad(45)");
	checkNearQA(evalConstQA("rad2deg(1.2)"), 68.75493541569878, "rad2deg(1.2)");
	checkNearQA(evalConstQA("sign(-4.7)"), -1, "sign(-4.7)");
	checkNearQA(evalConstQA("sign(0)"), 0, "sign(0)");
	checkNearQA(evalConstQA("sign(3.3)"), 1, "sign(3.3)");
	//R63：max/min 改单参向量聚合，标量双参形态不再支持（整向量拦截）
	{
		QString mMM;
		checkQA(compileFailQA("min(-2,3)", mMM) && mMM.contains(QStringLiteral("整向量函数")),
			"错误: min 标量双参不再支持（R63 向量聚合）");
		checkQA(compileFailQA("max(-2,3)", mMM) && mMM.contains(QStringLiteral("整向量函数")),
			"错误: max 标量双参不再支持（R63 向量聚合）");
	}
	//运算符语义
	checkNearQA(evalConstQA("6/2*3"), 9, "同级左结合: 6/2*3=9");
	checkNearQA(evalConstQA("10-2+3"), 11, "同级左结合: 10-2+3=11");
	checkNearQA(evalConstQA("(1+2)^2"), 9, "(1+2)^2=9");
	checkNearQA(evalConstQA("(-2)^3"), -8, "(-2)^3=-8");
	checkNearQA(evalConstQA("-2^-2"), -0.25, "-2^-2=-(2^-2)");
	checkNearQA(evalConstQA("8/4/2"), 1, "8/4/2=1");
	checkNearQA(evalConstQA("2.5e+2"), 250, "科学计数 2.5e+2");
	checkNearQA(evalConstQA("1e-3"), 0.001, "科学计数 1e-3");
	//IEEE 浮点边界（文档约定：除零按 IEEE 得 inf/nan，不算错误）
	{
		const double z = evalConstQA("0/0");
		checkQA(std::isnan(z), "0/0 = NaN");
		checkQA(std::isinf(evalConstQA("1/0")), "1/0 = inf");
		checkQA(std::isnan(evalConstQA("sqrt(-1)")), "sqrt(-1) = NaN");
		checkQA(std::isinf(evalConstQA("ln(0)")), "ln(0) = -inf");
	}
	//语法/校验错误（消息定位）
	{
		QString m;
		checkQA(compileFailQA("1..2", m) && m.contains(QStringLiteral("非法数字字面量")),
			"错误: 1..2 非法数字");
		checkQA(compileFailQA("2e", m) && m.contains(QStringLiteral("多余内容")),
			"错误: 2e 多余内容");
		checkQA(compileFailQA("2**3", m) && m.contains(QStringLiteral("意外字符")),
			"错误: 2**3 意外字符");
		checkQA(compileFailQA("((1)", m) && m.contains(QStringLiteral("右括号")),
			"错误: ((1) 缺右括号");
		checkQA(compileFailQA("abs()", m) && m.contains(QStringLiteral("实际 0 个")),
			"错误: abs() 参数 0 个");
		checkQA(compileFailQA("abs(1,2,3)", m) && m.contains(QStringLiteral("最多支持 2 个")),
			"错误: abs(1,2,3) 参数过多");
		checkQA(compileFailQA("atan2(1)", m) && m.contains(QStringLiteral("需要 2 个参数")),
			"错误: atan2(1) 参数不足");
		checkQA(compileFailQA("sqrt(1,2)", m) && m.contains(QStringLiteral("需要 1 个参数")),
			"错误: sqrt(1,2) 参数过多");
		checkQA(compileFailQA("nope(1)", m) && m.contains(QStringLiteral("未知函数")),
			"错误: 未知函数");
		checkQA(compileFailQA("qqq", m) && m.contains(QStringLiteral("未知变量")),
			"错误: 未知变量");
		checkQA(compileFailQA("mean(1)", m) && m.contains(QStringLiteral("整向量函数")),
			"错误: mean(1) 整向量拦截");
		checkQA(compileFailQA("", m) && m.contains(QStringLiteral("表达式为空")),
			"错误: 空表达式");
	}

	// =============================================================================
	// 2. 目录与展示表
	// =============================================================================
	std::printf("--- 2. 函数目录\n");
	{
		const QList<mCurveMathFunctions::FuncInfo>& cat = mCurveMathFunctions::catalog();
		int impl = 0;
		for (const auto& f : cat)
			if (f.implemented)
				++impl;
		checkQA(cat.size() == 198, "目录总数 198（R63 新增 derivative/freq/saefilt95）");
		checkQA(impl == 141, "已实现 141 项");
		const QList<mCurveExpressionEvaluator::MathFuncInfo>& table =
			mCurveExpressionEvaluator::functionTable();
		checkQA(table.size() == cat.size(), "functionTable 与目录同长");
		checkQA(!mCurveExpressionEvaluator::functionCategories().isEmpty(),
			"functionCategories 非空");
	}

	// =============================================================================
	// 测试数据集（引用名 p页w视口c曲线，N 见各注释；黄金值见 qa_reference.py）
	// =============================================================================
	QVector<double> m_t128, m_t16;   //采样网格（时间值，供 asdcal/batch 节点采样）
	QARefSet rs;
	{
		QVector<double> x16, yS16;
		for (int k = 0; k < 16; ++k)
		{
			x16.push_back(double(k));
			yS16.push_back(100.0 * std::sin(kPi * double(k) / 8.0));  //100·sin(2πk/16)
		}
		rs.add("p1w1c1", x16, yS16);                                  //c1 正弦16点
		rs.add("p1w1c2", x16, { 3.0, 1.0, 4.0, 1.0, 5.0, 9.0, 2.0, 6.0,
			5.0, 3.0, 5.0, 8.0, 9.0, 7.0, 9.0, 3.0 });                //c2 pi数字16点
		rs.add("p1w1c3", { 0.0, 1.0, 2.0 }, { 1.0, 2.0, 3.0 });       //c3 线性 y=x+1
		rs.add("p1w1c4", { 0.0, 1.0, 2.0 }, { -1.0, 2.0, -3.0 });     //c4 变号
		rs.add("p1w1c5", { 0.0, 1.0, 2.0, 3.0 }, { 4.0, 1.0, 2.0, 3.0 }); //c5 矩阵[4 1;2 3]
		rs.add("p1w1c6", { 0.0, 1.0, 2.0, 3.0 }, { 2.0, 0.0, 0.0, 3.0 }); //c6 diag(2,3)
		rs.add("p1w1c7", { 0.0, 1.0, 2.0, 3.0 }, { 1.0, 2.0, 2.0, 4.0 }); //c7 奇异阵[1 2;2 4]
		rs.add("p1w1c8", { 0.0, 1.0 }, { 0.5, 1.5 });                 //c8 查询向量 {0.5,1.5}
		rs.add("p1w1c9", { 0.0, 1.0, 2.0, 3.0, 4.0 }, { 0.0, 1.0, 0.0, 1.0, 0.0 }); //c9 akima
		rs.add("p1w1c10", { 0.0, 1.0, 2.0 }, { 0.0, 1.0, 0.0 });      //c10 样条数据
		rs.add("p1w1c11", { 0.0, 1.0, 2.0, 3.0 }, { 1.0, 2.0, 3.0, 4.0 }); //c11 {1..4}
		rs.add("p1w1c12", { 0.0, 1.0, 2.0, 3.0 }, { 0.0, 1.0, 0.0, 0.0 }); //c12 {0,1,0,0}
		rs.add("p1w1c13", { 0.0, 1.0, 2.0, 3.0 },
			{ 2.0, 2.6997176151520064, 3.6442376007810178, 4.919206222313899 }); //c13 y=2e^{0.3x}
		rs.add("p1w1c14", { 0.0, 1.0, 2.0 }, { -1.0, 0.0, 3.0 });     //c14 y=x²-1 采样
		rs.add("p1w1c15", { 0.0, 1.0, 2.0 }, { -1.0, 0.0, 1.0 });     //c15 多项式系数 x²-1
		rs.add("p1w1c16", { 0.0, 1.0, 2.0 }, { 0.0, 2.0, 1.0 });      //c16 非递增 x 向量
		rs.add("p1w1c17", { 0.0 }, { 5.0 });                          //c17 单点
		rs.add("p1w1c18", { 0.0, 1.0 }, { 1.0, 2.0 });                //c18 两点
		rs.add("p1w1c19", { 0.0, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0 },
			{ 0.0, 1.0, 0.5, 2.0, 1.0, 3.0, 2.5 });                   //c19 峰值序列
		rs.add("p1w1c20", { 0.0, 1.0, 2.0, 3.0, 4.0, 5.0 },
			{ 1.0, 1.0, 2.0, 2.0, 2.0, 3.0 });                        //c20 重复序列
		QVector<double> x32, yCO, x40, yCA, yCB;
		for (int t = 0; t < 32; ++t)
		{
			x32.push_back(double(t));
			yCO.push_back(10.0 * std::cos(2.0 * kPi * double(t) / 8.0));  //10·cos(2πt/8)
		}
		rs.add("p1w1c21", x32, yCO);                                  //c21 32点余弦(整周期/段)
		for (int t = 0; t < 40; ++t)
		{
			x40.push_back(double(t));
			yCA.push_back(std::sin(0.7 * double(t)));
			yCB.push_back(2.0 * std::cos(1.3 * double(t)) + 1.0);
		}
		rs.add("p1w1c22", x40, yCA);                                  //c22 相干信号A
		rs.add("p1w1c23", x40, yCB);                                  //c23 相干信号B
		rs.add("p1w1c24", { 0.0, 1.0, 2.0 }, { 1.0, 10.0, 100.0 });   //c24 对数 x 轴
		rs.add("p1w1c25", { 0.0, 1.0, 2.0 }, { 0.0, 1.0, 2.0 });      //c25 对数 y
		rs.add("p1w1c26", { 0.0, 1.0 }, { 3.1622776601683795, 31.622776601683793 }); //c26 查询 √10,10^1.5
		rs.add("p1w1c27", { 2.5 }, { 2.5 });                          //c27 akima 中点查询
		rs.add("p1w1c28", { 0.5 }, { 0.5 });                          //c28 样条中点查询
		rs.add("p1w1c29", { 0.0, 1.0, 2.0 }, { 2.0, 2.0, 2.0 });      //c29 常数 2
		rs.add("p1w1c30", {}, {});                                     //c30 空数据(错误路径)
		rs.add("p1w1c31", { 0.0, 1.0 }, { 1.0, 2.0, 3.0 });           //c31 x/y 长度不一致
		rs.add("p1w1c32", { 0.0, 1.0, 2.0 }, { 1.0, 0.0, 1.0 });      //c32 系数 x²+1
		rs.add("p1w1c33", { 0.0, 2.0, 1.0 }, { 1.0, 2.0, 3.0 });      //c33 横坐标非递增
		rs.add("p1w1c34", { 0.0, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0 },
			{ 2.0, 2.0, 2.0, 2.0, 2.0, 2.0, 2.0 });                   //c34 7点常数2
		//p2w1cN：本轮新增（官方 htm 语义验证数据，黄金值见 qa_reference.py 第 10 节起）
		{
			QVector<double> t256, yPSD;
			for (int k = 0; k < 256; ++k)
			{
				const double t = double(k) / 512.0;
				t256.push_back(t);
				yPSD.push_back(6.0 + 10.0 * std::cos(2.0 * kPi * 20.0 * t + kPi / 6.0)
					+ 8.0 * std::cos(2.0 * kPi * 48.0 * t + kPi / 3.0));
			}
			rs.add("p2w1c1", t256, yPSD);   //c1 psd5 官方算例（fs=512, 256 点）
			QVector<double> t128, yA;
			for (int k = 0; k < 128; ++k)
			{
				const double t = double(k) / 512.0;
				t128.push_back(t);
				yA.push_back(10.0 * std::cos(2.0 * kPi * 20.0 * t));
			}
			m_t128 = t128;
			rs.add("p2w1c2", t128, yA);     //c2 asdcal 10@20Hz（块 128 恰整周期）
			rs.add("p2w1c3", { 0.0, 1.0, 2.0, 3.0, 4.0 },
				{ 1.0, 2.0, 3.0, 4.0, 5.0 });             //c3 getval2 index_vec
			rs.add("p2w1c4", { 0.0, 1.0, 2.0, 3.0, 4.0 },
				{ 4.0, 5.0, 6.0, 7.0, 8.0 });             //c4 getval2 data_vec
			rs.add("p2w1c5", { 0.0, 1.0, 2.0 }, { 6.0, 7.0, 8.0 });  //c5 短 data_vec（越界错）
			rs.add("p2w1c6", { 0.0, 1.0, 2.0, 3.0, 4.0 },
				{ 6.0, 7.0, 8.0, 9.0, 10.0 });            //c6 不含查询值（未命中错）
			QVector<double> t16, yB, yBT;
			for (int k = 0; k < 16; ++k)
			{
				const double t = 0.5 * double(k);
				t16.push_back(t);
				yB.push_back(std::cos(2.0 * kPi * 0.25 * t));     //0.25Hz 整周期×2
				yBT.push_back(std::cos(2.0 * kPi * 0.25 * t) + t); //带线性趋势
			}
			m_t16 = t16;
			rs.add("p2w1c7", t16, yB);      //c7 batch 0.25Hz
			rs.add("p2w1c8", t16, yBT);     //c8 batchpolyfit 趋势+余弦
			rs.add("p2w1c9", { 0.0, 1.0 }, { 0.5, 0.5 });   //c9 FIR 系数 {0.5,0.5}
			rs.add("p2w1c10", { 0.0 }, { 1.0 });            //c10 IIR/FIR 系数 {1}
			rs.add("p2w1c11", { 0.0, 1.0, 2.0, 3.0, 4.0 },
				{ 1.0, 1.0, 1.0e6, 2.0, 2.0 });           //c11 suppress 官方示例
			rs.add("p2w1c12", { -1.0, 0.0, 0.5, 1.0, 1.5, 2.0, 3.0 },
				{ -1.0, 0.0, 0.5, 1.0, 1.5, 2.0, 3.0 });  //c12 mstep x 采样网格
			rs.add("p2w1c13", { 0.0, 1.0, 2.0, 3.0, 4.0 },
				{ 1.0, 2.0, 3.0, 4.0, 5.0 });             //c13 frf 5 点→8 谱线
			rs.add("p2w1c14", t128, QVector<double>(128, 5.0)); //c14 saefilter 常数5
			QVector<double> t100;
			for (int k = 0; k < 100; ++k)
				t100.push_back(0.01 * double(k));
			rs.add("p2w1c15", t100, t100);  //c15 saefilter fs=100<3.2·60
			rs.add("p2w1c16", { 0.0, 1.0, 2.0, 3.0, 4.0 },
				{ 0.0, 2.0, 4.0, 6.0, 8.0 });             //c16 resp 曲线 y=2x
			rs.add("p2w1c17", { 0.0, 1.0, 2.0 }, { 1.0, 3.0, 1.0 }); //c17 rps
			rs.add("p2w1c18", { 0.0, 1.0, 2.0, 3.0 },
				{ 1.0, 2.0, 3.0, 2.0 });                  //c18 getval2 首实例 index_vec
			rs.add("p2w1c19", { 0.0, 1.0, 2.0, 3.0 },
				{ 4.0, 5.0, 6.0, 7.0 });                  //c19 getval2 首实例 data_vec
			rs.add("p2w1c20", { 0.0, 1.0 }, { 1.0, 0.5 }); //c20 IIR 系数 {1,0.5}
			rs.add("p2w1c21", { 2.0, 1.0, 0.0 }, { 1.0, 2.0, 3.0 }); //c21 时间轴倒置
		}
	}
	const QList<CurveRefData> refsAll = rs.list;
	auto ev = [&refsAll](const char* expr, const QVector<double>& xs,
		QVector<double>& out) -> QString
	{
		QString err;
		mCurveExpressionEvaluator::evaluate(QString::fromUtf8(expr), refsAll, xs, out, err);
		return err;
	};

	// =============================================================================
	// 3. 统计聚合黄金值（statistics 矩公式）
	//    mean=Σx/n; median; rms=sqrt(Σx²/n); variance=Σ(x-mean)²/n（总体）;
	//    skewness g1=m3/m2^1.5; avgdev=Σ|x-mean|/n
	// =============================================================================
	std::printf("--- 3. 统计聚合\n");
	{
		QVector<double> o;
		QString err;
		//{1,2,3} (c3.y)
		err = ev("mean(p1w1c3.y)", { 0.0 }, o);
		checkQA(err.isEmpty(), "mean(c3) 求值");
		checkNearQA(o.value(0), 2.0, "mean{1,2,3}=2");
		err = ev("median(p1w1c3.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 2.0, "median{1,2,3}=2");
		err = ev("rms(p1w1c3.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 2.160246899469287, "rms{1,2,3}=sqrt(14/3)");
		err = ev("sum(p1w1c3.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 6.0, "sum{1,2,3}=6");
		err = ev("variance(p1w1c3.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 0.6666666666666666, "variance{1,2,3}=2/3 总体方差");
		err = ev("skewness(p1w1c3.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 0.0, "skewness{1,2,3}=0（对称）");
		err = ev("avgdev(p1w1c3.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 0.6666666666666666, "avgdev{1,2,3}=2/3");
		//pi 数字 16 点 (c2.y)
		err = ev("mean(p1w1c2.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 5.0, "mean(pi16)=5");
		err = ev("median(p1w1c2.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 5.0, "median(pi16)=5");
		err = ev("rms(p1w1c2.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 5.678908345800274, "rms(pi16)=sqrt(516/16)");
		err = ev("sum(p1w1c2.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 80.0, "sum(pi16)=80");
		err = ev("variance(p1w1c2.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 7.25, "variance(pi16)=116/16");
		err = ev("skewness(p1w1c2.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 0.15367890056031877, "skewness(pi16)=m3/m2^1.5");
		err = ev("avgdev(p1w1c2.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 2.25, "avgdev(pi16)=36/16");
		//PK7 (c19.y)
		err = ev("mean(p1w1c19.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 1.4285714285714286, "mean(PK7)=10/7");
		err = ev("median(p1w1c19.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 1.0, "median(PK7)=1");
		err = ev("rms(p1w1c19.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 1.7525491637693282, "rms(PK7)");
		err = ev("sum(p1w1c19.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 10.0, "sum(PK7)=10");
		err = ev("variance(p1w1c19.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 1.030612244897959, "variance(PK7)");
		err = ev("skewness(p1w1c19.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 0.19436011384133803, "skewness(PK7)");
		err = ev("avgdev(p1w1c19.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 0.9183673469387754, "avgdev(PK7)");
		//索引/过零
		err = ev("indexofmax(p1w1c2.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 5.0, "indexofmax(pi16)=5（首个 9）");
		err = ev("indexofmin(p1w1c2.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 1.0, "indexofmin(pi16)=1（首个 1）");
		err = ev("indexofmax(p1w1c19.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 5.0, "indexofmax(PK7)=5");
		err = ev("indexofmin(p1w1c19.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 0.0, "indexofmin(PK7)=0");
		err = ev("zerocrossings(p1w1c1.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 1.0, "zerocrossings(sin16)=1（π 处 0→负）");
		err = ev("zerocrossings(p1w1c4.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 2.0, "zerocrossings{-1,2,-3}=2");
		err = ev("zerocrossings(p1w1c17.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 0.0, "zerocrossings 单点=0");
		//积分/面积/质心（R63：integral 改累积梯形向量，首点 0）
		err = ev("integral(p1w1c3.x, p1w1c3.y)", { 0.0, 1.0, 2.0 }, o);
		checkVecNearQA(o, { 0.0, 1.5, 4.0 }, "integral{1,2,3}@{0,1,2} 累积={0,1.5,4}", 1e-9);
		{
			//sin16 累积梯形（Python 逐项复算，对称轴 502.73，末点=trapz 总和）
			const QVector<double> idx16q = { 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15 };
			err = ev("integral(p1w1c1.x, p1w1c1.y)", idx16q, o);
			checkVecNearQA(o, { 0.0, 19.134171618254488, 73.62368229583635,
				155.17299798072807, 251.36697460629242, 347.56095123185673,
				429.11026691674846, 483.59977759433036, 502.7339492125849,
				483.5997775943304, 429.11026691674857, 347.56095123185685,
				251.36697460629253, 155.1729979807282, 73.62368229583649,
				19.134171618254584 }, "integral(sin16) 累积梯形黄金值（末点=梯形和）", 1e-9);
		}
		err = ev("integral(p1w1c17.y, p1w1c17.x)", { 0.0 }, o);
		checkNearQA(o.value(0), 0.0, "integral 单点=[0]（首点 0）");
		//R63：signedarea/absarea 官方参数序 (indep_vec, dep_vec)
		err = ev("signedarea(p1w1c4.x, p1w1c4.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 0.0, "signedarea(indep,dep){0..2}+{-1,2,-3}=0");
		err = ev("absarea(p1w1c4.x, p1w1c4.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 4.0, "absarea(indep,dep)=trapz|y|=4");
		err = ev("absarea(p1w1c1.x, p1w1c1.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 986.3337268069151, "absarea(sin16)");
		err = ev("centroid(p1w1c3.y, p1w1c3.x)", { 0.0 }, o);
		checkNearQA(o.value(0), 1.25, "centroid=∫xy/∫y=5/4");
		//相关
		err = ev("correl(p1w1c2.y, p1w1c2.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 1.0, "correl 自相关=1");
		err = ev("correl(p1w1c2.y, p1w1c1.y)", { 0.0 }, o);
		checkNearQA(o.value(0), -0.45607872918988707, "correl(pi16,sin16) Pearson");
		//单点/嵌套
		err = ev("mean(p1w1c17.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 5.0, "mean 单点=该值");
		err = ev("variance(p1w1c17.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 0.0, "variance 单点=0");
		err = ev("rms(p1w1c17.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 5.0, "rms 单点=|值|");
		err = ev("avgdev(p1w1c17.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 0.0, "avgdev 单点=0");
		//R63：delta 改标量（末点-首点）；pi16 首末均为 3 → 0
		err = ev("delta(p1w1c2.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 0.0, "delta(pi16)=y[15]-y[0]=0（R63 官方标量口径）");
		err = ev("delta(p1w1c3.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 2.0, "delta{1,2,3}=3-1=2（官方 delta 口径）");
		err = ev("mean(cat(p1w1c3.y, p1w1c3.y))", { 0.0 }, o);
		checkNearQA(o.value(0), 2.0, "mean(cat(y,y))=2");
		err = ev("sum(cat(p1w1c3.y, p1w1c3.y))", { 0.0 }, o);
		checkNearQA(o.value(0), 12.0, "sum(cat(y,y))=12");
		//R63：polyfit 缺省=拟合曲线（均值=(-1+0+3)/3）
		err = ev("mean(polyfit(p1w1c14.x, p1w1c14.y, 2))", { 0.0 }, o);
		checkNearQA(o.value(0), 2.0 / 3.0, "mean(polyfit 拟合曲线)=(-1+0+3)/3");
		err = ev("max(p1w1c2.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 9.0, "max(pi16)=9（R63 向量聚合）");
		err = ev("min(p1w1c2.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 1.0, "min(pi16)=1（R63 向量聚合）");
	}

	// =============================================================================
	// 4. 向量变换（保长型：虚拟向量随横坐标插值，节点取值=精确黄金值）
	// =============================================================================
	std::printf("--- 4. 向量变换\n");
	{
		QVector<double> o;
		QString err;
		//R63：delta 改标量（y[15]-y[0]；Python：100·sin(15π/8)=-38.26834323650904）
		const QVector<double> idx16 = { 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15 };
		err = ev("delta(p1w1c1.y)", { 0.0 }, o);
		checkNearQA(o.value(0), -38.26834323650904,
			"delta(sin16)=y[15]-y[0]（R63 官方标量口径）", 1e-9);
		//R63：peaks 返回极值点索引向量（0 基仅内点；PK7={0,1,0.5,2,1,3,2.5}：
		//极大 idx {1,3,5}（≥两邻），极小 idx {2,4}（≤两邻））
		err = ev("peaks(p1w1c19.y)", { 0,1,2,3,4 }, o);
		checkVecNearQA(o, { 1.0, 2.0, 3.0, 4.0, 5.0 }, "peaks(PK7) 两者索引", 1e-12);
		err = ev("peaks(p1w1c19.y, 1)", { 0,1,2 }, o);
		checkVecNearQA(o, { 1.0, 3.0, 5.0 }, "peaks(PK7,1) 极大索引", 1e-12);
		err = ev("peaks(p1w1c19.y, -1)", { 0,1 }, o);
		checkVecNearQA(o, { 2.0, 4.0 }, "peaks(PK7,-1) 极小索引", 1e-12);
		//R63：fold 幅值折叠（首元素不变其余加倍，长度 M/2+1）
		err = ev("fold(p1w1c4.y)", { 0,1 }, o);
		checkVecNearQA(o, { -1.0, 4.0 }, "fold{-1,2,-3}={-1,4}（M/2+1=2）", 1e-12);
		err = ev("fold(p1w1c11.y)", { 0,1,2 }, o);
		checkVecNearQA(o, { 1.0, 4.0, 6.0 }, "fold{1,2,3,4}={1,4,6}（M/2+1=3）", 1e-12);
		//sort 升序（等长 → 插值采样，节点=精确）
		err = ev("sort(p1w1c4.y)", { 0,1,2 }, o);
		checkVecNearQA(o, { -3.0, -1.0, 2.0 }, "sort{-1,2,-3}", 1e-12);
		err = ev("sort(p1w1c20.y)", { 0,1,2,3,4,5 }, o);
		checkVecNearQA(o, { 1.0, 1.0, 2.0, 2.0, 2.0, 3.0 }, "sort(DUP)", 1e-12);
		//嵌套向量变换：sort(cat(...))（变长结果 → 按索引采样）
		//cat = {-1,2,-3,-1,2,-3} 升序排序 = {-3,-3,-1,-1,2,2}
		err = ev("sort(cat(p1w1c4.y, p1w1c4.y))", { 0,1,2,3,4,5 }, o);
		checkVecNearQA(o, { -3.0, -3.0, -1.0, -1.0, 2.0, 2.0 }, "sort(cat(...)) 嵌套索引采样", 1e-12);
		//曲线四则
		err = ev("curvesum(p1w1c3.y, p1w1c4.y)", { 0,1,2 }, o);
		checkVecNearQA(o, { 0.0, 4.0, 0.0 }, "curvesum{1,2,3}+{-1,2,-3}", 1e-12);
		err = ev("curveproduct(p1w1c3.y, p1w1c4.y)", { 0,1,2 }, o);
		checkVecNearQA(o, { -1.0, 4.0, -9.0 }, "curveproduct", 1e-12);
		err = ev("curveenv(p1w1c3.y, p1w1c4.y)", { 0,1,2 }, o);
		checkVecNearQA(o, { 1.0, 2.0, 3.0 }, "curveenv 上包络", 1e-12);
		err = ev("curveproduct(p1w1c3.y, p1w1c29.y)", { 0,1,2 }, o);
		checkVecNearQA(o, { 2.0, 4.0, 6.0 }, "curveproduct 常数2", 1e-12);
		err = ev("curveenv(p1w1c3.y, p1w1c29.y)", { 0,1,2 }, o);
		checkVecNearQA(o, { 2.0, 2.0, 3.0 }, "curveenv{1,2,3} vs 常数2（等长约定）", 1e-12);
		//cat/catoffset（变长 → 索引采样）
		err = ev("cat(p1w1c3.y, p1w1c3.y)", { 0,1,2,3,4,5 }, o);
		checkVecNearQA(o, { 1.0, 2.0, 3.0, 1.0, 2.0, 3.0 }, "cat 拼接", 1e-12);
		//越界取末值约定
		err = ev("cat(p1w1c3.y, p1w1c3.y)", { 0,1,2,3,4,5,6,7,8 }, o);
		checkVecNearQA(o, { 1.0, 2.0, 3.0, 1.0, 2.0, 3.0, 3.0, 3.0, 3.0 },
			"cat 索引越界取末值", 1e-12);
		err = ev("catoffset(p1w1c3.y, p1w1c3.y, 10)", { 0,1,2,3,4,5 }, o);
		checkVecNearQA(o, { 1.0, 2.0, 3.0, 11.0, 12.0, 13.0 }, "catoffset 偏移10", 1e-12);
		//subrange 闭区间 [i,j]，越界夹取
		err = ev("subrange(p1w1c2.y, 2, 4)", { 0,1,2 }, o);
		checkVecNearQA(o, { 4.0, 1.0, 5.0 }, "subrange(2..4)", 1e-12);
		err = ev("subrange(p1w1c2.y, -5, 1)", { 0,1 }, o);
		checkVecNearQA(o, { 3.0, 1.0 }, "subrange 负起点夹取", 1e-12);
		err = ev("subrange(p1w1c2.y, 14, 99)", { 0,1 }, o);
		checkVecNearQA(o, { 9.0, 3.0 }, "subrange 终点越界夹取", 1e-12);
		//remove_succ_dup_indx：相邻等值点后续者索引
		err = ev("remove_succ_dup_indx(p1w1c20.y)", { 0,1,2 }, o);
		checkVecNearQA(o, { 1.0, 3.0, 4.0 }, "remove_succ_dup_indx={1,3,4}", 1e-12);
		//size/numpts
		err = ev("size(p1w1c1.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 16.0, "size=16");
		err = ev("numpts(p1w1c1.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 16.0, "numpts=16");
		//单点 delta
		err = ev("delta(p1w1c17.y)", { 0.0 }, o);
		checkVecNearQA(o, { 0.0 }, "delta 单点=[0]", 1e-12);
	}

	// =============================================================================
	// 5. 插值/拟合/求根（教科书公式黄金值）
	// =============================================================================
	std::printf("--- 5. 插值/拟合\n");
	{
		QVector<double> o;
		QString err;
		//lininterp: 线性 y=x+1 在 0.5/1.5 → 1.5/2.5（变长结果 → 索引采样）
		err = ev("lininterp(p1w1c3.x, p1w1c3.y, p1w1c8.y)", { 0.0, 1.0 }, o);
		checkVecNearQA(o, { 1.5, 2.5 }, "lininterp 0.5/1.5", 1e-12);
		//spline 自然三次样条：线性数据退化线性
		err = ev("spline(p1w1c3.x, p1w1c3.y, p1w1c8.y)", { 0.0, 1.0 }, o);
		checkVecNearQA(o, { 1.5, 2.5 }, "spline 线性数据 0.5/1.5", 1e-12);
		//spline 三点 (0,0),(1,1),(2,0)：三弯矩 d2=[0,-3,0]（Python 精确）
		//S(q)=a·y0+b·y1+((a³-a)d2_0+(b³-b)d2_1)h²/6, a=b=0.5 → S(0.5)=0.6875
		err = ev("spline(p1w1c10.x, p1w1c10.y, p1w1c10.x)", { 0.0, 1.0, 2.0 }, o);
		checkVecNearQA(o, { 0.0, 1.0, 0.0 }, "spline 节点取原值", 1e-12);
		err = ev("spline(p1w1c10.x, p1w1c10.y, p1w1c28.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 0.6875, "spline S(0.5)=0.6875（d2[1]=-3）");
		//akima 5 点 (0,1,0,1,0)：斜率 m=[3,0,0,0,-3]（Python 手算）
		//区间[2,3]: c2=3, c3=-2 → p(0.5)=0.5, p'(0.5)=1.5
		err = ev("akima(p1w1c9.x, p1w1c9.y, p1w1c9.x)", { 0.0, 1.0, 2.0, 3.0, 4.0 }, o);
		checkVecNearQA(o, { 0.0, 1.0, 0.0, 1.0, 0.0 }, "akima 节点取原值", 1e-12);
		err = ev("akima(p1w1c9.x, p1w1c9.y, p1w1c27.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 0.5, "akima p(2.5)=0.5");
		err = ev("akimaderivative(p1w1c9.x, p1w1c9.y, p1w1c27.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 1.5, "akimaderivative p'(2.5)=1.5");
		//logint: log10 域线性插值: √10→0.5, 10^1.5→1.5
		err = ev("logint(p1w1c24.y, p1w1c25.y, p1w1c26.y)", { 0.0, 1.0 }, o);
		checkVecNearQA(o, { 0.5, 1.5 }, "logint 对数域插值", 1e-12);
		//R63：polyfit 缺省/flag=0=拟合曲线（精确拟合=原数据），flag=1=升幂系数
		//(x={0,1,2}, y={-1,0,3}) 精确过 y=x²-1（fractions 法方程精确解）
		err = ev("polyfit(p1w1c14.x, p1w1c14.y, 2)", { 0.0, 1.0, 2.0 }, o);
		checkVecNearQA(o, { -1.0, 0.0, 3.0 }, "polyfit 缺省=拟合曲线（=原数据）", 1e-9);
		err = ev("polyfit(p1w1c14.x, p1w1c14.y, 2, 1)", { 0.0, 1.0, 2.0 }, o);
		checkVecNearQA(o, { -1.0, 0.0, 1.0 }, "polyfit flag=1 升幂系数 [-1,0,1]", 1e-9);
		//polyval(polyfit(...,1)): 链式
		err = ev("polyval(polyfit(p1w1c14.x, p1w1c14.y, 2, 1), p1w1c3.x)", { 0.0, 1.0, 2.0 }, o);
		checkVecNearQA(o, { -1.0, 0.0, 3.0 }, "polyval(polyfit(...,1))=x²-1", 1e-9);
		//官方基准形态：y=2+3x 类精确线性 → polyfit(x,y,1)≈y、polyfit(x,y,1,1)≈系数
		err = ev("polyfit(p1w1c3.x, p1w1c3.y, 1)", { 0.0, 1.0, 2.0 }, o);
		checkVecNearQA(o, { 1.0, 2.0, 3.0 }, "polyfit 线性数据拟合曲线=原数据", 1e-9);
		err = ev("polyfit(p1w1c3.x, p1w1c3.y, 1, 1)", { 0.0, 1.0 }, o);
		checkVecNearQA(o, { 1.0, 1.0 }, "polyfit flag=1 线性系数 {1,1}", 1e-9);
		err = ev("polyfit(p1w1c14.x, p1w1c14.y, 21)", { 0.0 }, o);
		checkContainsQA(err, "上限", "错误: polyfit 阶数超上限 20（R63）");
		//polyroots x²-1 → ±1（Durand-Kerner，顺序无关断言）
		err = ev("polyrootsreal(p1w1c15.y)", { 0.0, 1.0 }, o);
		checkQA(err.isEmpty() && o.size() == 2
			&& std::fabs(std::fabs(o.at(0)) - 1.0) < 1e-8
			&& std::fabs(std::fabs(o.at(1)) - 1.0) < 1e-8, "polyrootsreal(x²-1)=±1");
		err = ev("polyrootsimag(p1w1c15.y)", { 0.0, 1.0 }, o);
		checkQA(err.isEmpty() && o.size() == 2
			&& std::fabs(o.at(0)) < 1e-8 && std::fabs(o.at(1)) < 1e-8, "polyrootsimag(x²-1)=0");
		//polyroots x²+1 → ±i
		err = ev("polyrootsreal(p1w1c32.y)", { 0.0, 1.0 }, o);
		checkQA(err.isEmpty() && o.size() == 2
			&& std::fabs(o.at(0)) < 1e-8 && std::fabs(o.at(1)) < 1e-8, "polyrootsreal(x²+1)=0");
		err = ev("polyrootsimag(p1w1c32.y)", { 0.0, 1.0 }, o);
		checkQA(err.isEmpty() && o.size() == 2
			&& std::fabs(std::fabs(o.at(0)) - 1.0) < 1e-8
			&& std::fabs(std::fabs(o.at(1)) - 1.0) < 1e-8, "polyrootsimag(x²+1)=±1");
		//expfit: 理想指数 y=2e^{0.3x} → 缺省返回原数据（按签名 expfit(x,y)）
		err = ev("expfit(p1w1c13.x, p1w1c13.y)", { 0.0, 1.0, 2.0, 3.0 }, o);
		checkVecNearQA(o, { 2.0, 2.6997176151520064, 3.6442376007810178, 4.919206222313899 },
			"缺陷修复回归B2: expfit(x,y) 按签名拟合（此前第2参数被忽略）", 1e-6);
		//R63：flag=1 → [a, b, 平均偏差]（理想数据 a=2/b=0.3/平均偏差≈0）
		err = ev("expfit(p1w1c13.x, p1w1c13.y, 1)", { 0.0 }, o);
		checkNearQA(o.value(0), 2.0, "expfit flag=1 返回 a=2", 1e-6);
		//curvesync: 按 xref 重采样 y=x+1
		err = ev("curvesync(p1w1c3.y, p1w1c8.y)", { 0.0, 1.0 }, o);
		checkVecNearQA(o, { 1.5, 2.5 }, "curvesync 重采样 0.5/1.5", 1e-12);
		err = ev("curvesync(p1w1c3.y, p1w1c17.y)", { 0.0 }, o);
		checkVecNearQA(o, { 3.0 }, "curvesync 区间外取端点", 1e-12);
	}

	// =============================================================================
	// 6. 频谱与信号处理（O(n²) DFT 黄金值，R63 全长口径）
	//    X[k]=Σ x[t]e^{-2πikt/N}；fft 族全长双边谱缺省不归一（dft 族长度=N）；
	//    相位=atan2(Im,Re) 弧度
	// =============================================================================
	std::printf("--- 6. 频谱/DSP\n");
	{
		QVector<double> o;
		QString err;
		const QVector<double> idx16s = { 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15 };
		//R63：fft 族全长双边谱（16 bins，X[1]=-800i/X[15]=+800i，缺省不除 N）
		err = ev("fftmag(p1w1c1.y)", idx16s, o);
		checkQA(err.isEmpty() && o.size() == 16, "fftmag 全长 16 bins");
		checkNearQA(o.value(1), 800.0, "fftmag[1]=800（缺省不除 N）", 1e-8);
		checkNearQA(o.value(15), 800.0, "fftmag[15]=800（双边镜像）", 1e-6);
		bool tiny = true;
		for (int k : {0, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14})
			tiny = tiny && std::fabs(o.value(k)) < 1e-6;
		checkQA(tiny, "fftmag 其余 bins≈0");
		//谱输出按采样索引对位：bin1 须在全索引采样的第 1 位取（单点 {1} 是第 0 位）
		err = ev("fftmag(p1w1c1.y, 1)", idx16s, o);
		checkNearQA(o.value(1), 50.0, "fftmag(vec,1) normalize=1 时÷N=50", 1e-8);
		//fftreal: 正弦谱实部全为 0（全长 16 bins）
		err = ev("fftreal(p1w1c1.y)", idx16s, o);
		tiny = true;
		for (int k = 0; k < 16; ++k)
			tiny = tiny && std::fabs(o.value(k)) < 1e-9;
		checkQA(tiny, "fftreal 全部≈0");
		//fftimag: bin1=-800、bin15=+800（原始谱，无 2/16 缩放）
		err = ev("fftimag(p1w1c1.y)", idx16s, o);
		checkNearQA(o.value(1), -800.0, "fftimag[1]=-800（R63 不归一）", 1e-8);
		checkNearQA(o.value(15), 800.0, "fftimag[15]=+800", 1e-6);
		//fftphase: bin1=-π/2、bin15=+π/2（弧度）
		err = ev("fftphase(p1w1c1.y)", idx16s, o);
		checkNearQA(o.value(1), -1.5707963267948966, "fftphase[1]=-pi/2", 1e-9);
		checkNearQA(o.value(15), 1.5707963267948966, "fftphase[15]=+pi/2", 1e-8);
		//dft（直接法）全长 N 点，与 fft 全长一致（R63：长度=N 不补零不归一）
		err = ev("dftmag(p1w1c1.y)", idx16s, o);
		checkQA(err.isEmpty() && o.size() == 16, "dftmag 全长 16 点（R63 长度=N）");
		checkNearQA(o.value(1), 800.0, "dftmag[1]=800（不归一）", 1e-8);
		checkNearQA(o.value(15), 800.0, "dftmag[15]=800", 1e-6);
		err = ev("dftimag(p1w1c1.y)", idx16s, o);
		checkNearQA(o.value(1), -800.0, "dftimag[1]=-800", 1e-8);
		err = ev("dftphase(p1w1c1.y)", idx16s, o);
		checkNearQA(o.value(1), -1.5707963267948966, "dftphase[1]=-pi/2", 1e-9);
		//ifft(idft) 双参全长谱 → 逆变换实部 = 原信号（R63 官方口径）
		err = ev("ifft(fftreal(p1w1c1.y), fftimag(p1w1c1.y))", idx16s, o);
		checkQA(err.isEmpty() && o.size() == 16, "ifft(real,imag) 还原 16 点");
		{
			bool ok = true;
			for (int k = 0; k < 16; ++k)
				ok = ok && std::fabs(o.value(k) - 100.0 * std::sin(kPi * k / 8.0)) < 1e-6;
			checkQA(ok, "ifft(fftreal,fftimag)(sin)=100·sin(2πk/16)");
		}
		err = ev("idft(fftreal(p1w1c1.y), fftimag(p1w1c1.y))", idx16s, o);
		checkQA(err.isEmpty() && o.size() == 16
			&& std::fabs(o.value(4) - 100.0 * std::sin(kPi / 2.0)) < 1e-6,
			"idft(real,imag) 与 ifft 同语义（R63）");
		//hilbert: 包络=|解析信号|，纯正弦恒等于幅值 100（R63 官方包络口径）
		err = ev("hilbert(p1w1c1.y)", idx16s, o);
		{
			bool ok = err.isEmpty() && o.size() == 16;
			for (int k = 0; ok && k < 16; ++k)
				ok = std::fabs(o.value(k) - 100.0) < 1e-6;
			checkQA(ok, "hilbert 包络恒等于幅值 100");
		}
		//psd 周期图（R63 双参官方口径）：10·cos(2πt/8) 32 点 Δt=1 →
		//|X[4]|=|X[28]|=160，P=|X|²·Δt/N=800（Python 独立复算）。谱输出无实数
		//横坐标、按采样索引对位：0..31 全索引采样后按位取 bin
		{
			QVector<double> idx32;
			for (int i = 0; i < 32; ++i)
				idx32.push_back(double(i));
			err = ev("psd(p1w1c21.x, p1w1c21.y)", idx32, o);
			checkQA(err.isEmpty() && o.size() == 32, "psd(cos32) 全长 32 bins");
			checkVecNearQA({ o.value(0), o.value(4), o.value(28) }, { 0.0, 800.0, 800.0 },
				"psd(cos32) 周期图 P0=0/P4=800/P28=800", 1e-6);
		}
		//coherence（R63 官方 4 参签名）：块平均 |Sxy|²/(Sxx·Syy)，bs=8/ov=4 →
		//9 块、输出 8 bins（≥块长最小 2 的幂）；黄金值 Python O(n²) DFT 独立复算
		err = ev("coherence(p1w1c22.y, p1w1c23.y, 8, 4)", { 0,1,2,3,4,5,6,7 }, o);
		checkVecNearQA(o, { 5.8457860751300015e-05, 0.006574623138985718,
			0.02863437147945158, 0.04578155972370969, 0.05144447884296251,
			0.04578155972370963, 0.028634371479451567, 0.00657462313898575 },
			"coherence(A,B,8,4) 块平均黄金值", 1e-8);
		//自相干 = 1（官方："if input and output are the same, coherence is 1"）
		err = ev("coherence(p1w1c1.y, p1w1c1.y, 8, 4)", { 0,1,2,3,4 }, o);
		{
			bool ok = err.isEmpty() && o.size() == 5;
			for (int k = 0; ok && k < 5; ++k)
				ok = std::fabs(o.value(k) - 1.0) < 1e-9;
			checkQA(ok, "coherence 自相干=1");
		}
		//循环互相关（文档式 c[lag]=Σ a[t]·b[(t+lag)%n]；黄金值 Python 直算）
		//a={1,2,3,4}, b={0,1,0,0}: lag0=2, lag1=1(a0·b1), lag2=4(a3·b1), lag3=3(a2·b1)
		err = ev("dcorr(p1w1c11.y, p1w1c12.y)", { 0,1,2,3 }, o);
		checkVecNearQA(o, { 2.0, 1.0, 4.0, 3.0 }, "dcorr 直接求和=文档式", 1e-12);
		err = ev("fcorr(p1w1c11.y, p1w1c12.y)", { 0,1,2,3 }, o);
		checkVecNearQA(o, { 2.0, 1.0, 4.0, 3.0 },
			"缺陷修复回归B1: fcorr(FFT, IDFT(conj(A)·B)) 应等于文档式", 1e-12);
		//反方向交叉验证：fcorr(a,b) 恰为 dcorr(b,a)（证明方向倒置）
		err = ev("dcorr(p1w1c12.y, p1w1c11.y)", { 0,1,2,3 }, o);
		checkVecNearQA(o, { 2.0, 3.0, 4.0, 1.0 }, "dcorr(b,a) 反方向", 1e-12);
		//窗函数（对称定义，分母 n-1；Python 黄金值，I0 级数）
		const QVector<double> idx8 = { 0,1,2,3,4,5,6,7 };
		err = ev("blackman(8)", idx8, o);
		checkVecNearQA(o, { 0.0, 0.09045342435412804, 0.45918295754596355,
			0.9203636180999081, 0.9203636180999083, 0.45918295754596383,
			0.09045342435412812, 0.0 }, "blackman(8) 0.42-0.5c+0.08c2", 1e-12);
		err = ev("hamming(8)", idx8, o);
		checkVecNearQA(o, { 0.08000000000000002, 0.25319469114498255, 0.6423596296199047,
			0.9544456792351128, 0.9544456792351128, 0.6423596296199048,
			0.25319469114498266, 0.08000000000000002 }, "hamming(8) 0.54-0.46c", 1e-12);
		err = ev("hanning(8)", idx8, o);
		checkVecNearQA(o, { 0.0, 0.1882550990706332, 0.6112604669781572,
			0.9504844339512095, 0.9504844339512095, 0.6112604669781573,
			0.1882550990706333, 0.0 }, "hanning(8) 0.5(1-c)", 1e-12);
		err = ev("kaiser(8, 2)", idx8, o);
		checkVecNearQA(o, { 0.4386762798370488, 0.6813242630163212, 0.8768399053044084,
			0.9858225062008237, 0.9858225062008237, 0.8768399053044084,
			0.6813242630163212, 0.4386762798370488 }, "kaiser(8,2) I0 级数", 1e-12);
		err = ev("parzen(8)", idx8, o);
		checkVecNearQA(o, { 0.0, 0.0466472303206997, 0.370262390670554,
			0.8950437317784257, 0.8950437317784257, 0.370262390670554,
			0.0466472303206997, 0.0 }, "parzen(8) 分段三次", 1e-12);
		err = ev("welch(8)", idx8, o);
		checkVecNearQA(o, { 0.0, 0.4897959183673469, 0.8163265306122449,
			0.9795918367346939, 0.9795918367346939, 0.8163265306122449,
			0.4897959183673469, 0.0 }, "welch(8) 1-r²", 1e-12);
		//窗边界
		err = ev("blackman(1)", { 0.0 }, o);
		checkVecNearQA(o, { 1.0 }, "blackman(1)={1}", 1e-12);
		err = ev("hamming(2)", { 0.0, 1.0 }, o);
		checkVecNearQA(o, { 0.08000000000000002, 0.08000000000000002 }, "hamming(2) 双端点值", 1e-12);
		err = ev("kaiser(4, 0)", { 0.0, 1.0, 2.0, 3.0 }, o);
		checkVecNearQA(o, { 1.0, 1.0, 1.0, 1.0 }, "kaiser(4,0) 全 1", 1e-12);
	}

	// =============================================================================
	// 7. 矩阵（2x2 闭式：det=ad-bc; inv=1/det·[d -b; -c a]; eig=(tr±√(tr²-4det))/2）
	// =============================================================================
	std::printf("--- 7. 矩阵\n");
	{
		QVector<double> o;
		QString err;
		err = ev("determinant(p1w1c5.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 10.0, "det[4 1;2 3]=10");
		err = ev("determinant(p1w1c6.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 6.0, "det diag(2,3)=6");
		err = ev("determinant(p1w1c7.y)", { 0.0 }, o);
		checkNearQA(o.value(0), 0.0, "det 奇异阵=0");
		err = ev("inverse(p1w1c5.y)", { 0,1,2,3 }, o);
		checkVecNearQA(o, { 0.3, -0.1, -0.2, 0.4 }, "inverse[4 1;2 3]", 1e-12);
		//特征值（顺序无关）：eig [[4,1],[2,3]] = {5,2}
		err = ev("eigvalreal(p1w1c5.y)", { 0.0, 1.0 }, o);
		const double l0 = o.value(0), l1 = o.value(1);
		checkQA(err.isEmpty() && ((std::fabs(l0 - 5.0) < 1e-6 && std::fabs(l1 - 2.0) < 1e-6)
			|| (std::fabs(l0 - 2.0) < 1e-6 && std::fabs(l1 - 5.0) < 1e-6)),
			"eigvalreal={5,2}（(tr±√49)/2）");
		err = ev("eigvalimag(p1w1c5.y)", { 0.0, 1.0 }, o);
		checkQA(std::fabs(o.value(0)) < 1e-6 && std::fabs(o.value(1)) < 1e-6, "eigvalimag≈0");
		//特征向量：A·v_k = λ_k·v_k（顺序与 eigval 一致）；实现约定为"按模最大分量
		//规整为实数 1"（非单位 2-范数），故检查 v[imax]==1 与特征方程成立
		err = ev("eigvecreal(p1w1c5.y)", { 0,1,2,3 }, o);
		checkQA(err.isEmpty() && o.size() == 4, "eigvecreal 4 元素（列主序展平）");
		const double A[2][2] = { { 4.0, 1.0 }, { 2.0, 3.0 } };
		for (int k = 0; k < 2; ++k)
		{
			const double v0 = o.value(0 * 2 + k), v1 = o.value(1 * 2 + k);
			const int imax = (std::fabs(v0) >= std::fabs(v1)) ? 0 : 1;
			checkNearQA(imax == 0 ? v0 : v1, 1.0, "特征向量按模最大分量=1", 1e-9);
			checkNearQA(A[0][0] * v0 + A[0][1] * v1, (k == 0 ? l0 : l1) * v0,
				"A·v=λ·v 第一行", 1e-6);
			checkNearQA(A[1][0] * v0 + A[1][1] * v1, (k == 0 ? l0 : l1) * v1,
				"A·v=λ·v 第二行", 1e-6);
		}
		err = ev("eigvecimag(p1w1c5.y)", { 0,1,2,3 }, o);
		checkQA(err.isEmpty() && o.size() == 4, "eigvecimag 返回");
		bool tinyM = true;
		for (double v : o)
			tinyM = tinyM && std::fabs(v) < 1e-6;
		checkQA(tinyM, "eigvecimag 实矩阵虚部≈0");
	}

	// =============================================================================
	// 8. 文件读取映射 / 工程评价
	// =============================================================================
	std::printf("--- 8. 映射/工程评价\n");
	{
		QVector<double> o;
		QString err;
		err = ev("curvex(p1w1c3.y)", { 0.0, 1.0, 2.0 }, o);
		checkVecNearQA(o, { 0.0, 1.0, 2.0 }, "curvex=引用横坐标", 1e-12);
		err = ev("curvey(p1w1c3.x)", { 0.0, 1.0, 2.0 }, o);
		checkVecNearQA(o, { 0.0, 1.0, 2.0 }, "curvey=引用取值", 1e-12);
		//intercepts: {-1,2,-3}@{0,1,2}: 段内线性求交 1/3 与 1.4（Python 精确）
		err = ev("intercepts(p1w1c4.y, p1w1c4.x)", { 0.0, 1.0 }, o);
		checkVecNearQA(o, { 0.3333333333333333, 1.4 }, "intercepts 零线交点", 1e-12);
		//intersect: PK7 vs 常数2: 差曲线{-2,-1,-1.5,0,-1,1,0.5} → 节点零 x=3 与插值交 x=4.5
		//（黄金值 {3, 4.5}：该输入 b=3 点 < a=7 点会先触发 xfIntersect 越界读缺陷
		//（Debug 下 Qt 断言中止），故移入 tst_mCurveMathQA_oob 复现目标，此处不断言）
		//intersect 节点零点: {1,2,3} vs 常数2 → 差曲线{-1,0,1} → x=1（等长输入安全）
		err = ev("intersect(p1w1c3.y, p1w1c29.y)", { 0.0 }, o);
		checkVecNearQA(o, { 1.0 }, "intersect 节点恰零", 1e-12);
		//缺陷修复回归BUG-1：b 短于 a 直接报错（此前为越界读，见 qa_oob_repro）
		err = ev("intersect(p1w1c19.y, p1w1c29.y)", { 0.0 }, o);
		checkContainsQA(err, "点数须一致", "缺陷修复回归BUG-1: intersect 7点 vs 3点 报长度错");
		//等长交点黄金值（BUG-1 修复前无法安全断言）：PK7 vs 7点常数2
		//差曲线{-2,-1,-1.5,0,-1,1,0.5} → 节点零 x=3 与插值交点 x=4.5
		err = ev("intersect(p1w1c19.y, p1w1c34.y)", { 0.0, 1.0 }, o);
		checkVecNearQA(o, { 3.0, 4.5 }, "intersect 两曲线交点 {3,4.5}", 1e-12);
	}

	// =============================================================================
	// 9. 错误路径（求值器 + 函数级校验）
	// =============================================================================
	std::printf("--- 9. 错误路径\n");
	{
		QVector<double> o;
		QString err;
		err = ev("mean(p1w1c30.y)", { 0.0 }, o);
		checkContainsQA(err, "无有效数据", "错误: 空数据引用");
		err = ev("mean(p1w1c31.y)", { 0.0 }, o);
		checkContainsQA(err, "无有效数据", "错误: x/y 长度不一致引用");
		err = ev("p9w9c9.y", { 0.0 }, o);
		checkContainsQA(err, "引用向量无数据", "错误: 引用缺数据");
		{
			QVector<double> out;
			QString e2;
			mCurveExpressionEvaluator::evaluate(QStringLiteral("x"),
				refsAll, QVector<double>{}, out, e2);
			checkContainsQA(e2, "X 采样序列为空", "错误: 空采样序列");
		}
		err = ev("pdf(p1w1c1.y)", { 0.0 }, o);
		checkContainsQA(err, "整向量函数", "错误: pdf 缺区间数实参（1 参不匹配必填 2 参）");
		err = ev("mean(p1w1c3.y*2)", { 0.0 }, o);
		checkContainsQA(err, "整向量函数", "错误: 非引用实参 mean(y*2)");
		err = ev("polyfit(p1w1c14.x, p1w1c14.y, 1.5)", { 0.0 }, o);
		checkContainsQA(err, "阶数须为非负整数", "错误: polyfit 非整数阶");
		err = ev("polyfit(p1w1c14.x, p1w1c14.y, 5)", { 0.0 }, o);
		checkContainsQA(err, "不足拟合阶数", "错误: polyfit 点数不足");
		err = ev("polyfit(p1w1c2.x, p1w1c3.y, 1)", { 0.0 }, o);
		checkContainsQA(err, "长度不一致", "错误: polyfit x/y 长度不一致");
		err = ev("hamming(0)", { 0.0 }, o);
		checkContainsQA(err, "窗长度", "错误: 窗长度 0");
		err = ev("subrange(p1w1c2.y, 5, 2)", { 0.0 }, o);
		checkContainsQA(err, "区间无效", "错误: subrange 区间倒置");
		err = ev("akima(p1w1c3.x, p1w1c3.y, p1w1c3.x)", { 0.0 }, o);
		checkContainsQA(err, "至少需要 5 个数据点", "错误: akima 点数不足");
		err = ev("spline(p1w1c17.x, p1w1c17.y, p1w1c17.x)", { 0.0 }, o);
		checkContainsQA(err, "至少需要 2 个数据点", "错误: spline 单点");
		err = ev("lininterp(p1w1c16.y, p1w1c3.y, p1w1c8.y)", { 0.0 }, o);
		checkContainsQA(err, "严格递增", "错误: lininterp x 非递增");
		err = ev("spline(p1w1c16.y, p1w1c3.y, p1w1c8.y)", { 0.0 }, o);
		checkContainsQA(err, "严格递增", "错误: spline x 非递增");
		err = ev("logint(p1w1c3.x, p1w1c3.y, p1w1c3.x)", { 0.0 }, o);
		checkContainsQA(err, "均为正数", "错误: logint 含非正 x");
		err = ev("expfit(p1w1c4.y, p1w1c4.y)", { 0.0 }, o);
		checkContainsQA(err, "正值样本", "错误: expfit 正值样本不足");
		err = ev("skewness(p1w1c18.y)", { 0.0 }, o);
		checkContainsQA(err, "至少需要 3 个数据点", "错误: skewness 点数<3");
		err = ev("skewness(p1w1c29.y)", { 0.0 }, o);
		checkContainsQA(err, "非零离散度", "错误: skewness 零离散度");
		err = ev("correl(p1w1c17.y, p1w1c17.y)", { 0.0 }, o);
		checkContainsQA(err, "至少需要 2 个数据点", "错误: correl 单点");
		err = ev("correl(p1w1c2.y, p1w1c3.y)", { 0.0 }, o);
		checkContainsQA(err, "长度不一致", "错误: correl 长度不一致");
		err = ev("fcorr(p1w1c2.y, p1w1c3.y)", { 0.0 }, o);
		checkContainsQA(err, "长度不一致", "错误: fcorr 长度不一致");
		err = ev("coherence(p1w1c2.y, p1w1c3.y)", { 0.0 }, o);
		checkContainsQA(err, "整向量函数", "错误: coherence 缺块长/重叠实参（R63 四参签名）");
		err = ev("ifft(p1w1c17.y)", { 0.0 }, o);
		checkContainsQA(err, "整向量函数", "错误: ifft 缺 imag 实参（R63 双参签名）");
		err = ev("psd(p1w1c17.y)", { 0.0 }, o);
		checkContainsQA(err, "整向量函数", "错误: psd 缺 amplitude 实参（R63 双参签名）");
		err = ev("psd(p1w1c17.x, p1w1c17.y)", { 0.0 }, o);
		checkContainsQA(err, "至少需要 2 个数据点", "错误: psd 单点（R63）");
		err = ev("psd(p1w1c2.y, p1w1c3.y)", { 0.0 }, o);
		checkContainsQA(err, "长度不一致", "错误: psd time/amplitude 长度不一致");
		err = ev("ifft(p1w1c1.y, p1w1c3.y)", { 0.0 }, o);
		checkContainsQA(err, "长度不一致", "错误: ifft real/imag 长度不一致");
		err = ev("saefilt95(p1w1c17.x, p1w1c17.y, 100, 0, 3)", { 0.0 }, o);
		checkContainsQA(err, "至少需要 2 个数据点", "错误: saefilt95 单点");
		err = ev("saefilt95(p1w1c2.x, p1w1c2.y, 100, 0, 5)", { 0.0 }, o);
		checkContainsQA(err, "direction", "错误: saefilt95 非法 direction");
		err = ev("saefilt95(p1w1c2.x, p1w1c2.y, -1, 0, 3)", { 0.0 }, o);
		checkContainsQA(err, "正数", "错误: saefilt95 非正滤波频率");
		err = ev("saefilt95(p1w1c2.x, p1w1c2.y, 100, 99, 3)", { 0.0 }, o);
		checkContainsQA(err, "不得超过", "错误: saefilt95 padding 超响应长度");
		err = ev("integral(p1w1c2.y, p1w1c3.y)", { 0.0 }, o);
		checkContainsQA(err, "长度不一致", "错误: integral indep/dep 长度不一致");
		err = ev("derivative(p1w1c17.x, p1w1c17.y)", { 0.0 }, o);
		checkContainsQA(err, "至少需要 2 个数据点", "错误: derivative 单点");
		err = ev("inverse(p1w1c7.y)", { 0.0 }, o);
		checkContainsQA(err, "奇异", "错误: 奇异阵求逆");
		err = ev("determinant(p1w1c3.y)", { 0.0 }, o);
		checkContainsQA(err, "完全平方数", "错误: 非方阵长度");
		err = ev("polyrootsreal(p1w1c17.y)", { 0.0 }, o);
		checkContainsQA(err, "无常根", "错误: 常数多项式求根");
		err = ev("intersect(p1w1c33.y, p1w1c29.y)", { 0.0 }, o);
		checkContainsQA(err, "严格递增", "错误: intersect 参考横坐标非递增");
		//validate 入口
		{
			QString e2;
			const bool ok = mCurveExpressionEvaluator::validate(QStringLiteral("2*x"),
				refsAll, e2);
			checkQA(ok && e2.isEmpty(), "validate 合法表达式");
			checkQA(mCurveExpressionEvaluator::validate(QStringLiteral("pdf(p1w1c2.y, 4)"),
				refsAll, e2) && e2.isEmpty(), "validate pdf 合法调用（本轮转正）");
			mCurveExpressionEvaluator::validate(QStringLiteral("pdf(p1w1c2.y)"),
				refsAll, e2);
			checkContainsQA(e2, "整向量函数", "validate pdf 缺区间数实参报错");
			mCurveExpressionEvaluator::validate(QStringLiteral("p9w9c9.y"),
				refsAll, e2);
			checkContainsQA(e2, "引用向量无数据", "validate 缺数据报错");
		}
	}

	// =============================================================================
	// 10. 本轮新增（官方 htm 语义，黄金值 qa_reference.py 第 10 节起独立复算）
	// =============================================================================
	std::printf("--- 10. cdf/invcdf（标准正态，官方示例）\n");
	checkNearQA(evalConstQA("cdf(0)"), 0.5, "官方示例 cdf(0)=0.5", 1e-15);
	checkNearQA(evalConstQA("cdf(1.96)"), 0.9750021048517796, "cdf(1.96)=Φ(1.96)（NormalDist 独立）", 1e-12);
	checkNearQA(evalConstQA("cdf(-1.5)"), 0.06680720126885809, "cdf(-1.5)=0.066807", 1e-12);
	checkNearQA(evalConstQA("invcdf(0.5)"), 0.0, "官方示例 invcdf(0.5)=0", 1e-15);
	checkNearQA(evalConstQA("invcdf(0.975)"), 1.9599639845400536, "invcdf(0.975)=1.95996（牛顿 vs NormalDist）", 1e-9);
	checkNearQA(evalConstQA("invcdf(0.025)"), -1.9599639845400538, "invcdf(0.025)=-1.95996", 1e-9);
	checkNearQA(evalConstQA("invcdf(cdf(2.3))"), 2.3, "invcdf∘cdf 往返=2.3", 1e-9);

	{
		QVector<double> o;
		QString err;
		std::printf("--- 11. pdf/bins（直方图，手算分箱）\n");
		err = ev("pdf(p1w1c2.y, 4)", { 0, 1, 2, 3 }, o);
		checkQA(err.isEmpty(), "pdf(pi16,4) 求值");
		checkVecNearQA(o, { 3.0, 4.0, 4.0, 5.0 }, "pdf(pi16,4)={3,4,4,5}（末箱含 max）", 1e-12);
		err = ev("bins(p1w1c2.y, 4)", { 0, 1, 2, 3 }, o);
		checkVecNearQA(o, { 2.0, 4.0, 6.0, 8.0 }, "bins(pi16,4)={2,4,6,8} 区间中点", 1e-12);
		err = ev("pdf(p1w1c4.y, 5)", { 0, 1, 2, 3, 4 }, o);
		checkVecNearQA(o, { 1.0, 0.0, 1.0, 0.0, 1.0 }, "pdf({-1,2,-3},5)={1,0,1,0,1}", 1e-12);
		err = ev("bins(p1w1c4.y, 5)", { 0, 1, 2, 3, 4 }, o);
		checkVecNearQA(o, { -2.5, -1.5, -0.5, 0.5, 1.5 }, "bins({-1,2,-3},5) 中点", 1e-12);

		std::printf("--- 12. suppress（官方示例）\n");
		err = ev("suppress(p2w1c11.x, p2w1c11.y, 0.9)", { 0, 1, 2, 3, 4 }, o);
		checkQA(err.isEmpty(), "suppress 官方示例求值");
		checkVecNearQA(o, { 1.0, 1.0, 1.5, 2.0, 2.0 }, "官方 suppress({1,1,1E6,2,2}@0.9)={1,1,1.5,2,2}", 1e-12);

		std::printf("--- 13. mstep（STEP/STEP5/HAVSIN + 多级/相对）\n");
		const QVector<double> mGrid = { -1.0, 0.0, 0.5, 1.0, 1.5, 2.0, 3.0 };
		err = ev("mstep(p2w1c12.x, 1, 1, 0, 0, 2, 4)", mGrid, o);
		checkQA(err.isEmpty(), "mstep STEP 求值");
		checkVecNearQA(o, { 0.0, 0.0, 0.625, 2.0, 3.375, 4.0, 4.0 },
			"mstep key1 STEP 3s²-2s³（s=0.25/0.5/0.75 手算）", 1e-12);
		err = ev("mstep(p2w1c12.x, 1, 2, 0, 0, 2, 4)", mGrid, o);
		checkVecNearQA(o, { 0.0, 0.0, 0.4140625, 2.0, 3.5859375, 4.0, 4.0 },
			"mstep key2 STEP5 6s⁵-15s⁴+10s³", 1e-12);
		err = ev("mstep(p2w1c12.x, 1, 3, 0, 0, 2, 4)", mGrid, o);
		checkVecNearQA(o, { 0.0, 0.0, 0.5857864376269049, 2.0, 3.414213562373095, 4.0, 4.0 },
			"mstep key3 HAVSIN sin²(πs/2)", 1e-12);
		err = ev("mstep(p2w1c12.x, 0, 1, 0, 0, 1, 1, 2, 3, 1)", mGrid, o);
		checkVecNearQA(o, { 0.0, 0.0, 0.5, 1.0, 1.0, 1.0, 2.0 },
			"mstep use_abs=0 相对前级两级（级2 目标=1+1=2）", 1e-12);
		err = ev("mstep(p2w1c12.x, 1, 1, 0, 0, 1, 1, 2, 3, 1)", mGrid, o);
		checkVecNearQA(o, { 0.0, 0.0, 0.5, 1.0, 1.0, 1.0, 1.0 },
			"mstep use_abs=1 绝对两级（级2 目标=1）", 1e-12);
		err = ev("mstep(p2w1c12.x, 1, 1, 0, 0, 1, 1, 2, 3, 4)", mGrid, o);
		checkVecNearQA(o, { 0.0, 0.0, 0.5, 1.0, 1.0, 1.0, 4.0 },
			"mstep 10 参（2 级）在 12 实参上限内", 1e-12);

		std::printf("--- 14. frf 族（H=FFT(输出)/FFT(输入)，输入=输出→恒 1）\n");
		const QVector<double> idx16f = { 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15 };
		err = ev("frfmag(p1w1c2.y, p1w1c2.y)", idx16f, o);
		checkQA(err.isEmpty() && o.size() == 16, "frfmag 16 点→16 谱线（≥N 最小 2 的幂）");
		{
			bool ones = true;
			for (int k = 0; k < 16; ++k)
				ones = ones && std::fabs(o.value(k) - 1.0) < 1e-12;
			checkQA(ones, "frfmag(input=output) 全 1");
			err = ev("frfreal(p1w1c2.y, p1w1c2.y)", idx16f, o);
			ones = true;
			for (int k = 0; k < 16; ++k)
				ones = ones && std::fabs(o.value(k) - 1.0) < 1e-12;
			checkQA(ones, "frfreal(input=output) 全 1");
			bool zeros = true;
			err = ev("frfimag(p1w1c2.y, p1w1c2.y)", idx16f, o);
			for (int k = 0; k < 16; ++k)
				zeros = zeros && std::fabs(o.value(k)) < 1e-12;
			checkQA(zeros, "frfimag(input=output) 全 0");
			zeros = true;
			err = ev("frfphase(p1w1c2.y, p1w1c2.y)", idx16f, o);
			for (int k = 0; k < 16; ++k)
				zeros = zeros && std::fabs(o.value(k)) < 1e-12;
			checkQA(zeros, "frfphase(input=output) 全 0");
		}
		err = ev("frfmag(p2w1c13.y, p2w1c13.y)", { 0,1,2,3,4,5,6,7 }, o);
		{
			bool ok = err.isEmpty() && o.size() == 8;
			for (int k = 0; ok && k < 8; ++k)
				ok = std::fabs(o.value(k) - 1.0) < 1e-12;
			checkQA(ok, "frfmag 5 点→8 谱线（补零到 2 的幂），恒 1");
		}

		std::printf("--- 15. blockfft/blockfrf（块平均，O(n²) DFT 黄金值）\n");
		const QVector<double> idx8b = { 0,1,2,3,4,5,6,7 };
		err = ev("blockfftmag(p1w1c34.y, 4, 0)", idx8b, o);
		//结果 4 bin 按索引采样（x=7 点长度不一致），8 个采样→bin0..3 原值、bin4..7 越界取末值
		checkQA(err.isEmpty() && o.size() == 8, "blockfftmag 常数块求值（8 采样=索引采样）");
		checkNearQA(o.value(0), 8.0, "blockfftmag({2,2,2,2})[0]=8", 1e-9);
		checkQA(std::fabs(o.value(1)) < 1e-9 && std::fabs(o.value(2)) < 1e-9
			&& std::fabs(o.value(3)) < 1e-9 && std::fabs(o.value(4)) < 1e-9,
			"blockfftmag 常数块其余 bin=0（含越界末值采样）");
		err = ev("blockfftmag(p1w1c2.y, 8, 0)", idx8b, o);
		checkQA(err.isEmpty() && o.size() == 8, "blockfftmag(pi16,8,0) 求值（2 块）");
		checkVecNearQA(o, { 40.0, 8.94098011948099, 1.4142135623730951,
			3.4725890201758327, 2.0, 3.47258902017583, 1.4142135623730776,
			8.940980119480974 }, "blockfftmag(pi16,8,0) 块平均", 1e-8);
		err = ev("blockfftreal(p1w1c2.y, 8, 4)", idx8b, o);
		checkVecNearQA(o, { 41.0, -2.942809041582066, 1.6666666666666659,
			-1.0571909584179389, -1.6666666666666667, -1.057190958417948,
			1.6666666666666485, -2.9428090415820414 },
			"blockfftreal(pi16,8,4)（3 块：步进 4）", 1e-8);
		err = ev("blockfftimag(p1w1c2.y, 8, 4)", idx8b, o);
		checkNearQA(o.value(1), 3.5522847498307915, "blockfftimag[1]（ov=4）", 1e-8);
		checkNearQA(o.value(3), 0.21895141649746494, "blockfftimag[3]", 1e-8);
		checkNearQA(o.value(5), -0.21895141649746788, "blockfftimag[5]", 1e-8);
		checkNearQA(o.value(7), -3.5522847498307892, "blockfftimag[7]", 1e-8);
		{
			bool tinyOk = true;
			for (int k : {0, 2, 4, 6})
				tinyOk = tinyOk && std::fabs(o.value(k)) < 1e-9;
			checkQA(tinyOk, "blockfftimag 偶 bin≈0（ov=4）");
		}
		err = ev("blockfftphase(p1w1c2.y, 8, 0)", idx8b, o);
		checkNearQA(o.value(1), 2.5150336593173335, "blockfftphase[1]（ov=0）", 1e-8);
		checkNearQA(o.value(2), -0.785398163397449, "blockfftphase[2]=-pi/4", 1e-8);
		checkNearQA(o.value(3), 1.2048397242697793, "blockfftphase[3]", 1e-8);
		checkNearQA(o.value(5), -1.2048397242697815, "blockfftphase[5]", 1e-8);
		checkNearQA(o.value(6), 0.7853981633974579, "blockfftphase[6]=+pi/4", 1e-8);
		checkNearQA(o.value(7), -2.5150336593173317, "blockfftphase[7]", 1e-8);
		checkQA(std::fabs(o.value(0)) < 1e-9 && std::fabs(o.value(4)) < 1e-9,
			"blockfftphase bin0/bin4≈0（正实数轴）");
		err = ev("blockfftphase(p1w1c2.y, 8, 4)", idx8b, o);
		checkNearQA(o.value(1), 2.2626321404381224, "blockfftphase[1]（ov=4）", 1e-8);
		checkNearQA(o.value(3), 2.9373730826616704, "blockfftphase[3]", 1e-8);
		checkNearQA(o.value(5), -2.9373730826616695, "blockfftphase[5]", 1e-8);
		checkNearQA(o.value(7), -2.2626321404381184, "blockfftphase[7]", 1e-8);
		checkQA(std::fabs(o.value(2)) < 1e-9 && std::fabs(o.value(6)) < 1e-9,
			"blockfftphase bin2/bin6≈0（正实数轴）");
		checkQA(std::fabs(std::fabs(o.value(4)) - kPi) < 1e-8,
			"blockfftphase bin4≈±pi（负实数轴，符号随舍入）");
		err = ev("blockfrfmag(p1w1c2.y, p1w1c2.y, 8, 0)", idx8b, o);
		{
			bool ok = err.isEmpty() && o.size() == 8;
			for (int k = 0; ok && k < 8; ++k)
				ok = std::fabs(o.value(k) - 1.0) < 1e-12;
			checkQA(ok, "blockfrfmag(input=output) 逐块 H=1 → 全 1");
		}
		err = ev("blockfrfreal(p1w1c2.y, p1w1c2.y, 8, 0)", idx8b, o);
		checkQA(err.isEmpty() && o.size() == 8 && std::fabs(o.value(3) - 1.0) < 1e-12,
			"blockfrfreal 同上全 1（抽查 bin3）");

		std::printf("--- 16. psd5（官方算例：256 点 fs=512，块 128 重叠 64）\n");
		QVector<double> idx128;
		for (int k = 0; k < 128; ++k)
			idx128.push_back(double(k));
		err = ev("psd5(p2w1c1.x, p2w1c1.y, 128, 64)", idx128, o);
		checkQA(err.isEmpty() && o.size() == 128, "psd5 官方算例求值（输出=块长 128）");
		checkNearQA(o.value(4), 25.0 / 12.0, "PSD[4]=25/12=2.08333（官方 PSD(16)）", 1e-6);
		checkNearQA(o.value(5), 25.0 / 3.0, "PSD[5]=25/3=8.33333（官方 PSD(20)）", 1e-6);
		checkNearQA(o.value(6), 25.0 / 12.0, "PSD[6]=25/12（官方 PSD(24)）", 1e-6);
		checkNearQA(o.value(11), 4.0 / 3.0, "PSD[11]=4/3=1.33333（官方 PSD(44)）", 1e-6);
		checkNearQA(o.value(12), 16.0 / 3.0, "PSD[12]=16/3=5.33333（官方 PSD(48)）", 1e-6);
		checkNearQA(o.value(13), 4.0 / 3.0, "PSD[13]=4/3（官方 PSD(52)）", 1e-6);
		checkNearQA(o.value(123), 25.0 / 3.0, "PSD[123] 双边镜像=25/3", 1e-6);
		checkNearQA(o.value(116), 16.0 / 3.0, "PSD[116] 双边镜像=16/3", 1e-6);
		{
			bool psd5tiny = true;
			for (int k = 0; k < 128; ++k)
				if (k != 4 && k != 5 && k != 6 && k != 11 && k != 12 && k != 13
					&& k != 115 && k != 116 && k != 117 && k != 122 && k != 123 && k != 124)
					psd5tiny = psd5tiny && std::fabs(o.value(k)) < 1e-9;
			checkQA(psd5tiny, "psd5 其余 116 bin≈0（Hann 2/3-1/6-1/6 三 bin 分摊）");
		}

		std::printf("--- 17. asdcal（幅值谱密度；周期 Hann 未补偿→bin=A·mean(w)）\n");
		err = ev("asdcal(p2w1c2.x, p2w1c2.y, 0, 128, 0, 0, 1, 0)", m_t128, o);
		checkQA(err.isEmpty() && o.size() == 128, "asdcal type0/window=Hann 求值");
		checkNearQA(o.value(5), 5.0, "asdcal bin5=10·mean(Hann)=5.0", 1e-8);
		checkNearQA(o.value(4), 2.5, "asdcal 侧 bin4=A/4=2.5", 1e-8);
		checkNearQA(o.value(6), 2.5, "asdcal 侧 bin6=2.5", 1e-8);
		checkNearQA(o.value(123), 5.0, "asdcal 双边镜像 bin123=5.0", 1e-8);
		{
			bool asdTiny = true;
			for (int k = 0; k < 128; ++k)
				if (k != 4 && k != 5 && k != 6 && k != 122 && k != 123 && k != 124)
					asdTiny = asdTiny && std::fabs(o.value(k)) < 1e-8;
			checkQA(asdTiny, "asdcal 其余 bin≈0");
		}
		err = ev("asdcal(p2w1c2.x, p2w1c2.y, 1, 128, 0, 0, 1, 0)", m_t128, o);
		checkNearQA(o.value(5), 5.0 / std::sqrt(2.0), "asdcal type1=RMS: bin5=5/√2", 1e-8);
		err = ev("asdcal(p2w1c2.x, p2w1c2.y, 3, 128, 0, 0, 1, 0)", m_t128, o);
		checkNearQA(o.value(5), 25.0 / 2.0 / 512.0, "asdcal type3=PSD: amp²/2/fs=0.024414", 1e-10);
		err = ev("asdcal(p2w1c2.x, p2w1c2.y, 0, 128, 0, 0, 0, 0)", m_t128, o);
		checkNearQA(o.value(5), 10.0, "asdcal 矩形窗: bin5=A=10", 1e-8);
		checkQA(std::fabs(o.value(4)) < 1e-8 && std::fabs(o.value(6)) < 1e-8
			&& std::fabs(o.value(123)) > 9.9, "asdcal 矩形窗无泄漏（镜像 bin123=10）");

		std::printf("--- 18. batch/batchpolyfit（FFT 理想滤波）\n");
		err = ev("batch(p2w1c7.x, p2w1c7.y, 0.1, 0.4)", m_t16, o);
		checkQA(err.isEmpty() && o.size() == 16, "batch 带通求值");
		{
			bool ok = true;
			for (int k = 0; k < 16; ++k)
			{
				const double want = std::cos(2.0 * kPi * 0.25 * 0.5 * double(k));
				ok = ok && std::fabs(o.value(k) - want) < 1e-9;
			}
			checkQA(ok, "batch 带通[0.1,0.4] 整周期正弦直通（砖墙=恒等）");
		}
		err = ev("batch(p2w1c7.x, p2w1c7.y, 0.5, 0)", m_t16, o);
		{
			bool ok = err.isEmpty();
			for (int k = 0; ok && k < 16; ++k)
				ok = std::fabs(o.value(k)) < 1e-9;
			checkQA(ok, "batch 高通 low=0.5 滤除 0.25Hz 分量→0");
		}
		err = ev("batch(p2w1c7.x, p2w1c7.y, 2, 3)", m_t16, o);
		{
			bool ok = err.isEmpty();
			for (int k = 0; ok && k < 16; ++k)
			{
				const double want = std::cos(2.0 * kPi * 0.25 * 0.5 * double(k));
				ok = ok && std::fabs(o.value(k) - want) < 1e-12;
			}
			checkQA(ok, "batch 截止>Nyquist(1Hz) 不滤波（官方语义）");
		}
		err = ev("batchpolyfit(p2w1c8.x, p2w1c8.y, 0.1, 0.4, 1)", m_t16, o);
		//注意：有限窗上 y=cos+t 的一次 LS 趋势 ≠ 真实趋势 t（Σx·cos=−4≠0，cos 与 x
		//相关）→ 拟合系数 {0.17647, 0.95294}，输出≠输入属算法固有行为（非缺陷）；
		//黄金值 = qa_reference.py 按"LS 扣趋势+带通+回加"的独立复算
		checkQA(err.isEmpty() && o.size() == 16, "batchpolyfit 求值");
		checkVecNearQA(o,
			{ 1.1058823529411765, 1.194698793136527, 0.9640626001852739,
			0.7921700722379151, 1.022806265189168, 1.7999776336986373,
			2.983555003120479, 4.195342075304197, 5.011764705882355,
			5.223551778066071, 4.992915585114815, 4.770086953624286,
			5.00072314657554, 5.828830618628181, 7.012407988050024,
			8.101224428245366 },
			"batchpolyfit 阶1（LS 趋势 {3/17≈0.1765, 0.9529}）独立复算黄金值", 1e-9);

		std::printf("--- 19. irfilter（FIR 卷积/IIR 差分，官方式）\n");
		err = ev("irfilter(p1w1c3.y, p2w1c9.y)", { 0, 1, 2 }, o);
		checkVecNearQA(o, { 0.5, 1.5, 2.5 }, "irfilter FIR{0.5,0.5} 纯卷积 y*{1,2,3}", 1e-12);
		err = ev("irfilter(p1w1c3.y, p2w1c10.y)", { 0, 1, 2 }, o);
		checkVecNearQA(o, { 1.0, 2.0, 3.0 }, "irfilter FIR{1} 直通", 1e-12);
		err = ev("irfilter(p1w1c3.y, p2w1c10.y, p2w1c10.y)", { 0, 1, 2 }, o);
		checkVecNearQA(o, { 1.0, 1.0, 2.0 }, "irfilter IIR{1}（a0=1 省略）: y[k]-y[k-1]", 1e-12);
		err = ev("irfilter(p1w1c3.y, p2w1c10.y, p2w1c20.y)", { 0, 1, 2 }, o);
		checkVecNearQA(o, { 1.0, 1.0, 1.5 }, "irfilter IIR{1,0.5} 手算 {1,1,1.5}", 1e-12);

		std::printf("--- 20. saefilter（SAE class；官方 fs<3.2·class 不滤波）\n");
		QVector<double> t100s;
		for (int k = 0; k < 100; ++k)
			t100s.push_back(0.01 * double(k));
		err = ev("saefilter(p2w1c15.x, p2w1c15.y, 60)", t100s, o);
		checkQA(err.isEmpty() && o.size() == 100, "saefilter fs=100<192 求值");
		{
			bool ok = true;
			for (int k = 0; k < 100; ++k)
				ok = ok && o.value(k) == 0.01 * double(k);
			checkQA(ok, "saefilter fs<3.2·class 原样返回（官方规则，精确相等）");
		}
		err = ev("saefilter(p2w1c14.x, p2w1c14.y, 60)", m_t128, o);
		checkQA(err.isEmpty() && o.size() == 128, "saefilter 常数5（class 60, fs=512）求值");
		{
			bool ok = true;
			for (int k = 40; k <= 87; ++k)
				ok = ok && std::fabs(o.value(k) - 5.0) < 1e-8;
			checkQA(ok, "saefilter 常数 DC 增益=1（中段[40..87] 精确=5）");
			checkNearQA(o.value(0), 3.6893070639582635,
				"saefilter 端部瞬态 out[0]（SAE 双线性 biquad 独立复算）", 1e-9);
			checkNearQA(o.value(127), 1.345164613623372,
				"saefilter 端部瞬态 out[127]（零相位双向无填充）", 1e-9);
		}

		std::printf("--- 21. nr/getval2/iffunc/array（聚合与数组）\n");
		err = ev("nr(p1w1c1.x, p1w1c1.y, 100)", { 0.0 }, o);
		checkNearQA(o.value(0), 4.0, "官方示例 nr(p1w1c1.x,p1w1c1.y,100)=4（节点命中）", 1e-12);
		err = ev("nr(p1w1c3.x, p1w1c3.y, 2.5)", { 0.0 }, o);
		checkNearQA(o.value(0), 1.5, "nr 线性段精确根 x=1.5", 1e-12);
		err = ev("nr(p1w1c3.x, p1w1c3.y, 2)", { 0.0 }, o);
		checkNearQA(o.value(0), 1.0, "nr 节点命中 x=1", 1e-12);
		err = ev("getval2(p2w1c3.y, p2w1c4.y, 2)", { 0.0 }, o);
		checkNearQA(o.value(0), 5.0, "官方示例 getval2({1..5},{4..8},2)=5", 1e-12);
		err = ev("getval2(p2w1c18.y, p2w1c19.y, 2)", { 0.0 }, o);
		checkNearQA(o.value(0), 5.0, "getval2 首实例（官方注释 {1,2,3,2}→5）", 1e-12);
		err = ev("iffunc(1, 2, 3)", { 0.0 }, o);
		checkNearQA(o.value(0), 2.0, "官方示例 iffunc(1,2,3)=2", 1e-12);
		err = ev("iffunc(0, 2, 3)", { 0.0 }, o);
		checkNearQA(o.value(0), 3.0, "iffunc(0,2,3)=3", 1e-12);
		err = ev("iffunc(-2, 5, 7)", { 0.0 }, o);
		checkNearQA(o.value(0), 5.0, "iffunc 非零即取 expr2", 1e-12);
		err = ev("array(3)", { 0, 1, 2 }, o);
		checkVecNearQA(o, { 0.0, 0.0, 0.0 }, "官方 array(3)={0,0,0}", 1e-12);
		err = ev("array(2, 3)", { 0, 1, 2, 3, 4, 5 }, o);
		checkQA(err.isEmpty() && o.size() == 6, "官方 array(2,3)=6 个 0");
		err = ev("size(array(3))", { 0.0 }, o);
		checkNearQA(o.value(0), 3.0, "size(array(3))=3（嵌套预替换）", 1e-12);
		err = ev("size(array(2, 3))", { 0.0 }, o);
		checkNearQA(o.value(0), 6.0, "size(array(2,3))=6", 1e-12);

		std::printf("--- 22. resamp 族（转角积分重采样）\n");
		err = ev("resamprevs(p2w1c16.x, p2w1c17.x, p2w1c17.y)", { 0, 1, 2 }, o);
		checkVecNearQA(o, { 0.0, 2.0, 4.0 }, "resamprevs rps{1,3,1} 转角累计 {0,2,4}", 1e-12);
		err = ev("resamptime(p2w1c16.x, p2w1c17.x, p2w1c17.y)", { 0, 1, 2 }, o);
		checkVecNearQA(o, { 0.0, 1.0, 2.0 }, "resamptime rev(t) 反插值 {0,1,2}", 1e-12);
		err = ev("resampresp(p2w1c16.x, p2w1c16.y, p2w1c17.x, p2w1c17.y)", { 0, 1, 2 }, o);
		//等转角网格 {0,2,4} 对应时刻 {0,1,2}，响应 y=2x 在该时刻取值 {0,2,4}
		checkVecNearQA(o, { 0.0, 2.0, 4.0 }, "resampresp 等转角时刻响应 y=2x", 1e-12);

		std::printf("--- 23. 求值器 12 实参上限与 mstep 变长拦截\n");
		err = ev("mstep(p2w1c12.x, 1, 1, 0, 0, 1, 1, 2, 3, 4, 5, 6, 7)", { 0.0 }, o);
		checkContainsQA(err, "整向量函数", "错误: mstep 13 参超出 12 实参上限");
		err = ev("mstep(p2w1c12.x, 1, 1, 0, 0, 1, 1, 2)", { 0.0 }, o);
		checkContainsQA(err, "整向量函数", "错误: mstep 8 参变长组不完整");
	}

	// =============================================================================
	// 24. 本轮新增函数错误路径
	// =============================================================================
	std::printf("--- 24. 新增函数错误路径\n");
	{
		QVector<double> o;
		QString err;
		err = ev("psd5(p2w1c1.x, p2w1c1.y, 1, 0)", { 0.0 }, o);
		checkContainsQA(err, "块长", "错误: psd5 块长<2");
		err = ev("psd5(p2w1c1.x, p2w1c1.y, 128.5, 0)", { 0.0 }, o);
		checkContainsQA(err, "块长", "错误: psd5 块长非整数");
		err = ev("psd5(p2w1c1.x, p2w1c1.y, 128, 128)", { 0.0 }, o);
		checkContainsQA(err, "overlap", "错误: psd5 重叠≥块长");
		err = ev("psd5(p1w1c17.x, p1w1c17.y, 8, 0)", { 0.0 }, o);
		checkContainsQA(err, "不足一个块", "错误: psd5 数据不足一块");
		err = ev("psd5(p2w1c1.x, p1w1c2.y, 128, 64)", { 0.0 }, o);
		checkContainsQA(err, "长度不一致", "错误: psd5 time/amp 长度不一致");
		err = ev("asdcal(p2w1c2.x, p2w1c2.y, 0, 16, 0, 0, 1, 0)", { 0.0 }, o);
		checkContainsQA(err, "32", "错误: asdcal 块长<32");
		err = ev("asdcal(p2w1c2.x, p2w1c2.y, 0, 131073, 0, 0, 1, 0)", { 0.0 }, o);
		checkContainsQA(err, "131072", "错误: asdcal 块长>131072");
		err = ev("asdcal(p2w1c2.x, p2w1c2.y, 0, 128.5, 0, 0, 1, 0)", { 0.0 }, o);
		checkContainsQA(err, "块长", "错误: asdcal 块长非整数");
		err = ev("suppress(p2w1c11.x, p2w1c11.y, 0.0)", { 0.0 }, o);
		checkContainsQA(err, "(0,1)", "错误: suppress sharpness=0（官方：不得为 0/1）");
		err = ev("suppress(p2w1c11.x, p2w1c11.y, 1.0)", { 0.0 }, o);
		checkContainsQA(err, "(0,1)", "错误: suppress sharpness=1");
		err = ev("suppress(p2w1c11.x, p1w1c3.y, 0.9)", { 0.0 }, o);
		checkContainsQA(err, "长度不一致", "错误: suppress x/y 长度不一致");
		err = ev("irfilter(p1w1c3.y)", { 0.0 }, o);
		checkContainsQA(err, "整向量函数", "错误: irfilter 缺 FIR 实参");
		err = ev("nr(p1w1c29.x, p1w1c29.y, 5)", { 0.0 }, o);
		checkContainsQA(err, "未找到", "错误: nr 常数曲线无 y=5 根");
		err = ev("nr(p2w1c3.x, p1w1c3.y, 1)", { 0.0 }, o);
		checkContainsQA(err, "长度不一致", "错误: nr xvect/yvect 长度不一致");
		err = ev("getval2(p2w1c3.y, p2w1c6.y, 6)", { 0.0 }, o);
		checkContainsQA(err, "不存在值", "错误: getval2 未命中（官方 ERROR）");
		err = ev("getval2(p2w1c3.y, p2w1c5.y, 4)", { 0.0 }, o);
		checkContainsQA(err, "超出", "错误: getval2 命中越界（官方 ERROR）");
		err = ev("mstep(p2w1c12.x, 1, 4, 0, 0, 2, 4)", { 0.0 }, o);
		checkContainsQA(err, "interp_key", "错误: mstep 非法 key=4");
		err = ev("array(0)", { 0.0 }, o);
		checkContainsQA(err, "正整数", "错误: array(0)");
		err = ev("array(2.5)", { 0.0 }, o);
		checkContainsQA(err, "正整数", "错误: array 非整数元素数");
		err = ev("array(2, 0)", { 0.0 }, o);
		checkContainsQA(err, "正整数", "错误: array(2,0) 总数 0");
		err = ev("pdf(p1w1c2.y, 0)", { 0.0 }, o);
		checkContainsQA(err, "区间数", "错误: pdf 区间数 0");
		err = ev("bins(p1w1c2.y, 2.5)", { 0.0 }, o);
		checkContainsQA(err, "区间数", "错误: bins 区间数非整数");
		err = ev("batch(p2w1c7.x, p1w1c3.y, 0.1, 0.4)", { 0.0 }, o);
		checkContainsQA(err, "长度不一致", "错误: batch x/y 长度不一致");
		err = ev("batch(p2w1c7.x, p2w1c7.y, -0.1, 0.4)", { 0.0 }, o);
		checkContainsQA(err, "非负", "错误: batch 负截止频率");
		err = ev("batch(p2w1c21.x, p2w1c21.y, 0.1, 0.4)", { 0.0 }, o);
		checkContainsQA(err, "时间轴无效", "错误: batch 时间轴倒置");
		err = ev("batch(p1w1c17.x, p1w1c17.y, 0.1, 0.4)", { 0.0 }, o);
		checkContainsQA(err, "至少需要 2 个数据点", "错误: batch 单点");
		err = ev("resamprevs(p2w1c16.x, p2w1c17.x, p2w1c16.y)", { 0.0 }, o);
		checkContainsQA(err, "长度不一致", "错误: resamprevs rps 长度不一致");
		err = ev("resampresp(p2w1c16.x, p1w1c3.y, p2w1c17.x, p2w1c17.y)", { 0.0 }, o);
		checkContainsQA(err, "长度不一致", "错误: resampresp resp 长度不一致");
		err = ev("saefilter(p2w1c14.x, p2w1c14.y, -5)", { 0.0 }, o);
		checkContainsQA(err, "非负", "错误: saefilter class<0");
		err = ev("saefilter(p1w1c17.x, p1w1c17.y, 60)", { 0.0 }, o);
		checkContainsQA(err, "至少需要 2 个数据点", "错误: saefilter 单点");
		err = ev("blockfftmag(p1w1c2.y, 8, 8)", { 0.0 }, o);
		checkContainsQA(err, "overlap", "错误: blockfft 重叠≥块长");
		err = ev("blockfftmag(p1w1c2.y, 4.5, 0)", { 0.0 }, o);
		checkContainsQA(err, "块长", "错误: blockfft 块长非整数");
		err = ev("blockfftmag(p1w1c17.y, 8, 0)", { 0.0 }, o);
		checkContainsQA(err, "不足一个块", "错误: blockfft 数据不足一块");
		err = ev("frfmag(p1w1c2.y, p1w1c3.y)", { 0.0 }, o);
		checkContainsQA(err, "长度不一致", "错误: frf 输入输出长度不一致");
		err = ev("blockfrfmag(p1w1c2.y, p1w1c3.y, 8, 0)", { 0.0 }, o);
		checkContainsQA(err, "长度不一致", "错误: blockfrf 长度不一致");
	}

	// =============================================================================
	// 25. 红色未实现集合（本轮保持未实现：eval/nonlinfit/工程评价/字符串/文件 IO）
	// =============================================================================
	std::printf("--- 25. 红色未实现集合\n");
	{
		QVector<double> o;
		QString err;
		const QStringList redNames = {
			QStringLiteral("eval"), QStringLiteral("nonlinfit"), QStringLiteral("sgcm"),
			QStringLiteral("wifac"), QStringLiteral("OLC"), QStringLiteral("stft"),
			QStringLiteral("stfreq"), QStringLiteral("storder"), QStringLiteral("vtdft"),
			QStringLiteral("vtfreq"), QStringLiteral("vtorder"), QStringLiteral("reldisp"),
			QStringLiteral("deviation_metric"), QStringLiteral("extern"),
			QStringLiteral("asc"), QStringLiteral("chr"), QStringLiteral("itoa"),
			QStringLiteral("atoi"), QStringLiteral("tolower"), QStringLiteral("toupper"),
			QStringLiteral("mid"), QStringLiteral("strlen"), QStringLiteral("strchr"),
			QStringLiteral("strrchr"), QStringLiteral("strstr"), QStringLiteral("replace"),
			QStringLiteral("stringarray"), QStringLiteral("read"), QStringLiteral("readsim"),
			QStringLiteral("readsubcase"), QStringLiteral("fileopen"),
			QStringLiteral("fileclose"), QStringLiteral("fileexists"),
			QStringLiteral("filefindstring"), QStringLiteral("fileinfo"),
			QStringLiteral("abstorelative"), QStringLiteral("relativetoabs"),
			QStringLiteral("getvalue"), QStringLiteral("curvelabel"),
			QStringLiteral("numcurves"), QStringLiteral("projectcurvetosurface")
		};
		for (const QString& n : redNames)
		{
			const QByteArray what = QString(QStringLiteral("红色未实现: %1")).arg(n).toUtf8();
			const QByteArray expr = (n + QStringLiteral("(p1w1c1.y)")).toUtf8();
			err = ev(expr.constData(), { 0.0 }, o);
			checkContainsQA(err, "尚未实现", what.constData());
		}
	}

	// =============================================================================
	// 汇总
	// =============================================================================
	std::printf("\n============ QA 汇总: %d cases, %d failures ============\n",
		g_cases, g_failures);
	std::printf("此前确认的缺陷（BUG-1 intersect 越界 / B1 fcorr 方向 / B2 expfit 参数）\n");
	std::printf("已由开发者修复并转为上方\"缺陷修复回归\"用例；其余失败需核查。\n");
	return g_failures == 0 ? 0 : 1;
}
