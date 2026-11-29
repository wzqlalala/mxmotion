// PostCurve 自研数学引擎/函数库无头自测（纯控制台断言，退出码=失败数）
//
// 覆盖四块：
//   1. mCurveMathExpression：运算优先级/结合性/一元、常量变量绑定、函数调用
//      与参数校验、错误消息（未知函数/未实现函数/未知变量/语法错误/嵌套过深）
//   2. mCurveMathFunctions：目录完整性（R63 起 198 项、141 项已实现）、常量取值
//   3. mCurveExpressionEvaluator：引用按 x 插值、聚合/向量变换预替换（含嵌套）、
//      未实现函数预检、引用缺数据报错
//   4. 第二批实现函数：插值拟合/频谱/矩阵数组/工程评价
//   5. 整向量函数裸 x 实参（R56）：x/X 绑定完整 X 向量、升序校验、
//      与逐点标量 x 双语义并存
//   6. 曲线 .x 引用口径与 X 行函数表达式整向量求值：fromCurve 唯一样、
//      evaluateVector 自然长度、谱向量在频率轴上按索引对位、未知函数大小写提示
//
// 采样语义约定（第 3/4 节）：evaluate 返回"虚拟向量按 xSamples 采样"的结果——
// 断言完整向量时 xSamples 须取该向量的横坐标轴（引用自身的 x / 窗口按索引）；
// 谱类输出（freq/fft 族/psd 等，目录 indexAxisOutput）无实数横坐标，恒按采样
// 索引对位，断言单个 bin 时 xSamples 须取 0..N-1 全索引后按位取值。
#include "mCurveMathExpression.h"
#include "mCurveMathFunctions.h"
#include "mCurveExpressionEvaluator.h"

//STL
#include <cmath>
#include <cstdio>
#include <limits>

using namespace PostCurve;

namespace
{
	int g_cases = 0;
	int g_failures = 0;

	void check(bool ok, const char* what)
	{
		++g_cases;
		if (!ok)
		{
			++g_failures;
			std::printf("[FAIL] %s\n", what);
		}
	}

	void checkContains(const QString& got, const char* needle, const char* what)
	{
		++g_cases;
		if (!got.contains(QString::fromUtf8(needle)))
		{
			++g_failures;
			std::printf("[FAIL] %s: \"%s\" 不含 \"%s\"\n", what,
				got.toUtf8().constData(), needle);
		}
	}

	void checkNear(double got, double want, const char* what)
	{
		++g_cases;
		if (!(std::fabs(got - want) < 1e-9))
		{
			++g_failures;
			std::printf("[FAIL] %s: got %.12g, want %.12g\n", what, got, want);
		}
	}

	//常量表达式求值（无变量）；编译失败返回 NaN（配合 compileFail 用）
	double evalConst(const char* expr, QString* err = nullptr)
	{
		mCurveMathExpression e;
		QString local;
		QString& msg = err ? *err : local;
		if (!e.compile(QString::fromUtf8(expr), msg))
			return std::numeric_limits<double>::quiet_NaN();
		return e.eval();
	}

	//预期编译失败：返回 true=确实失败（errMsg 带回引擎消息）
	bool compileFail(const char* expr, QString& msg)
	{
		mCurveMathExpression e;
		return !e.compile(QString::fromUtf8(expr), msg);
	}
}

int main()
{
	setvbuf(stdout, nullptr, _IONBF, 0);   //无缓冲：abort 时保留已打印进度

	// =============================================================================
	// 1. 表达式引擎
	// =============================================================================
	checkNear(evalConst("2+3*4"), 14, "优先级：2+3*4=14");
	checkNear(evalConst("(2+3)*4"), 20, "括号：(2+3)*4=20");
	checkNear(evalConst("2+3*4^2"), 50, "幂优先于乘：2+3*4^2=50");
	checkNear(evalConst("-2^2"), -4, "一元负号低于幂：-2^2=-4");
	checkNear(evalConst("2^-2"), 0.25, "负指数：2^-2=0.25");
	checkNear(evalConst("2^3^2"), 512, "幂右结合：2^3^2=512");
	checkNear(evalConst("10/4"), 2.5, "除法：10/4=2.5");
	checkNear(evalConst("10-2-3"), 5, "减法左结合：10-2-3=5");
	checkNear(evalConst("--3"), 3, "双重一元负号：--3=3");
	checkNear(evalConst("1.5e2 + .5"), 150.5, "科学计数法/前导点小数");
	checkNear(evalConst("2*pi"), 6.2831853071795864769, "常量 pi");
	checkNear(evalConst("e"), 2.71828182845904523536, "常量 e");

	//变量指针绑定（循环改值即生效）
	{
		double x = 3.0;
		mCurveMathExpression e;
		e.setVariable(QStringLiteral("x"), &x);
		QString msg;
		check(e.compile(QStringLiteral("x*x+1"), msg), "编译 x*x+1");
		checkNear(e.eval(), 10, "变量求值 x=3");
		x = 5.0;
		checkNear(e.eval(), 26, "改指针值后重求值 x=5");
	}

	//函数：目录标量
	checkNear(evalConst("sqrt(16)"), 4, "sqrt(16)");
	checkNear(evalConst("atan2(1,1)"), 0.78539816339744830961, "atan2(1,1)");
	checkNear(evalConst("log(10)"), 2.30258509299404568401, "log=自然对数");
	checkNear(evalConst("ln(e)"), 1, "ln(e)=1");
	checkNear(evalConst("log10(100)"), 2, "log10(100)=2");
	checkNear(evalConst("log2(8)"), 3, "log2(8)=3");
	checkNear(evalConst("cint(2.7)"), 3, "cint 就近取整（R63 官方口径）");
	checkNear(evalConst("cint(-2.7)"), -3, "cint(-2.7)=-3");
	checkNear(evalConst("cint(4.5)"), 5, "官方算例 cint(4.5)=5（0.5 远离零）");
	checkNear(evalConst("cint(-4.5)"), -5, "官方算例 cint(-4.5)=-5");
	checkNear(evalConst("cint(-5.5)"), -6, "官方算例 cint(-5.5)=-6");
	checkNear(evalConst("cint(2.8)"), 3, "cint(2.8)=3");
	checkNear(evalConst("int(-2.5)"), -3, "int 向下取整");
	checkNear(evalConst("floor(2.9)"), 2, "floor");
	checkNear(evalConst("ceil(2.1)"), 3, "ceil");
	checkNear(evalConst("round(2.5)"), 3, "round(2.5)=3");
	checkNear(evalConst("round(-2.5)"), -2, "round(-2.5)=-2（对齐 rint）");
	checkNear(evalConst("rint(2.5)"), 3, "rint(2.5)=3");
	checkNear(evalConst("sign(-3)"), -1, "sign(-3)");
	checkNear(evalConst("dtor(180)"), 3.14159265358979323846, "dtor(180)=pi");
	checkNear(evalConst("rtod(pi)"), 180, "rtod(pi)=180");
	checkNear(evalConst("deg2rad(90)"), 1.57079632679489661923, "deg2rad(90)");
	checkNear(evalConst("abs(-2)*sqrt(4)"), 4, "复合调用");
	{
		const double r = evalConst("rand(0)");
		check(r >= 0.0 && r < 1.0, "rand 落在 [0,1)");
	}

	//引擎错误消息
	{
		QString msg;
		check(compileFail("1+", msg) && msg.contains(QStringLiteral("意外结束")),
			"错误：1+ 意外结束");
		check(compileFail("foo(1)", msg) && msg.contains(QStringLiteral("未知函数")),
			"错误：未知函数");
		check(compileFail("abs(1,2)", msg) && msg.contains(QStringLiteral("实际 2 个")),
			"错误：参数个数不匹配");
		check(compileFail("pi()", msg) && msg.contains(QStringLiteral("常量")),
			"错误：常量不可作函数调用");
		check(compileFail("sinh(1", msg) && msg.contains(QStringLiteral("右括号")),
			"错误：缺少右括号");
		check(compileFail("y+1", msg) && msg.contains(QStringLiteral("未知变量")),
			"错误：未知变量");
		check(compileFail("mean(1)", msg) && msg.contains(QStringLiteral("整向量函数")),
			"错误：整向量函数不可直接标量调用");
		check(compileFail("min(2,3)", msg) && msg.contains(QStringLiteral("整向量函数")),
			"错误：min/max 为向量聚合（R63），标量双参不再支持");
		check(compileFail("max(2,3)", msg) && msg.contains(QStringLiteral("整向量函数")),
			"错误：max 标量双参不再支持（R63）");
		check(compileFail("@", msg) && msg.contains(QStringLiteral("意外字符")),
			"错误：意外字符");
		check(compileFail(
			"((((((((((((((((((((((((((((((((((((((((((((((((((((((((1))))))))))))))))))))))))))))))))))))))))))))))))))))))))"
			"((((((((((((((((((((((((((((((((((((((((((((1))))))))))))))))))))))))))))))))))))))))))))))))", msg)
			&& msg.contains(QStringLiteral("嵌套过深")), "错误：嵌套过深");
	}

	// =============================================================================
	// 2. 函数目录
	// =============================================================================
	{
		const QList<mCurveMathFunctions::FuncInfo>& cat = mCurveMathFunctions::catalog();
		int implemented = 0;
		for (const mCurveMathFunctions::FuncInfo& f : cat)
			if (f.implemented)
				++implemented;
		check(cat.size() == 198, "目录总数 198（R63 新增 derivative/freq/saefilt95）");
		check(implemented == 141, "已实现 141 项");
		check(mCurveMathFunctions::find(QStringLiteral("mean")) != nullptr
			&& mCurveMathFunctions::find(QStringLiteral("mean"))->implemented
			&& mCurveMathFunctions::find(QStringLiteral("mean"))->kind
				== mCurveMathFunctions::Kind::Aggregate, "mean 已实现（Aggregate）");
		check(mCurveMathFunctions::find(QStringLiteral("delta"))->kind
			== mCurveMathFunctions::Kind::Aggregate, "delta 为聚合（R63 官方标量口径）");
		check(mCurveMathFunctions::find(QStringLiteral("peaks"))->kind
			== mCurveMathFunctions::Kind::VectorTransform
			&& mCurveMathFunctions::find(QStringLiteral("peaks"))->paramKinds.size() == 2,
			"peaks 带可选 option 参（R63）");
		check(mCurveMathFunctions::find(QStringLiteral("integral"))->kind
			== mCurveMathFunctions::Kind::VectorTransform
			&& mCurveMathFunctions::find(QStringLiteral("derivative"))->implemented
			&& mCurveMathFunctions::find(QStringLiteral("freq"))->implemented
			&& mCurveMathFunctions::find(QStringLiteral("saefilt95"))->implemented
			&& mCurveMathFunctions::find(QStringLiteral("max"))->kind
				== mCurveMathFunctions::Kind::Aggregate,
			"R63 新增 derivative/freq/saefilt95 与 max/min 聚合化");
		check(mCurveMathFunctions::find(QStringLiteral("spline")) != nullptr
			&& mCurveMathFunctions::find(QStringLiteral("spline"))->implemented
			&& mCurveMathFunctions::find(QStringLiteral("spline"))->kind
				== mCurveMathFunctions::Kind::VectorTransform, "spline 已实现（VectorTransform）");
		check(mCurveMathFunctions::find(QStringLiteral("sgcm")) != nullptr
			&& !mCurveMathFunctions::find(QStringLiteral("sgcm"))->implemented,
			"sgcm 在目录中但未实现");
		check(mCurveMathFunctions::find(QStringLiteral("zzz")) == nullptr, "未收录名查无");
		double v = 0.0;
		check(mCurveMathFunctions::constantValue(QStringLiteral("pi"), v)
			&& std::fabs(v - 3.14159265358979323846) < 1e-15, "常量取值 pi");
		check(!mCurveMathFunctions::constantValue(QStringLiteral("min"), v), "非常量名取值失败");
	}

	// =============================================================================
	// 3. 求值器（引用插值 + 聚合/变换预替换 + 报错）
	// =============================================================================
	CurveRefData refY;
	refY.ref = QStringLiteral("p1w1c1.y");
	refY.x = { 0.0, 1.0, 2.0 };
	refY.y = { 1.0, 2.0, 3.0 };
	CurveRefData refX;
	refX.ref = QStringLiteral("p1w1c1.x");
	refX.x = { 0.0, 1.0, 2.0 };
	refX.y = { 0.0, 1.0, 2.0 };
	const QList<CurveRefData> refs{ refY, refX };

	auto ev = [&refs](const char* expr, const QVector<double>& xs,
		QVector<double>& out) -> QString
	{
		QString err;
		mCurveExpressionEvaluator::evaluate(QString::fromUtf8(expr), refs, xs, out, err);
		return err;
	};

	{
		QVector<double> out;
		QString err = ev("2*x", { 0.0, 1.0, 2.0 }, out);
		check(err.isEmpty() && out == QVector<double>({ 0.0, 2.0, 4.0 }), "2*x 逐点");
	}
	{
		QVector<double> out;
		QString err = ev("p1w1c1.y", { 0.5, 1.5 }, out);
		check(err.isEmpty() && out == QVector<double>({ 1.5, 2.5 }), "引用按 x 线性插值");
	}
	{
		QVector<double> out;
		QString err = ev("mean(p1w1c1.y)", { 0.0, 1.0, 2.0 }, out);
		check(err.isEmpty() && out == QVector<double>({ 2.0, 2.0, 2.0 }), "mean 预替换成常量");
	}
	{
		//R63：delta 改标量聚合（末点-首点），预替换成常量
		QVector<double> out;
		QString err = ev("delta(p1w1c1.y)", { 0.0, 1.0, 2.0 }, out);
		check(err.isEmpty() && out == QVector<double>({ 2.0, 2.0, 2.0 }),
			"delta 标量=末-首（R63 官方口径）");
	}
	{
		//R63：max/min 改单参向量聚合
		QVector<double> out;
		QString err = ev("max(p1w1c1.y)", { 0.0, 2.0 }, out);
		check(err.isEmpty() && out == QVector<double>({ 3.0, 3.0 }), "max 向量聚合（R63）");
		err = ev("min(p1w1c1.y)", { 0.0 }, out);
		check(err.isEmpty() && out == QVector<double>({ 1.0 }), "min 向量聚合（R63）");
	}
	{
		//R63 嵌套向量变换链（虚拟向量机制，迭代至不动点）
		//fftmag({1,2,3} 零补 M=4)={6, 2√2, 2, 2√2} → sum=8+4√2
		QVector<double> out;
		QString err = ev("sum(fftmag(p1w1c1.y))", { 0.0 }, out);
		check(err.isEmpty() && out.size() == 1
			&& std::fabs(out.at(0) - (8.0 + 4.0 * std::sqrt(2.0))) < 1e-9,
			"嵌套链：sum(fftmag(ref))（零补 M=4 全长谱求和）");
		//fold 保留 DC：fold={6, 4√2, 4} → max=6
		err = ev("max(fold(fftmag(p1w1c1.y)))", { 0.0 }, out);
		check(err.isEmpty() && out.size() == 1
			&& std::fabs(out.at(0) - 6.0) < 1e-9,
			"嵌套链：max(fold(fftmag(ref)))=6（fold 保留 DC）");
	}
	{
		//R63：integral 改累积梯形向量（首点 0，官方口径 (indep, dep)）
		QVector<double> out;
		QString err = ev("integral(p1w1c1.x, p1w1c1.y)", { 0.0, 1.0, 2.0 }, out);
		check(err.isEmpty() && out == QVector<double>({ 0.0, 1.5, 4.0 }),
			"integral 累积梯形向量（R63 官方口径）");
	}
	{
		QVector<double> out;
		QString err = ev("p1w1c1.y + 0*integral(p1w1c1.x, p1w1c1.y)", { 1.0, 2.0 }, out);
		check(err.isEmpty() && out == QVector<double>({ 2.0, 3.0 }),
			"引用与变换混排：y+0*integral(x,y)");
	}
	{
		QVector<double> out;
		QString err = ev("correl(p1w1c1.y, p1w1c1.y)", { 0.0 }, out);
		check(err.isEmpty() && out.size() == 1 && std::fabs(out.at(0) - 1.0) < 1e-9,
			"correl 自相关=1");
	}
	{
		QVector<double> out;
		QString err = ev("sin(pi/2)+sqrt(abs(-4))", { 0.0 }, out);
		check(err.isEmpty() && out.size() == 1 && std::fabs(out.at(0) - 3.0) < 1e-9,
			"常量+函数复合逐点");
	}
	{
		QVector<double> out;
		QString err = ev("srs(p1w1c1.y)", { 0.0 }, out);
		checkContains(err, "尚未实现", "未实现函数预检：srs");
		check(out.isEmpty(), "未实现函数 outY 清空");
	}
	{
		QVector<double> out;
		QString err = ev("p9w9c9.y", { 0.0 }, out);
		checkContains(err, "引用向量无数据", "引用缺数据报错");
	}
	{
		QVector<double> out;
		QString err = ev("1+", { 0.0 }, out);
		checkContains(err, "意外结束", "语法错误透传");
	}

	//大小写不敏感的引用（P1W1C1.Y）
	{
		QVector<double> out;
		QString err = ev("P1W1C1.Y*2", { 2.0 }, out);
		check(err.isEmpty() && out.size() == 1 && out.at(0) == 6.0, "引用大小写不敏感");
	}

	// =============================================================================
	// 4. 第二批实现函数（插值拟合/频谱/矩阵数组/工程评价）
	// =============================================================================
	CurveRefData refC2;   // y = x²-1（二次曲线）
	refC2.ref = QStringLiteral("p1w1c2.y");
	refC2.x = { 0.0, 1.0, 2.0 };
	refC2.y = { -1.0, 0.0, 3.0 };
	CurveRefData refC2x;
	refC2x.ref = QStringLiteral("p1w1c2.x");
	refC2x.x = { 0.0, 1.0, 2.0 };
	refC2x.y = { 0.0, 1.0, 2.0 };
	CurveRefData refC3;   // 16 点正弦 100·sin(2πk/16)
	refC3.ref = QStringLiteral("p1w1c3.y");
	for (int k = 0; k < 16; ++k)
	{
		refC3.x.push_back(double(k));
		refC3.y.push_back(100.0 * std::sin(2.0 * 3.14159265358979323846 * double(k) / 16.0));
	}
	CurveRefData refC4;   // 对角阵 diag(2,3) 行主序展平
	refC4.ref = QStringLiteral("p1w1c4.y");
	refC4.x = { 0.0, 1.0, 2.0, 3.0 };
	refC4.y = { 2.0, 0.0, 0.0, 3.0 };
	CurveRefData refC5;   // 变号序列
	refC5.ref = QStringLiteral("p1w1c5.y");
	refC5.x = { 0.0, 1.0, 2.0 };
	refC5.y = { -1.0, 2.0, -3.0 };
	CurveRefData refC3x;
	refC3x.ref = QStringLiteral("p1w1c3.x");
	refC3x.x = refC3.x;
	refC3x.y = refC3.x;
	CurveRefData refC5x;
	refC5x.ref = QStringLiteral("p1w1c5.x");
	refC5x.x = refC5.x;
	refC5x.y = refC5.x;
	CurveRefData refC6;   // 常数序列
	refC6.ref = QStringLiteral("p1w1c6.y");
	refC6.x = { 0.0, 1.0, 2.0 };
	refC6.y = { 1.0, 1.0, 1.0 };
	CurveRefData refC7;   // 官方 suppress 示例数据
	refC7.ref = QStringLiteral("p1w1c7.y");
	refC7.x = { 1.0, 2.0, 3.0, 4.0, 5.0 };
	refC7.y = { 1.0, 1.0, 1.0E6, 2.0, 2.0 };
	CurveRefData refC7x;
	refC7x.ref = QStringLiteral("p1w1c7.x");
	refC7x.x = { 1.0, 2.0, 3.0, 4.0, 5.0 };
	refC7x.y = { 1.0, 2.0, 3.0, 4.0, 5.0 };
	CurveRefData refC8;   // psd5 官方算例时间轴：k/512, k=0..255
	refC8.ref = QStringLiteral("p1w1c8.y");
	CurveRefData refC9;   // psd5 官方算例信号
	refC9.ref = QStringLiteral("p1w1c9.y");
	for (int k = 0; k < 256; ++k)
	{
		const double t = double(k) / 512.0;
		const double PI = 3.14159265358979323846;
		refC8.x.push_back(double(k));
		refC8.y.push_back(t);
		refC9.x.push_back(double(k));
		refC9.y.push_back(6.0 + 10.0 * std::cos(2.0 * PI * 20.0 * t + PI / 6.0)
			+ 8.0 * std::cos(2.0 * PI * 48.0 * t + PI / 3.0));
	}
	const QList<CurveRefData> refs2{ refY, refX, refC2, refC2x, refC3, refC3x,
		refC4, refC5, refC5x, refC6, refC7, refC7x, refC8, refC9 };
	auto ev2 = [&refs2](const char* expr, const QVector<double>& xs,
		QVector<double>& out) -> QString
	{
		QString err;
		mCurveExpressionEvaluator::evaluate(QString::fromUtf8(expr), refs2, xs, out, err);
		return err;
	};

	{
		QVector<double> out;
		QString err = ev2("spline(p1w1c1.x, p1w1c1.y, p1w1c1.x)", { 0.0, 1.0, 2.0 }, out);
		check(err.isEmpty() && out == QVector<double>({ 1.0, 2.0, 3.0 }), "spline 节点取原值");
		err = ev2("lininterp(p1w1c1.x, p1w1c1.y, p1w1c1.x)", { 0.0, 1.0, 2.0 }, out);
		check(err.isEmpty() && out == QVector<double>({ 1.0, 2.0, 3.0 }), "lininterp 节点取原值");
		err = ev2("akima(p1w1c3.x, p1w1c3.y, p1w1c3.x)", { 0.0, 1.0, 2.0 }, out);
		check(err.isEmpty() && out.size() == 3 && std::fabs(out.at(0)) < 1e-6
			&& std::fabs(out.at(1) - 100.0 * std::sin(3.14159265358979323846 / 8.0)) < 1e-4,
			"akima 节点取原值");
		err = ev2("logint(p1w1c2.x, p1w1c2.y, p1w1c2.x)", { 0.0 }, out);
		check(!err.isEmpty(), "logint 零点报错（x 须为正）");
	}
	{
		QVector<double> out;
		//R63：polyfit 缺省/flag=0 返回 indep 上拟合曲线（精确拟合=原数据）
		QString err = ev2("polyfit(p1w1c2.x, p1w1c2.y, 2)", { 0.0, 1.0, 2.0 }, out);
		check(err.isEmpty() && out == QVector<double>({ -1.0, 0.0, 3.0 }),
			"polyfit 缺省=拟合曲线（R63 官方口径）");
		err = ev2("polyfit(p1w1c2.x, p1w1c2.y, 2, 1)", { 0.0, 1.0, 2.0 }, out);
		check(err.isEmpty() && out == QVector<double>({ -1.0, 0.0, 1.0 }),
			"polyfit flag=1 返回升幂系数 [-1,0,1]（R63）");
		err = ev2("polyval(polyfit(p1w1c2.x, p1w1c2.y, 2, 1), p1w1c1.x)", { 0.0, 1.0, 2.0 }, out);
		check(err.isEmpty() && out == QVector<double>({ -1.0, 0.0, 3.0 }),
			"polyval(polyfit(...,1)) 链式虚拟向量");
		err = ev2("polyrootsreal(polyfit(p1w1c2.x, p1w1c2.y, 2, 1))", { 0.0, 1.0 }, out);
		check(err.isEmpty() && out.size() == 2
			&& std::fabs(std::fabs(out.at(0)) - 1.0) < 1e-6
			&& std::fabs(std::fabs(out.at(1)) - 1.0) < 1e-6, "polyrootsreal 根 ±1");
		err = ev2("polyrootsimag(polyfit(p1w1c2.x, p1w1c2.y, 2, 1))", { 0.0, 1.0 }, out);
		check(err.isEmpty() && out.size() == 2
			&& std::fabs(out.at(0)) < 1e-6 && std::fabs(out.at(1)) < 1e-6, "polyrootsimag 虚部≈0");
		err = ev2("polyfit(p1w1c2.x, p1w1c2.y, 21)", { 0.0 }, out);
		checkContains(err, "上限", "polyfit 阶数上限 20（R63）");
		err = ev2("expfit(p1w1c1.x, p1w1c1.y)", { 0.0, 1.0, 2.0 }, out);
		check(err.isEmpty() && out.size() == 3
			&& out.at(0) > 0.0 && out.at(1) > 0.0 && out.at(2) > 0.0, "expfit 拟合曲线");
		err = ev2("expfit(p1w1c1.x, p1w1c1.y, 1)", { 0.0 }, out);
		check(err.isEmpty() && out.size() == 1, "expfit flag=1 返回 [a,b,平均偏差]（R63）");
		err = ev2("curvesync(p1w1c1.y, p1w1c6.y)", { 0.0, 1.0, 2.0 }, out);
		check(err.isEmpty() && out == QVector<double>({ 2.0, 2.0, 2.0 }),
			"curvesync 重采样到常数横坐标");
		err = ev2("curveproduct(p1w1c1.y, p1w1c6.y)", { 0.0, 1.0, 2.0 }, out);
		check(err.isEmpty() && out == QVector<double>({ 1.0, 2.0, 3.0 }), "curveproduct");
		err = ev2("curvesum(p1w1c1.y, p1w1c6.y)", { 0.0, 1.0, 2.0 }, out);
		check(err.isEmpty() && out == QVector<double>({ 2.0, 3.0, 4.0 }), "curvesum");
		err = ev2("curveenv(p1w1c1.y, p1w1c6.y)", { 0.0, 1.0, 2.0 }, out);
		check(err.isEmpty() && out == QVector<double>({ 1.0, 2.0, 3.0 }), "curveenv 上包络");
	}
	{
		//R63：fft 族全长双边谱 + ifft 双参还原 + hilbert 包络 + psd 周期图 + coherence 4 参
		const QVector<double> idx16 = { 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15 };
		QVector<double> out;
		QString err = ev2("fftmag(p1w1c3.y)", idx16, out);
		check(err.isEmpty() && out.size() == 16
			&& std::fabs(out.at(1) - 800.0) < 1e-6
			&& std::fabs(out.at(15) - 800.0) < 1e-6, "fftmag 全长双边 bin1/15=800（R63 缺省不除 N）");
		err = ev2("fftmag(p1w1c3.y, 1)", idx16, out);
		check(err.isEmpty() && std::fabs(out.at(1) - 50.0) < 1e-6, "fftmag normalize=1 时÷N（R63）");
		err = ev2("dftmag(p1w1c3.y)", idx16, out);
		check(err.isEmpty() && out.size() == 16
			&& std::fabs(out.at(1) - 800.0) < 1e-6
			&& std::fabs(out.at(15) - 800.0) < 1e-6, "dftmag 全长 N 点不归一（R63）");
		err = ev2("ifft(fftreal(p1w1c3.y), fftimag(p1w1c3.y))", idx16, out);
		bool rec = err.isEmpty() && out.size() == 16;
		for (int k = 0; rec && k < 16; ++k)
			rec = std::fabs(out.at(k)
				- 100.0 * std::sin(2.0 * 3.14159265358979323846 * double(k) / 16.0)) < 1e-6;
		check(rec, "ifft(fftreal,fftimag) 还原原信号（R63 双参口径）");
		err = ev2("hilbert(p1w1c3.y)", idx16, out);
		bool env = err.isEmpty() && out.size() == 16;
		for (int k = 0; env && k < 16; ++k)
			env = std::fabs(out.at(k) - 100.0) < 1e-6;
		check(env, "hilbert 包络恒等于幅值 100（R63 包络口径）");
		//psd 周期图（R63 双参）：c9 信号 48Hz@fs512 → bin24；P=|FFT|²·Δt/N
		//（P[0]=18、P[10]=12.5、P[24]=8）。谱输出无实数横坐标、按采样索引对位：
		//以 0..255 全索引为采样序列，按采样位取 bin
		QVector<double> idx256;
		for (int i = 0; i < 256; ++i)
			idx256.push_back(double(i));
		err = ev2("psd(p1w1c8.y, p1w1c9.y)", idx256, out);
		check(err.isEmpty() && out.size() == 256
			&& std::fabs(out.at(0) - 18.0) < 1e-6
			&& std::fabs(out.at(10) - 12.5) < 1e-6
			&& std::fabs(out.at(24) - 8.0) < 1e-6, "psd 周期图 P=|FFT|²·Δt/N（R63 双参口径）");
		err = ev2("coherence(p1w1c3.y, p1w1c3.y, 8, 4)",
			{ 0.0, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0 }, out);
		bool coh = err.isEmpty() && out.size() == 8;
		for (int k = 0; coh && k < 8; ++k)
			coh = std::fabs(out.at(k) - 1.0) < 1e-9;
		check(coh, "coherence 4 参自相干=1（R63 官方签名）");
	}
	{
		QVector<double> f, d;
		QString err = ev2("fcorr(p1w1c3.y, p1w1c3.y)", { 0.0, 1.0, 2.0 }, f);
		QString err2 = ev2("dcorr(p1w1c3.y, p1w1c3.y)", { 0.0, 1.0, 2.0 }, d);
		check(err.isEmpty() && err2.isEmpty() && f.size() == 3 && d.size() == 3
			&& std::fabs(f.at(0) - d.at(0)) < 1e-6 && std::fabs(f.at(2) - d.at(2)) < 1e-6,
			"fcorr 与 dcorr 数值一致");
	}
	{
		QVector<double> out;
		const QVector<double> idx8 = { 0.0, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0 };
		QString err = ev2("hanning(8)", idx8, out);
		check(err.isEmpty() && out.size() == 8
			&& std::fabs(out.at(0)) < 1e-9
			&& std::fabs(out.at(1) - out.at(6)) < 1e-12, "hanning 窗对称且端点为 0");
		err = ev2("kaiser(8, 2)", idx8, out);
		check(err.isEmpty() && out.size() == 8
			&& std::fabs(out.at(1) - out.at(6)) < 1e-12, "kaiser 窗对称");
		err = ev2("blackman(8)", idx8, out);
		check(err.isEmpty() && out.size() == 8, "blackman 窗");
		err = ev2("parzen(8)", idx8, out);
		check(err.isEmpty() && out.size() == 8, "parzen 窗");
		err = ev2("welch(8)", idx8, out);
		check(err.isEmpty() && out.size() == 8 && std::fabs(out.at(0)) < 1e-9, "welch 窗");
	}
	{
		QVector<double> out;
		QString err = ev2("cat(p1w1c1.y, p1w1c6.y)",
			{ 0.0, 1.0, 2.0, 3.0, 4.0 }, out);
		check(err.isEmpty() && out == QVector<double>({ 1.0, 2.0, 3.0, 1.0, 1.0 }),
			"cat 拼接（尾段经端点钳制采样）");
		err = ev2("catoffset(p1w1c1.y, p1w1c6.y, 10)",
			{ 0.0, 1.0, 2.0, 3.0, 4.0 }, out);
		check(err.isEmpty() && out == QVector<double>({ 1.0, 2.0, 3.0, 11.0, 11.0 }),
			"catoffset 带偏移拼接");
		err = ev2("sort(p1w1c5.y)", { 0.0, 1.0, 2.0 }, out);
		check(err.isEmpty() && out == QVector<double>({ -3.0, -1.0, 2.0 }), "sort 升序");
		err = ev2("subrange(p1w1c1.y, 1, 2)", { 0.0, 1.0 }, out);
		check(err.isEmpty() && out == QVector<double>({ 2.0, 3.0 }), "subrange 闭区间");
		err = ev2("remove_succ_dup_indx(p1w1c6.y)", { 0.0, 1.0 }, out);
		check(err.isEmpty() && out == QVector<double>({ 1.0, 2.0 }), "remove_succ_dup_indx");
		err = ev2("size(p1w1c3.y)", { 0.0 }, out);
		check(err.isEmpty() && out.size() == 1 && out.at(0) == 16.0, "size 长度");
		err = ev2("numpts(p1w1c3.y)", { 0.0 }, out);
		check(err.isEmpty() && out.size() == 1 && out.at(0) == 16.0, "numpts 点数");
	}
	{
		QVector<double> out;
		QString err = ev2("determinant(p1w1c4.y)", { 0.0 }, out);
		check(err.isEmpty() && out.size() == 1 && std::fabs(out.at(0) - 6.0) < 1e-9,
			"determinant diag(2,3)=6");
		err = ev2("inverse(p1w1c4.y)", { 0.0, 1.0, 2.0, 3.0 }, out);
		check(err.isEmpty() && out.size() == 4
			&& std::fabs(out.at(0) - 0.5) < 1e-12 && std::fabs(out.at(3) - 1.0 / 3.0) < 1e-12,
			"inverse 对角阵逆（按索引采样）");
		err = ev2("eigvalreal(p1w1c4.y)", { 0.0 }, out);
		check(err.isEmpty() && out.size() == 1
			&& (std::fabs(out.at(0) - 2.0) < 1e-6 || std::fabs(out.at(0) - 3.0) < 1e-6),
			"eigvalreal 特征值 2/3（首个）");
		err = ev2("eigvalimag(p1w1c4.y)", { 0.0 }, out);
		check(err.isEmpty() && out.size() == 1 && std::fabs(out.at(0)) < 1e-6, "eigvalimag ≈0");
		err = ev2("eigvecreal(p1w1c4.y)", { 0.0 }, out);
		check(err.isEmpty() && out.size() == 1, "eigvecreal 返回虚拟向量");
	}
	{
		QVector<double> out;
		QString err = ev2("curvex(p1w1c1.y)", { 0.0, 1.0, 2.0 }, out);
		check(err.isEmpty() && out == QVector<double>({ 0.0, 1.0, 2.0 }), "curvex 引用横坐标");
		err = ev2("curvey(p1w1c1.x)", { 0.0, 1.0, 2.0 }, out);
		check(err.isEmpty() && out == QVector<double>({ 0.0, 1.0, 2.0 }), "curvey 引用取值");
		//R63：fold 改幅值折叠（首元素不变其余加倍，长度 M/2+1）
		err = ev2("fold(p1w1c5.y)", { 0.0, 1.0 }, out);
		check(err.isEmpty() && out == QVector<double>({ -1.0, 4.0 }), "fold 幅值折叠 M/2+1（R63 官方口径）");
		err = ev2("intercepts(p1w1c5.y, p1w1c5.x)", { 0.0, 1.0 }, out);
		check(err.isEmpty() && out.size() == 2
			&& std::fabs(out.at(0) - 1.0 / 3.0) < 1e-9 && std::fabs(out.at(1) - 1.4) < 1e-9,
			"intercepts 与零线交点");
		err = ev2("intersect(p1w1c5.y, p1w1c6.y)", { 0.0, 1.0 }, out);
		check(err.isEmpty() && out.size() == 2
			&& std::fabs(out.at(0) - 2.0 / 3.0) < 1e-9 && std::fabs(out.at(1) - 1.2) < 1e-9,
			"intersect 两曲线交点");
	}
	{
		QVector<double> out;
		QString err = ev2("mean(x*2)", { 0.0 }, out);
		checkContains(err, "整向量函数", "非引用参数：mean(x*2) 明确报错");
		err = ev2("polyfit(p1w1c1.x, p1w1c1.y, p1w1c1.y)", { 0.0 }, out);
		checkContains(err, "整向量函数", "数值参数位置传引用：明确报错");
	}

	// =============================================================================
	// =============================================================================
	// 6. 官方 Templex 手册对齐批次（分布/直方图/求根/阶跃/FRF/分块/psd5/batch）
	// =============================================================================
	{
		//标量正态分布：官方示例 cdf(0)=0.5、invcdf(0.5)=0；互逆一致性
		checkNear(evalConst("cdf(0)"), 0.5, "cdf(0)=0.5");
		checkNear(evalConst("invcdf(0.5)"), 0.0, "invcdf(0.5)=0");
		checkNear(evalConst("invcdf(cdf(1.96))"), 1.96, "cdf/invcdf 互逆");
		checkNear(evalConst("cdf(invcdf(0.025))"), 0.025, "cdf(invcdf(0.025))=0.025");
	}
	{
		//pdf/bins 官方语义：[min,max] 均分计数与中点
		QVector<double> out;
		QString err = ev2("pdf(p1w1c2.y, 3)", { 0.0, 1.0, 2.0 }, out);
		check(err.isEmpty() && out == QVector<double>({ 2.0, 0.0, 1.0 }),
			"pdf 直方图计数（p1w1c2={-1,0,3} 3 区间 → {2,0,1}）");
		err = ev2("bins(p1w1c2.y, 3)", { 0.0, 1.0, 2.0 }, out);
		check(err.isEmpty() && out.size() == 3
			&& std::fabs(out.at(0) - (-1.0 + 4.0 / 3.0 / 2.0)) < 1e-9, "bins 区间中点");
	}
	{
		//nr：曲线上求 y=preload 的根（p1w1c1.y={1,2,3} preload=2 → x=1）
		QVector<double> out;
		QString err = ev2("nr(p1w1c1.x, p1w1c1.y, 2)", { 0.0 }, out);
		check(err.isEmpty() && out.size() == 1 && std::fabs(out.at(0) - 1.0) < 1e-12,
			"nr 求 y=2 的根 x=1");
		err = ev2("nr(p1w1c1.x, p1w1c1.y, 9)", { 0.0 }, out);
		check(!err.isEmpty(), "nr 无根报错");
		//iffunc：官方示例 iffunc(1,2,3)=2
		err = ev2("iffunc(1, 2, 3)", { 0.0 }, out);
		check(err.isEmpty() && out.size() == 1 && out.at(0) == 2.0, "iffunc(1,2,3)=2");
		err = ev2("iffunc(0, 2, 3)", { 0.0 }, out);
		check(err.isEmpty() && out.size() == 1 && out.at(0) == 3.0, "iffunc(0,2,3)=3");
	}
	{
		//array：官方示例 array(3)={0,0,0}
		QVector<double> out;
		QString err = ev2("array(4)", { 0.0, 1.0, 2.0, 3.0 }, out);
		check(err.isEmpty() && out == QVector<double>({ 0.0, 0.0, 0.0, 0.0 }),
			"array(4) 全零（按索引采样）");
		err = ev2("array(2, 3)", { 0.0, 1.0, 2.0, 3.0, 4.0, 5.0 }, out);
		check(err.isEmpty() && out.size() == 6, "array(2,3) 展平 6 零");
	}
	{
		//suppress 官方示例：{1,1,1E6,2,2}@0.9 → {1,1,1.5,2,2}
		QVector<double> out;
		QString err = ev2("suppress(p1w1c7.x, p1w1c7.y, 0.9)", { 1.0, 2.0, 3.0, 4.0, 5.0 }, out);
		check(err.isEmpty() && out == QVector<double>({ 1.0, 1.0, 1.5, 2.0, 2.0 }),
			"suppress 官方示例尖峰抑制");
		err = ev2("suppress(p1w1c7.x, p1w1c7.y, 0)", { 1.0 }, out);
		check(!err.isEmpty(), "suppress sharpness=0 报错");
	}
	{
		//mstep：STEP/STEP5/HAVSIN 三种插值在端点/中点的取值 + 变长第二级
		QVector<double> out;
		QString err = ev2("mstep(p1w1c1.x, 1, 1, 0.5, 10, 1.5, 20)",
			{ 0.0, 1.0, 2.0 }, out);
		check(err.isEmpty() && out == QVector<double>({ 10.0, 15.0, 20.0 }),
			"mstep STEP 三点（起/中/止）");
		err = ev2("mstep(p1w1c1.x, 1, 2, 0.5, 10, 1.5, 20)", { 0.0, 1.0, 2.0 }, out);
		check(err.isEmpty() && out == QVector<double>({ 10.0, 15.0, 20.0 }),
			"mstep STEP5 三点");
		err = ev2("mstep(p1w1c1.x, 1, 3, 0.5, 10, 1.5, 20)", { 0.0, 1.0, 2.0 }, out);
		check(err.isEmpty() && out == QVector<double>({ 10.0, 15.0, 20.0 }),
			"mstep HAVSIN 三点");
		err = ev2("mstep(p1w1c1.x, 1, 1, 0.5, 10, 1.5, 20, 1.6, 1.7, 30)",
			{ 0.0, 1.0, 2.0 }, out);
		check(err.isEmpty() && out.size() == 3 && std::fabs(out.at(2) - 30.0) < 1e-12,
			"mstep 变长第二级");
		err = ev2("mstep(p1w1c1.x, 1, 9, 0.5, 10, 1.5, 20)", { 0.0 }, out);
		check(!err.isEmpty(), "mstep 非法 interp_key 报错");
	}
	{
		//getval2：官方示例 getval2({1,2,3,4,5},{4,5,6,7,8},2)=5
		QVector<double> out;
		QString err = ev2("getval2(p1w1c1.x, p1w1c1.y, 1)", { 0.0 }, out);
		check(err.isEmpty() && out.size() == 1 && out.at(0) == 2.0,
			"getval2 命中返回（x=1 → y=2）");
		err = ev2("getval2(p1w1c1.x, p1w1c1.y, 9)", { 0.0 }, out);
		check(!err.isEmpty(), "getval2 未命中报错");
	}
	{
		//FRF 族：H=FFT(输出)/FFT(输入)，输入=输出 → 全 1；长度=nextpow2(N)
		QVector<double> out;
		QString err = ev2("frfmag(p1w1c3.y, p1w1c3.y)",
			{ 0.0, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0,
			  8.0, 9.0, 10.0, 11.0, 12.0, 13.0, 14.0, 15.0 }, out);
		check(err.isEmpty() && out.size() == 16
			&& std::fabs(out.at(0) - 1.0) < 1e-9 && std::fabs(out.at(5) - 1.0) < 1e-9,
			"frfmag 自谱比=1（16 点）");
		err = ev2("frfphase(p1w1c3.y, p1w1c3.y)", { 0.0 }, out);
		check(err.isEmpty() && out.size() == 1 && std::fabs(out.at(0)) < 1e-9,
			"frfphase 自谱比相位=0（按索引采样 1 点）");
		err = ev2("blockfrfmag(p1w1c3.y, p1w1c3.y, 8, 4)", { 0.0, 1.0 }, out);
		check(err.isEmpty() && out.size() == 2
			&& std::fabs(out.at(0) - 1.0) < 1e-9 && std::fabs(out.at(1) - 1.0) < 1e-9,
			"blockfrfmag 块平均 H=1（按索引采样 2 谱线）");
		err = ev2("blockfftmag(p1w1c3.y, 8, 4)",
			{ 0.0, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0 }, out);
		check(err.isEmpty() && out.size() == 8, "blockfftmag 尺寸=2 的幂（按索引采样）");
	}
	{
		//psd5：官方完整算例（256 点 fs=512，块 128 重叠 64）→ 虚拟向量按索引采样
		QVector<double> out;
		QString err = ev2("psd5(p1w1c8.y, p1w1c9.y, 128, 64)",
			{ 0.0, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0, 9.0, 10.0, 11.0,
			  12.0, 13.0 }, out);
		check(err.isEmpty() && out.size() == 14
			&& std::fabs(out.at(4) - 25.0 / 12.0) < 1e-6
			&& std::fabs(out.at(5) - 25.0 / 3.0) < 1e-6
			&& std::fabs(out.at(6) - 25.0 / 12.0) < 1e-6,
			"psd5 官方算例黄金值（20Hz 主瓣+旁瓣）");
		err = ev2("psd5(p1w1c8.y, p1w1c9.y, 128, 64)",
			{ 0.0, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0, 9.0, 10.0, 11.0,
			  12.0, 13.0 }, out);
		check(err.isEmpty() && out.size() == 14
			&& std::fabs(out.at(11) - 4.0 / 3.0) < 1e-6
			&& std::fabs(out.at(12) - 16.0 / 3.0) < 1e-6
			&& std::fabs(out.at(13) - 4.0 / 3.0) < 1e-6,
			"psd5 官方算例黄金值（48Hz 主瓣+旁瓣）");
	}
	{
		//asdcal：type0 真值幅值/type1 RMS（官方注：幅值 1 正弦 RMS=0.71）
		//p1w1c9 信号 256 点（fs=512），块 128（bin 宽 4Hz）：10@20Hz → bin5
		QVector<double> out;
		QString err = ev2("asdcal(p1w1c8.y, p1w1c9.y, 0, 128, 50, 1, 1, 1)",
			{ 0.0, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0 }, out);
		QString dbg;
		for (double v : out)
			dbg += QStringLiteral("%1 ").arg(v, 0, 'g', 8);
		const bool ok6 = err.isEmpty() && out.size() == 7
			&& std::fabs(out.at(5) - 5.0) < 1e-6;
		check(ok6, dbg.isEmpty() ? "asdcal type0 峰值=5@bin5"
			: ("asdcal type0 峰值实测: " + dbg).toUtf8().constData());
		err = ev2("asdcal(p1w1c8.y, p1w1c9.y, 1, 128, 50, 1, 1, 1)",
			{ 0.0, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0 }, out);
		check(err.isEmpty() && out.size() == 7
			&& std::fabs(out.at(5) - 5.0 / std::sqrt(2.0)) < 1e-6,
			"asdcal type1 RMS=5/√2（官方注幅值 1→RMS0.71 同比）");
	}
	{
		//batch：带内直通（理想滤波）与高通滤除
		QVector<double> out;
		QString err = ev2("batch(p1w1c3.x, p1w1c3.y, 0, 1)",
			{ 0.0, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0,
			  8.0, 9.0, 10.0, 11.0, 12.0, 13.0, 14.0, 15.0 }, out);
		check(err.isEmpty() && out.size() == 16
			&& std::fabs(out.at(4) - 100.0 * std::sin(2.0 * 3.14159265358979323846 * 4.0 / 16.0)) < 1e-6
			&& std::fabs(out.at(12) - 100.0 * std::sin(2.0 * 3.14159265358979323846 * 12.0 / 16.0)) < 1e-6,
			"batch 带内直通");
		err = ev2("batch(p1w1c3.x, p1w1c3.y, 1, 0)",
			{ 0.0, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0,
			  8.0, 9.0, 10.0, 11.0, 12.0, 13.0, 14.0, 15.0 }, out);
		double maxAbs = 0.0;
		for (double v : out)
			maxAbs = std::max(maxAbs, std::fabs(v));
		check(err.isEmpty() && maxAbs < 1e-6, "batch 高通滤除带内正弦");
	}
	{
		//resamp 族：rps 恒定 1 → rev 网格=时间网格
		QVector<double> out;
		QString err = ev2("resamprevs(p1w1c1.x, p1w1c1.x, p1w1c6.y)", { 0.0, 1.0, 2.0 }, out);
		check(err.isEmpty() && out == QVector<double>({ 0.0, 1.0, 2.0 }), "resamprevs 转角网格");
		err = ev2("resamptime(p1w1c1.x, p1w1c1.x, p1w1c6.y)", { 0.0, 1.0, 2.0 }, out);
		check(err.isEmpty() && out == QVector<double>({ 0.0, 1.0, 2.0 }), "resamptime 时间点");
		err = ev2("resampresp(p1w1c1.x, p1w1c1.y, p1w1c1.x, p1w1c6.y)", { 0.0, 1.0, 2.0 }, out);
		check(err.isEmpty() && out == QVector<double>({ 1.0, 2.0, 3.0 }), "resampresp 响应重采样");
	}

	// =============================================================================
	// 5. 整向量函数裸 x 实参（R56）：x/X 绑定为完整 X 向量（xVec），随真实
	//    横坐标重采样逐点精确；xVec 须升序；与逐点标量 x 语义并存
	// =============================================================================
	{
		//引用夹具：p1w1c9=32 点 0/2 交替信号（x=时间轴 dt=0.1，fs=10Hz），
		//p1w1c9.x=曲线横坐标引用（镜像弹窗 buildRefData 的 .x 口径
		//CurveRefData::fromCurve：自变量与取值同为曲线横坐标）；
		//p1w1c8=4 点信号（x=时间轴 dt=0.5，fs=2Hz < 3.2·1 → 官方规则不滤波）
		QVector<double> timeAxis, sigAlt;
		for (int i = 0; i < 32; ++i)
		{
			timeAxis.push_back(0.1 * double(i));
			sigAlt.push_back(double(i % 2) * 2.0);
		}
		CurveRefData refSig;
		refSig.ref = QStringLiteral("p1w1c9.y");
		refSig.x = timeAxis;
		refSig.y = sigAlt;
		const CurveRefData refSigX = CurveRefData::fromCurve(
			QStringLiteral("p1w1c9.x"), timeAxis, sigAlt, true);
		CurveRefData refShort;
		refShort.ref = QStringLiteral("p1w1c8.y");
		refShort.x = { 0.0, 0.5, 1.0, 1.5 };
		refShort.y = { 1.0, 2.0, 3.0, 4.0 };
		const QList<CurveRefData> refsX{ refSig, refSigX, refShort };
		auto evX = [&refsX](const char* expr, const QVector<double>& xs,
			const QVector<double>& xv, QVector<double>& out) -> QString
		{
			QString err;
			mCurveExpressionEvaluator::evaluate(QString::fromUtf8(expr), refsX, xs,
				out, err, nullptr, xv);
			return err;
		};

		{
			//绑定为整向量：fs=10 ≥ 3.2·1 → 真滤波，Nyquist 交替能量被强衰减
			//（fL=2.5Hz，衰减系数约 0.06）→ 内部点被拉向均值 1
			QVector<double> out;
			QString err = evX("saefilter(x, p1w1c9.y, 1)",
				{ 0.5, 1.6 }, timeAxis, out);
			check(err.isEmpty() && out.size() == 2
				&& std::fabs(out.at(0) - 1.0) < 0.5
				&& std::fabs(out.at(1) - 1.0) < 0.5,
				"saefilter(x, ref, c) 裸 x 绑定整向量真滤波");
		}
		{
			//与 .x 引用形态对拍：X 行=时间列（弹窗主用法）时两形态在同一组时间
			//采样点上逐点同值——引用形态的虚拟横坐标=曲线真实横坐标（旧口径取
			//采样索引，时间值对索引轴插值，整向量函数输出失真成平线）
			QVector<double> outBare, outRef;
			const QVector<double> timeSamples = { 0.0, 0.5, 1.6, 3.1 };
			QString e1 = evX("saefilter(x, p1w1c9.y, 1)", timeSamples, timeAxis, outBare);
			QString e2 = evX("saefilter(p1w1c9.x, p1w1c9.y, 1)", timeSamples,
				QVector<double>(), outRef);
			check(e1.isEmpty() && e2.isEmpty() && outBare.size() == 4
				&& outRef.size() == 4,
				"saefilter 裸 x 与引用形态均可求值");
			bool same = true;
			for (int i = 0; i < outBare.size() && same; ++i)
				same = std::fabs(outBare.at(i) - outRef.at(i)) < 1e-9;
			check(same, "裸 x 与 .x 引用形态在时间轴上逐点同值");
		}
		{
			//官方规则按绑定时间轴判定：fs=2 < 3.2·1 → 不滤波原样返回，
			//且虚拟横坐标=xVec → 节点采样逐点精确还原
			QVector<double> out;
			QString err = evX("saefilter(x, p1w1c8.y, 1)",
				{ 0.0, 0.5, 1.0, 1.5 }, { 0.0, 0.5, 1.0, 1.5 }, out);
			check(err.isEmpty() && out == QVector<double>({ 1.0, 2.0, 3.0, 4.0 }),
				"saefilter fs<3.2·class 按 xVec 判定不滤波");
		}
		{
			//xVec 乱序：明确报错不静默（插值/滤波假设升序）
			QVector<double> out;
			QString err = evX("saefilter(x, p1w1c9.y, 1)",
				{ 0.0 }, { 0.0, 0.2, 0.1, 0.3 }, out);
			checkContains(err, "升序", "xVec 乱序报错");
		}
		{
			//聚合同样接受裸 x：mean(x) 现算成常量（xVec 均值）
			QVector<double> out;
			QString err = evX("mean(x)", { 0.5 }, { 0.0, 1.0, 2.0 }, out);
			check(err.isEmpty() && out.size() == 1
				&& std::fabs(out.at(0) - 1.0) < 1e-9, "mean(x) 聚合整向量");
		}
		{
			//双语义并存：实参位置 x=整向量，表达式其余位置 x=逐点标量
			QVector<double> bareOnly, mixed;
			QString e1 = evX("saefilter(x, p1w1c8.y, 1)", { 0.0, 1.0 },
				{ 0.0, 0.5, 1.0, 1.5 }, bareOnly);
			QString e2 = evX("saefilter(x, p1w1c8.y, 1) + 0*x", { 0.0, 1.0 },
				{ 0.0, 0.5, 1.0, 1.5 }, mixed);
			check(e1.isEmpty() && e2.isEmpty() && bareOnly == mixed,
				"整向量 x 与逐点标量 x 并存");
		}
	}

	// =============================================================================
	// 6. 曲线 .x 引用口径与 X 行函数表达式整向量求值（定义曲线测试部反馈：
	//    derivative 输出失真 / freq 无法作 X / 谱向量配不上频率轴）
	// =============================================================================
	{
		//夹具：p1w1c10=16 点余弦 10·cos(2πk/16)，时间轴 dt=0.001（非索引形态；
		//谱长 16==时间点数，是"谱向量被放到时间轴上插值"的易错形态）
		const double kPi = 3.14159265358979323846;
		QVector<double> t16, c16, idx16;
		for (int k = 0; k < 16; ++k)
		{
			t16.push_back(0.001 * double(k));
			c16.push_back(10.0 * std::cos(2.0 * kPi * double(k) / 16.0));
			idx16.push_back(double(k));
		}
		//弹窗/模板重放装配引用数据的唯一样
		QList<CurveRefData> refs6;
		refs6 << CurveRefData::fromCurve(QStringLiteral("p1w1c10.x"), t16, c16, true)
		      << CurveRefData::fromCurve(QStringLiteral("p1w1c10.y"), t16, c16, false);
		auto ev6 = [&refs6](const char* expr, const QVector<double>& xs,
			QVector<double>& out) -> QString
		{
			QString err;
			mCurveExpressionEvaluator::evaluate(QString::fromUtf8(expr), refs6, xs, out, err);
			return err;
		};
		//镜像弹窗 X 行=函数表达式：整向量求值得 X 向量
		auto evVec6 = [&refs6](const char* expr, QVector<double>& out) -> QString
		{
			QString err;
			mCurveExpressionEvaluator::evaluateVector(QString::fromUtf8(expr), refs6, out, err);
			return err;
		};
		auto allNear = [](const QVector<double>& a, const QVector<double>& b, double eps)
		{
			if (a.size() != b.size())
				return false;
			for (int i = 0; i < a.size(); ++i)
				if (!(std::fabs(a.at(i) - b.at(i)) < eps))
					return false;
			return true;
		};

		{
			//fromCurve：.x 引用的自变量与取值同为曲线横坐标；.y 自变量=横坐标
			const CurveRefData rx = CurveRefData::fromCurve(
				QStringLiteral("p1w1c10.x"), t16, c16, true);
			const CurveRefData ry = CurveRefData::fromCurve(
				QStringLiteral("p1w1c10.y"), t16, c16, false);
			check(rx.ref == QStringLiteral("p1w1c10.x") && rx.x == t16 && rx.y == t16,
				"fromCurve .x：自变量与取值同为曲线横坐标");
			check(ry.x == t16 && ry.y == c16, "fromCurve .y：自变量=横坐标、取值=Y 数据");
			//.x 引用沿曲线逐点等于采样点横坐标（旧口径=采样索引，时间轴上取到的
			//是索引轴 [0,1) 区间的插值）
			QVector<double> out;
			QString err = ev6("p1w1c10.x", t16, out);
			check(err.isEmpty() && allNear(out, t16, 1e-15), ".x 引用沿曲线逐点等于横坐标");
			err = ev6("p1w1c10.y / p1w1c10.x", t16, out);
			check(err.isEmpty() && out.size() == 16
				&& std::fabs(out.at(8) - c16.at(8) / t16.at(8)) < 1e-6
				&& std::fabs(out.at(12) - c16.at(12) / t16.at(12)) < 1e-6,
				"y/x 逐点表达式：.x 引用取到该点真实横坐标");
		}
		{
			//derivative(p.x, p.y)：输出落在真实横坐标上（旧口径 .x 自变量=采样
			//索引，时间轴采样值全落在索引区间 [0,1) → 整条曲线取首两点值成平线）
			QVector<double> out;
			QString err = ev6("derivative(p1w1c10.x, p1w1c10.y)", t16, out);
			const double d4 = (c16.at(5) - c16.at(3)) / (t16.at(5) - t16.at(3));
			const double d12 = (c16.at(13) - c16.at(11)) / (t16.at(13) - t16.at(11));
			check(err.isEmpty() && out.size() == 16
				&& std::fabs(out.at(4) - d4) < 1e-6
				&& std::fabs(out.at(12) - d12) < 1e-6,
				"derivative(.x, .y) 在时间轴上逐点还原 dy/dx");
		}
		{
			//evaluateVector：整条表达式是整向量函数（可嵌套链/外层括号）→ 自然长度
			QVector<double> xv;
			QString err = evVec6("freq(p1w1c10.y)", xv);
			bool ok = err.isEmpty() && xv.size() == 16;
			for (int k = 0; ok && k < 16; ++k)
				ok = std::fabs(xv.at(k) - double(k) / 16.0) < 1e-12;
			check(ok, "evaluateVector freq(ref)：M=16 点频率轴 k/M");
			QVector<double> xp;
			err = evVec6("( freq( p1w1c10.y ) )", xp);
			check(err.isEmpty() && xp == xv, "evaluateVector 外层括号不计");
			err = evVec6("fftmag(p1w1c10.y)", xv);
			check(err.isEmpty() && xv.size() == 16
				&& std::fabs(xv.at(1) - 80.0) < 1e-6
				&& std::fabs(xv.at(15) - 80.0) < 1e-6, "evaluateVector fftmag(ref)：自然长度谱向量");
			//仅由新域虚拟向量与标量复合 → 按最终表达式里留存的最长者取自然长度
			//（被外层函数消费的中间虚拟量不计）
			err = evVec6("fold(freq(p1w1c10.y))/2", xv);
			ok = err.isEmpty() && xv.size() == 9;
			for (int k = 0; ok && k < 9; ++k)
				ok = std::fabs(xv.at(k) - double(k) / 16.0) < 1e-12;
			check(ok, "evaluateVector fold(freq)/2：M/2+1=9 点单边频率轴");
			err = evVec6("freq(p1w1c10.y) * 1000", xv);
			ok = err.isEmpty() && xv.size() == 16;
			for (int k = 0; ok && k < 16; ++k)
				ok = std::fabs(xv.at(k) - 1000.0 * double(k) / 16.0) < 1e-9;
			check(ok, "evaluateVector freq(ref)*1000：复合缩放仍取自然长度");
		}
		{
			//evaluateVector 其余形态：在首个引用的横坐标上逐点求值；报错口径
			QVector<double> xv, ref;
			QString err = evVec6("derivative(p1w1c10.x, p1w1c10.y)", xv);
			ev6("derivative(p1w1c10.x, p1w1c10.y)", t16, ref);
			check(err.isEmpty() && allNear(xv, ref, 1e-9),
				"evaluateVector 同轴变换：与时间轴逐点求值同值");
			err = evVec6("p1w1c10.x * 2", xv);
			check(err.isEmpty() && xv.size() == 16
				&& std::fabs(xv.at(3) - 2.0 * t16.at(3)) < 1e-15,
				"evaluateVector 含引用表达式：在首个引用横坐标上逐点求值");
			err = evVec6("abc", xv);
			checkContains(err, "X 向量表达式须含曲线向量引用",
				"evaluateVector 无引用无整向量函数报错");
			check(xv.isEmpty(), "evaluateVector 失败 out 清空");
			err = evVec6("FFTmag(p1w1c10.y)", xv);
			checkContains(err, "fftmag", "未知函数大小写不符：提示目录内正确写法");
			checkContains(err, "区分大小写", "未知函数大小写不符：说明原因");
			check(xv.isEmpty(), "未知函数求值 out 清空");
		}
		{
			//频谱惯用法：X 行=freq(...)、Y=fftmag(...)——谱向量无实数横坐标，在频率
			//轴上按索引对位。N=16 为 2 的幂（谱长==时间点数）是旧口径的易错形态：
			//谱向量被放在时间轴 (0..0.015) 上按频率值 (0..0.9375) 插值，整条曲线
			//被钳到末 bin
			QVector<double> freqs, mag;
			QString ex = evVec6("freq(p1w1c10.y)", freqs);
			QString ey = ev6("fftmag(p1w1c10.y)", freqs, mag);
			check(ex.isEmpty() && ey.isEmpty() && freqs.size() == 16 && mag.size() == 16,
				"谱曲线 X=freq / Y=fftmag 等长配对");
			check(mag.size() == 16 && std::fabs(mag.at(0)) < 1e-6
				&& std::fabs(mag.at(1) - 80.0) < 1e-6
				&& std::fabs(mag.at(15) - 80.0) < 1e-6
				&& std::fabs(mag.at(8)) < 1e-6,
				"Y=fftmag 在频率轴上逐 bin 还原（bin1/15=80，其余≈0）");
			QVector<double> magIdx;
			ev6("fftmag(p1w1c10.y)", idx16, magIdx);
			check(magIdx.size() == 16 && allNear(mag, magIdx, 1e-9),
				"频率轴采样与全索引采样逐 bin 同值");
			QVector<double> mag2;
			ev6("fftmag(p1w1c10.y) * 2", freqs, mag2);
			check(mag2.size() == 16 && std::fabs(mag2.at(1) - 160.0) < 1e-6,
				"复合 Y 表达式（谱向量×标量）同样按索引对位");
			//单边谱：X=fold(freq)/2 配 Y=fold(fftmag)
			QVector<double> f1, m1;
			ex = evVec6("fold(freq(p1w1c10.y))/2", f1);
			ey = ev6("fold(fftmag(p1w1c10.y))", f1, m1);
			check(ex.isEmpty() && ey.isEmpty() && f1.size() == 9 && m1.size() == 9
				&& std::fabs(f1.at(8) - 0.5) < 1e-12
				&& std::fabs(m1.at(1) - 160.0) < 1e-6,
				"单边谱 X=fold(freq)/2 配 Y=fold(fftmag)");
			//X 行=时间列（既有写法）：谱向量仍按序落到前 N 个时间点上，行为不变
			QVector<double> magT;
			ey = ev6("fftmag(p1w1c10.y)", t16, magT);
			check(ey.isEmpty() && magT.size() == 16
				&& std::fabs(magT.at(1) - 80.0) < 1e-6
				&& std::fabs(magT.at(15) - 80.0) < 1e-6,
				"X 行=时间列时谱向量按序取前 N 个 bin（既有行为不变）");
		}
		{
			//目录标记：新域输出按索引对位，同轴变换不标记
			const auto indexAxis = [](const char* name)
			{
				const mCurveMathFunctions::FuncInfo* f =
					mCurveMathFunctions::find(QString::fromUtf8(name));
				return f && f->indexAxisOutput;
			};
			check(indexAxis("freq") && indexAxis("fftmag") && indexAxis("psd")
				&& indexAxis("dftmag") && indexAxis("blockfftmag") && indexAxis("frfmag")
				&& indexAxis("coherence") && indexAxis("pdf") && indexAxis("bins")
				&& indexAxis("ifft"), "谱类/分箱/新域输出函数标记 indexAxisOutput");
			check(!indexAxis("derivative") && !indexAxis("hilbert") && !indexAxis("fold")
				&& !indexAxis("integral") && !indexAxis("lininterp"),
				"同轴变换函数不标记 indexAxisOutput");
		}
	}

	// =============================================================================
	std::printf("\n%d cases, %d failures\n", g_cases, g_failures);
	return g_failures == 0 ? 0 : 1;
}
