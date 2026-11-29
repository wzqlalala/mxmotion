// qa_oob_repro.cpp -- 缺陷修复验证（独立 QA，不改实现）
//
// 原缺陷：intersect(a, b) 当 b 的点数少于 a 时越界读——
//   xfIntersect 以 (xa=a 的横坐标, yb=b 的取值) 调 interpAt——两个序列来自
//   不同的引用且长度未校验；interpAt 内 lower_bound 定位后访问 ys[i-1]/ys[i]，
//   i 最大可到 len(xa)-1 > len(yb)-1 → QVector 越界读
//   （Debug 下触发 qvector.h(444) "index out of range" 断言中止）。
//   复现表达式: intersect(p1w1c11.y, p1w1c8.y)，a=4 点，b=2 点。
//
// 修复验证：xfIntersect 现校验 len(a)==len(b)，应返回 false 且 errMsg 为
//   "两曲线点数须一致（同 x 约定：4 ≠ 2）"。
// 本程序退出码：0 = 修复有效；1 = 缺陷复现（未报错或仍越界）。
#include "mCurveMathExpression.h"
#include "mCurveMathFunctions.h"
#include "mCurveExpressionEvaluator.h"

#include <QList>
#include <QString>
#include <QVector>
#include <cstdio>

//MSVC Debug：把 CRT 断言输出重定向到 stderr 并中止（避免"Debug Assertion Failed"
//模态对话框挂起无人值守的运行）
#ifdef _MSC_VER
#ifdef _DEBUG
#include <crtdbg.h>
static void forceAssertToStderr()
{
	_CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
	_CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
	_CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE);
	_CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);
}
#else
static void forceAssertToStderr() {}
#endif
#else
static void forceAssertToStderr() {}
#endif

using namespace PostCurve;

int main()
{
	setvbuf(stdout, nullptr, _IONBF, 0);
	forceAssertToStderr();

	QList<CurveRefData> refs;
	CurveRefData a;   //4 点曲线 a = {1,2,3,4}，横坐标 0..3
	a.ref = QStringLiteral("p1w1c11.y");
	a.x = { 0.0, 1.0, 2.0, 3.0 };
	a.y = { 1.0, 2.0, 3.0, 4.0 };
	CurveRefData b;   //2 点曲线 b = {0.5,1.5}
	b.ref = QStringLiteral("p1w1c8.y");
	b.x = { 0.0, 1.0 };
	b.y = { 0.5, 1.5 };
	refs.push_back(a);
	refs.push_back(b);

	QVector<double> out;
	QString err;
	std::printf("[verify] evaluate intersect(p1w1c11.y, p1w1c8.y) (a=4点, b=2点)...\n");
	const bool ok = mCurveExpressionEvaluator::evaluate(
		QStringLiteral("intersect(p1w1c11.y, p1w1c8.y)"), refs, { 0.0, 1.0 }, out, err);
	std::printf("[verify] ok=%d err=\"%s\" out=%d 项\n",
		int(ok), err.toUtf8().constData(), out.size());
	if (!ok && err.contains(QStringLiteral("点数须一致")))
	{
		std::printf("[verify] PASS：长度校验生效，越界读已消除（BUG-1 修复验证通过）\n");
		return 0;
	}
	std::printf("[verify] FAIL：未按约定报长度错误（缺陷可能复现，请核查 xfIntersect）\n");
	return 1;
}
