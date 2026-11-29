#include "mCurveExpressionEvaluator.h"
#include "mCurveMathExpression.h"
#include "mCurveMathFunctions.h"

//QT
#include <QRegularExpression>

//STL
#include <algorithm>
#include <cmath>
#include <limits>

namespace PostCurve
{
	namespace
	{
		//曲线向量引用模式：p页w视口c曲线.向量（x/y），大小写不敏感
		//（含向量字母——20261104 修正：原 [xy] 仅小写，大写 .Y 提取不到）
		const QRegularExpression& refPattern()
		{
			static const QRegularExpression re(
				QStringLiteral("\\b[pP](\\d+)[wW](\\d+)[cC](\\d+)\\.([XxYy])\\b"));
			return re;
		}

		//引用名转合法变量名（'.' 不在变量名字符集内，用双下划线代替）
		QString mangleRef(const QString& ref)
		{
			return QString(ref).toLower().replace(QLatin1Char('.'), QStringLiteral("__"));
		}

		//线性插值：xs 升序；采样点在区间外取端点值
		double interpolate(const QVector<double>& xs, const QVector<double>& ys, double x)
		{
			const int n = xs.size();
			if (n == 0)
				return 0.0;
			if (n == 1 || x <= xs.first())
				return ys.first();
			if (x >= xs.last())
				return ys.last();
			const auto it = std::lower_bound(xs.cbegin(), xs.cend(), x);
			const int i = int(it - xs.cbegin());
			const double x0 = xs[i - 1], x1 = xs[i];
			const double y0 = ys[i - 1], y1 = ys[i];
			if (x1 == x0)
				return y1;
			return y0 + (y1 - y0) * (x - x0) / (x1 - x0);
		}

		//预替换实参形态：曲线引用（pNwMcK.[XxYy]）| 虚拟向量名（__vxN）| 裸
		//x/X（R56：绑定为完整 X 向量）| 数值字面量（polyfit 阶数/kaiser beta
		//等）。注意全部写成非捕获组——嵌进外层调用模式时不得改变分组编号
		//（captured(1)=函数名，captured(2..4)=实参）
		QString vecArgPattern()
		{
			return QStringLiteral("(?:\\b[pP]\\d+[wW]\\d+[cC]\\d+\\.[XxYy]\\b|__vx\\d+"
				"|\\b[xX]\\b"
				"|-?(?:\\d+\\.?\\d*|\\.\\d+)(?:[eE][+-]?\\d+)?)");
		}

		//目录中已实现、可预替换的整向量函数名（正则备选串）
		const QStringList& implementedVecNames()
		{
			static const QStringList names = []
			{
				QStringList out;
				for (const mCurveMathFunctions::FuncInfo& f : mCurveMathFunctions::catalog())
					if (f.implemented && (f.aggU || f.vecFn))
						out << QRegularExpression::escape(f.name);
				return out;
			}();
			return names;
		}

		//整向量函数调用模式：func(arg[, arg]... 最多 8 个)，实参形态见
		//vecArgPattern，实参个数/种类由目录 paramKinds 在替换时校验
		//（必填数=params.size()，可选数=paramKinds.size()-params.size()，
		//mstep 型变参按 3 个标量一组无限追加）
		const QRegularExpression& vecCallPattern()
		{
			static const QRegularExpression re = []
			{
				const QString names = implementedVecNames().join(QLatin1Char('|'));
				const QString pattern = names.isEmpty()
					? QStringLiteral("(?!x)x")   //永不匹配占位
					: QStringLiteral("\\b(%1)\\s*\\(\\s*(%2)"
						"(?:\\s*,\\s*(%2))?(?:\\s*,\\s*(%2))?(?:\\s*,\\s*(%2))?"
						"(?:\\s*,\\s*(%2))?(?:\\s*,\\s*(%2))?(?:\\s*,\\s*(%2))?"
						"(?:\\s*,\\s*(%2))?(?:\\s*,\\s*(%2))?(?:\\s*,\\s*(%2))?"
						"(?:\\s*,\\s*(%2))?(?:\\s*,\\s*(%2))?(?:\\s*,\\s*(%2))?"
						"(?:\\s*,\\s*(%2))?\\s*\\)")
						.arg(names, vecArgPattern());
				return QRegularExpression(pattern);
			}();
			return re;
		}

		//对 expr 应用一轮整向量函数替换：聚合现算成括号常量代回，向量变换生成
		//"虚拟向量"（__vxN，随引用同样逐点插值）后以名字代回。可嵌套（如
		//mean(delta(p1w1c1.y))）：外层模式随后续轮次再命中。实参按目录
		//paramKinds 解析（"v"=曲线引用/虚拟向量/裸 x，"s"=数值字面量）；
		//形参不匹配或实参形态不符（如 mean(x*2)）则跳过本轮（引擎报"整向量
		//函数"错误）。xVec=裸 x/X 实参绑定的完整 X 向量（R56，见文件头注释；
		//调用方已保证非空——xSamples 兜底）。出错（引用缺数据/函数报错）写
		//errMsg 并返回空串
		QString applyVecSubstitution(const QString& expr,
			const QHash<QString, const CurveRefData*>& refMap,
			const QVector<double>& xVec,
			QList<CurveRefData>& virtuals, bool& changed, QString& errMsg)
		{
			const QRegularExpression& re = vecCallPattern();
			auto it = re.globalMatch(expr);
			if (!it.hasNext())
				return expr;
			QString out;
			int last = 0;
			while (it.hasNext())
			{
				const QRegularExpressionMatch m = it.next();
				const mCurveMathFunctions::FuncInfo* info =
					mCurveMathFunctions::find(m.captured(1));
				if (!info || !(info->aggU || info->vecFn))
					continue;   //模式由目录生成，理论上不发生

				//实参数量（captured(2..9)，未取到的组为空）
				int argc = 0;
				for (int gi = 2; gi <= 13; ++gi)
					if (!m.captured(gi).isEmpty())
						argc = gi - 1;
				//形参匹配：必填数=params.size()，可选至 paramKinds.size()；
				//mstep 型变参在必填数以上按 3 个标量一组追加
				bool arityOk;
				if (info->variadicTripleScalars)
					arityOk = argc >= info->params.size()
						&& (argc - info->params.size()) % 3 == 0;
				else
					arityOk = argc >= info->params.size()
						&& argc <= info->paramKinds.size();
				if (!arityOk || argc == 0)
					continue;   //形参不匹配：留给引擎给出明确错误

				//按参数种类解析：'v' 收 (y, x) 序列，'s' 收数值字面量
				mCurveMathFunctions::VecArgs va;
				QVector<double> scalars;
				bool ok = true;
				bool kindMismatch = false;
				for (int i = 0; i < argc && ok; ++i)
				{
					const QString arg = m.captured(2 + i);
					//变参追加组均为标量（超出 paramKinds 的部分按 "s" 处理）
					const QString kind = i < info->paramKinds.size()
						? info->paramKinds.at(i) : QStringLiteral("s");
					if (kind == QLatin1String("s"))
					{
						bool numOk = false;
						const double v = arg.toDouble(&numOk);
						if (!numOk)
						{
							kindMismatch = true;   //数值参数不是字面量（引用/表达式）
							break;
						}
						scalars.push_back(v);
						continue;
					}
					if (arg.startsWith(QLatin1String("__vx")))
					{
						bool idxOk = false;
						const int idx = arg.mid(4).toInt(&idxOk);
						if (idxOk && idx >= 0 && idx < virtuals.size())
						{
							va.ys.push_back(&virtuals[idx].y);
							va.xs.push_back(&virtuals[idx].x);
						}
						else
						{
							errMsg = QStringLiteral("引用向量 “%1” 无有效数据").arg(arg);
							ok = false;
						}
						continue;
					}
					//裸 x/X（R56）：绑定为完整 X 向量——取值序列与横坐标同为
					//xVec（其本身即横坐标轴，输出虚拟向量随真实横坐标重采样
					//逐点精确，与 .x 引用的索引轴口径不同）；须升序（插值/
					//滤波假设），乱序明确报错不静默
					if (arg.length() == 1
						&& (arg.at(0) == QLatin1Char('x') || arg.at(0) == QLatin1Char('X')))
					{
						bool ascOk = !xVec.isEmpty();
						for (int i = 1; ascOk && i < xVec.size(); ++i)
							ascOk = xVec.at(i) >= xVec.at(i - 1);
						if (!ascOk)
						{
							errMsg = xVec.isEmpty()
								? QStringLiteral("整向量函数的 x 实参无 X 向量数据")
								: QStringLiteral("整向量函数的 x 实参须为升序序列（X 向量存在乱序）");
							ok = false;
							continue;
						}
						va.ys.push_back(&xVec);
						va.xs.push_back(&xVec);
						continue;
					}
					const CurveRefData* d = refMap.value(arg.toLower());
					if (!d)
					{
						errMsg = QStringLiteral("引用向量 “%1” 无有效数据").arg(arg);
						ok = false;
						continue;
					}
					va.ys.push_back(&d->y);
					va.xs.push_back(&d->x);
				}
				if (!ok)
					return QString();
				if (kindMismatch)
				{
					//预替换不适用（如 mean(x*2)/polyfit 传引用作阶数）：整段原样
					//保留，交由引擎给出"整向量函数"明确报错
					out += expr.mid(last, m.capturedEnd() - last);
					last = m.capturedEnd();
					continue;
				}

				QString replacement;
				QString err;
				if (info->kind == mCurveMathFunctions::Kind::Aggregate && info->aggU)
				{
					const double v = info->aggU(va, scalars, &err);
					if (!err.isEmpty())
					{
						errMsg = err;
						return QString();
					}
					//非有限值（inf/nan，如质心退化）直接报错：替换文本会被引擎
					//当未知变量名，报错误导
					if (!std::isfinite(v))
					{
						errMsg = QStringLiteral("函数 %1 计算结果为非有限值（inf/nan）")
							.arg(info->name);
						return QString();
					}
					replacement = QStringLiteral("(%1)").arg(QString::number(v, 'g', 17));
				}
				else if (info->kind == mCurveMathFunctions::Kind::VectorTransform && info->vecFn)
				{
					const QVector<double> vec = info->vecFn(va, scalars, &err);
					if (!err.isEmpty())
					{
						errMsg = err;
						return QString();
					}
					CurveRefData v;
					v.ref = QStringLiteral("__vx%1").arg(virtuals.size());
					//输出横坐标：缺省承首个向量实参的横坐标；新域输出（频谱 bin/
					//分箱等，目录 indexAxisOutput）无实数横坐标，留空=按采样索引对位
					v.x = (info->indexAxisOutput || va.xs.isEmpty())
						? QVector<double>() : *va.xs[0];
					v.y = vec;
					virtuals.push_back(v);
					replacement = v.ref;
				}
				else
					continue;   //目录不一致，跳过
				out += expr.mid(last, m.capturedStart() - last);
				out += replacement;
				last = m.capturedEnd();
				changed = true;
			}
			out += expr.mid(last);
			return out;
		}

		//表达式中出现的"目录内未实现"函数名（《函数类型.xlsx》红色标注项）。
		//预检给出可定位的明确报错（引擎对未知名字也会报"未知函数"，此处消息更聚合）
		QStringList unimplementedFuncs(const QString& expression)
		{
			static const QRegularExpression funcCall(
				QStringLiteral("\\b([A-Za-z_][A-Za-z0-9_]*)\\s*\\("));
			QStringList out;
			const QList<mCurveExpressionEvaluator::MathFuncInfo>& table =
				mCurveExpressionEvaluator::functionTable();
			auto it = funcCall.globalMatch(expression);
			while (it.hasNext())
			{
				const QString name = it.next().captured(1).toLower();
				for (const mCurveExpressionEvaluator::MathFuncInfo& info : table)
				{
					if (info.name.compare(name, Qt::CaseInsensitive) == 0)
					{
						if (!info.implemented && !out.contains(info.name))
							out.push_back(info.name);
						break;
					}
				}
			}
			return out;
		}

		//求值前置产物（逐点求值与整向量求值共用）
		struct PreparedExpr
		{
			QStringList refNames;                   //原表达式中的曲线引用（小写、去重保序）
			QHash<QString, const CurveRefData*> refMap;
			QString expr;                           //预替换后的表达式（整向量函数已换成虚拟向量名 __vxN）
			QList<CurveRefData> virtuals;           //虚拟向量（__vxN 的下标即表序）
		};

		//求值前置：未实现函数预检、引用收集与数据校验（缺项/空数据直接报错，
		//不再猜测替代）、聚合/向量变换预替换（可嵌套，迭代至不动点：mean(p1w1c1.y)
		//现算成常量、delta(p1w1c1.y) 生成虚拟向量，剩余表达式为逐点标量形态）。
		//xVec=裸 x/X 实参绑定的完整 X 向量（R56，见文件头注释；调用方保证非空）
		bool prepare(const QString& expression, const QList<CurveRefData>& refs,
			const QVector<double>& xVec, PreparedExpr& p, QString& errMsg)
		{
			//未实现函数预检（函数页红色标注项），命中即报错
			const QStringList notImpl = unimplementedFuncs(expression);
			if (!notImpl.isEmpty())
			{
				errMsg = QStringLiteral("函数尚未实现（函数页红色标注项）：%1")
					.arg(notImpl.join(QStringLiteral(", ")));
				return false;
			}

			//引用收集与数据校验；缺项直接报错（不再猜测替代）
			p.refNames = mCurveExpressionEvaluator::extractRefs(expression);
			for (const CurveRefData& r : refs)
				p.refMap.insert(r.ref.toLower(), &r);
			QStringList missing;
			for (const QString& ref : p.refNames)
				if (!p.refMap.contains(ref))
					missing.push_back(ref);
			if (!missing.isEmpty())
			{
				errMsg = QStringLiteral("引用向量无数据：%1").arg(missing.join(QStringLiteral(", ")));
				return false;
			}
			for (const QString& ref : p.refNames)
			{
				const CurveRefData* d = p.refMap.value(ref);
				if (d->x.isEmpty() || d->x.size() != d->y.size())
				{
					errMsg = QStringLiteral("引用向量 “%1” 无有效数据").arg(ref);
					return false;
				}
			}

			p.expr = expression;
			for (int pass = 0; pass < 10; ++pass)
			{
				bool changed = false;
				p.expr = applyVecSubstitution(p.expr, p.refMap, xVec, p.virtuals, changed, errMsg);
				if (p.expr.isEmpty())
				{
					if (errMsg.isEmpty())
						errMsg = QStringLiteral("整向量函数求值失败");
					return false;
				}
				if (!changed)
					break;
			}
			return true;
		}

		//虚拟向量在采样点 s（横坐标 xv）的取值：无横坐标（纯数值参数型函数如窗
		//函数、新域输出）或长度与横坐标不一致（拼接/求根/交点等变长结果）→ 按
		//采样索引取值，越界取末值；否则随引用同样线性插值
		double virtualSample(const CurveRefData& v, int s, double xv)
		{
			const QVector<double>& vx = v.x;
			const QVector<double>& vy = v.y;
			return (vx.isEmpty() || vy.size() != vx.size())
				? (s < vy.size() ? vy.at(s) : (vy.isEmpty() ? 0.0 : vy.last()))
				: interpolate(vx, vy, xv);
		}

		//结果逐值清洗（R40）：±inf→NaN（数学域 NaN 保留），非有限点数带出
		void cleanNonFinite(QVector<double>& values, int* nonFiniteCount)
		{
			int nonFinite = 0;
			constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
			for (double& v : values)
			{
				if (!std::isfinite(v))
				{
					v = kNaN;
					++nonFinite;
				}
			}
			if (nonFiniteCount)
				*nonFiniteCount = nonFinite;
		}

		//逐点求值：xSamples 各采样点处引用按自身横坐标插值、虚拟向量取值
		//（virtualSample），引擎单点求值；compile 失败/异常经 errMsg 带出
		//（返回 false，outY 清空）
		bool evalPointwise(const PreparedExpr& p, const QVector<double>& xSamples,
			QVector<double>& outY, QString& errMsg, int* nonFiniteCount)
		{
			//引用名转合法变量名后重组表达式（虚拟向量名无 '.'，不受影响）
			QString mangled = p.expr;
			for (const QString& ref : p.refNames)
				mangled.replace(ref, mangleRef(ref), Qt::CaseInsensitive);

			QVector<double> refVals(p.refNames.size(), 0.0);
			QVector<double> virtualVals(p.virtuals.size(), 0.0);
			double xv = 0.0;
			try
			{
				mCurveMathExpression engine;
				engine.setVariable(QStringLiteral("x"), &xv);
				for (int i = 0; i < p.refNames.size(); ++i)
					engine.setVariable(mangleRef(p.refNames.at(i)), &refVals[i]);
				for (int i = 0; i < p.virtuals.size(); ++i)
					engine.setVariable(p.virtuals.at(i).ref, &virtualVals[i]);
				//pi/e 常量由引擎预置；deg2rad/rad2deg 等已在函数目录
				if (!engine.compile(mangled, errMsg))
				{
					outY.clear();
					return false;
				}

				outY.resize(xSamples.size());
				for (int s = 0; s < xSamples.size(); ++s)
				{
					xv = xSamples.at(s);
					for (int i = 0; i < p.refNames.size(); ++i)
					{
						const CurveRefData* d = p.refMap.value(p.refNames.at(i));
						refVals[i] = interpolate(d->x, d->y, xv);
					}
					for (int i = 0; i < p.virtuals.size(); ++i)
						virtualVals[i] = virtualSample(p.virtuals.at(i), s, xv);
					outY[s] = engine.eval();
				}
				cleanNonFinite(outY, nonFiniteCount);
				return true;
			}
			catch (...)
			{
				errMsg = QStringLiteral("表达式求值发生未知异常");
				outY.clear();
				return false;
			}
		}

		//剥去整体包裹的配对括号："(freq(a))" 的预替换形态 "( __vx0 )" → "__vx0"；
		//首括号的配对括号不在末位（如 "(a)+(b)"）原样返回
		QString stripOuterParens(QString s)
		{
			s = s.trimmed();
			while (s.size() >= 2 && s.at(0) == QLatin1Char('(')
				&& s.at(s.size() - 1) == QLatin1Char(')'))
			{
				int depth = 0;
				bool wraps = false;
				for (int i = 0; i < s.size(); ++i)
				{
					const QChar c = s.at(i);
					if (c == QLatin1Char('('))
						++depth;
					else if (c == QLatin1Char(')'))
					{
						--depth;
						if (depth == 0)
						{
							wraps = (i == s.size() - 1);
							break;
						}
					}
				}
				if (!wraps)
					break;
				s = s.mid(1, s.size() - 2).trimmed();
			}
			return s;
		}
	}

	const QList<mCurveExpressionEvaluator::MathFuncInfo>& mCurveExpressionEvaluator::functionTable()
	{
		//适配自 mCurveMathFunctions 目录（唯一样）：UI"函数"页展示 + 红黑标记
		static const QList<MathFuncInfo> table = []
		{
			QList<MathFuncInfo> out;
			out.reserve(mCurveMathFunctions::catalog().size());
			for (const mCurveMathFunctions::FuncInfo& f : mCurveMathFunctions::catalog())
			{
				MathFuncInfo info;
				info.name = f.name;
				info.signature = f.signature;
				info.params = f.params;
				info.paramKinds = f.paramKinds;
				info.description = f.description;
				info.category = f.category;
				info.implemented = f.implemented;
				out.push_back(info);
			}
			return out;
		}();
		return table;
	}

	QStringList mCurveExpressionEvaluator::functionCategories()
	{
		//仅返回含已实现函数的分类（未实现占位项不上"函数"页展示）
		QStringList out;
		for (const MathFuncInfo& f : functionTable())
		{
			if (!f.implemented)
				continue;
			if (!out.contains(f.category))
				out.push_back(f.category);
		}
		return out;
	}

	QStringList mCurveExpressionEvaluator::extractRefs(const QString& expression)
	{
		QStringList out;
		auto it = refPattern().globalMatch(expression);
		while (it.hasNext())
		{
			const QRegularExpressionMatch m = it.next();
			const QString ref = m.captured(0).toLower();
			if (!out.contains(ref))
				out.push_back(ref);
		}
		return out;
	}

	bool mCurveExpressionEvaluator::evaluate(const QString& expression,
		const QList<CurveRefData>& refs, const QVector<double>& xSamples,
		QVector<double>& outY, QString& errMsg, int* nonFiniteCount,
		const QVector<double>& xVec)
	{
		outY.clear();
		errMsg.clear();
		if (nonFiniteCount)
			*nonFiniteCount = 0;
		if (xSamples.isEmpty())
		{
			errMsg = QStringLiteral("X 采样序列为空");
			return false;
		}

		//裸 x 实参绑定完整 X 向量（R56）：xVec 空（调用方未传）退化为
		//xSamples（最终装配路径本就是全量，行为兼容既有调用方）
		PreparedExpr p;
		if (!prepare(expression, refs, xVec.isEmpty() ? xSamples : xVec, p, errMsg))
			return false;
		return evalPointwise(p, xSamples, outY, errMsg, nonFiniteCount);
	}

	bool mCurveExpressionEvaluator::evaluateVector(const QString& expression,
		const QList<CurveRefData>& refs, QVector<double>& out, QString& errMsg)
	{
		out.clear();
		errMsg.clear();
		PreparedExpr p;
		if (!prepare(expression, refs, QVector<double>(), p, errMsg))
			return false;

		//整体即单个整向量函数（可嵌套链，外层括号不计）：直接取其自然长度的
		//结果向量
		const QString body = stripOuterParens(p.expr);
		static const QRegularExpression singleVirtual(QStringLiteral("^__vx(\\d+)$"));
		if (!body.isEmpty())
		{
			const QRegularExpressionMatch m = singleVirtual.match(body);
			if (m.hasMatch())
			{
				out = p.virtuals.at(m.captured(1).toInt()).y;
				cleanNonFinite(out, nullptr);
				return true;
			}
		}

		//仅由新域虚拟向量（频谱 bin/窗系数等，无实数横坐标）与标量复合：按其中
		//最长者取自然长度逐点求值（fold(freq(p1w1c1.y))/2 得单边频率轴）。
		//含曲线引用或裸 x（须按真实横坐标取值）则不适用；只看最终表达式里
		//留存的虚拟向量（被外层函数消费的中间向量不计，如上例的 freq 中间量）
		static const QRegularExpression bareX(QStringLiteral("\\b[xX]\\b"));
		static const QRegularExpression virtualRef(QStringLiteral("\\b__vx(\\d+)\\b"));
		int natural = 0;
		bool anyVirtual = false;
		bool indexOnly = true;
		auto vit = virtualRef.globalMatch(body);
		while (vit.hasNext())
		{
			const int idx = vit.next().captured(1).toInt();
			if (idx < 0 || idx >= p.virtuals.size())
				continue;
			anyVirtual = true;
			indexOnly = indexOnly && p.virtuals.at(idx).x.isEmpty();
			natural = qMax(natural, p.virtuals.at(idx).y.size());
		}
		if (anyVirtual && indexOnly && natural > 0 && !bareX.match(body).hasMatch()
			&& mCurveExpressionEvaluator::extractRefs(body).isEmpty())
		{
			QVector<double> index(natural);
			for (int i = 0; i < natural; ++i)
				index[i] = double(i);
			return evalPointwise(p, index, out, errMsg, nullptr);
		}

		//其余形态：在首个引用的横坐标上逐点求值（与 evaluate 的采样兜底同口径）
		if (p.refNames.isEmpty())
		{
			errMsg = QStringLiteral("X 向量表达式须含曲线向量引用（如 p1w1c1.x）"
				"或整向量函数（如 freq(p1w1c1.y)）：%1").arg(expression.trimmed());
			return false;
		}
		return evalPointwise(p, p.refMap.value(p.refNames.first())->x, out, errMsg, nullptr);
	}

	bool mCurveExpressionEvaluator::evaluateGrid(const QString& expression,
		const QVector<double>& xs, const QVector<double>& ys,
		QVector<double>& outZ, int& rows, int& cols, QString& errMsg,
		int* nonFiniteCount)
	{
		outZ.clear();
		rows = 0;
		cols = 0;
		errMsg.clear();
		if (nonFiniteCount)
			*nonFiniteCount = 0;
		if (xs.isEmpty() || ys.isEmpty())
		{
			errMsg = QStringLiteral("网格轴序列为空");
			return false;
		}
		if (expression.trimmed().isEmpty())
		{
			errMsg = QStringLiteral("表达式为空");
			return false;
		}

		//未实现函数预检（与单变量 evaluate 同口径：函数页红色标注项，命中即报错）
		const QStringList notImpl = unimplementedFuncs(expression);
		if (!notImpl.isEmpty())
		{
			errMsg = QStringLiteral("函数尚未实现（函数页红色标注项）：%1")
				.arg(notImpl.join(QStringLiteral(", ")));
			return false;
		}

		//网格场景无曲线引用（refs 恒空）：表达式含引用直接报错（与 evaluate
		//缺项报错同文案口径，不静默）
		const QStringList refNames = extractRefs(expression);
		if (!refNames.isEmpty())
		{
			errMsg = QStringLiteral("引用向量无数据：%1")
				.arg(refNames.join(QStringLiteral(", ")));
			return false;
		}

		//rows=纵轴行（Y 值个数）、cols=横轴列（X 值个数）；compile 一次、双层
		//循环内改 *xv/*yv 后逐单元 eval（外层行=y、内层列=x，单元公式
		//Z(r,c)=f(xs[c], ys[r]) 与样例矩阵口径一致）
		const int nRows = ys.size();
		const int nCols = xs.size();
		double xv = 0.0;
		double yv = 0.0;
		try
		{
			mCurveMathExpression engine;
			engine.setVariable(QStringLiteral("x"), &xv);
			engine.setVariable(QStringLiteral("y"), &yv);
			//pi/e 常量由引擎预置
			if (!engine.compile(expression, errMsg))
			{
				outZ.clear();
				return false;
			}

			outZ.resize(nRows * nCols);
			for (int r = 0; r < nRows; ++r)
			{
				yv = ys.at(r);
				for (int c = 0; c < nCols; ++c)
				{
					xv = xs.at(c);
					outZ[r * nCols + c] = engine.eval();
				}
			}

			//结果逐值清洗（R40）：±inf→NaN（数学域 NaN 保留），非有限单元数
			//带出——引擎按断口渲染 NaN 单元，3D 弹窗"部分非法建图+统计提示 /
			//全部非法报错不建图"消费该计数
			int nonFinite = 0;
			constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
			for (double& v : outZ)
			{
				if (!std::isfinite(v))
				{
					v = kNaN;
					++nonFinite;
				}
			}
			if (nonFiniteCount)
				*nonFiniteCount = nonFinite;
			rows = nRows;
			cols = nCols;
			return true;
		}
		catch (...)
		{
			errMsg = QStringLiteral("表达式求值发生未知异常");
			outZ.clear();
			rows = 0;
			cols = 0;
			return false;
		}
	}

	bool mCurveExpressionEvaluator::evaluatePointwiseXY(const QString& expression,
		const QVector<double>& xs, const QVector<double>& ys,
		QVector<double>& outZ, QString& errMsg, int* nonFiniteCount)
	{
		outZ.clear();
		errMsg.clear();
		if (nonFiniteCount)
			*nonFiniteCount = 0;
		if (xs.isEmpty() || ys.isEmpty())
		{
			errMsg = QStringLiteral("配对序列为空");
			return false;
		}
		if (expression.trimmed().isEmpty())
		{
			errMsg = QStringLiteral("表达式为空");
			return false;
		}

		//未实现函数预检（与 evaluate/evaluateGrid 同口径：函数页红色标注项，
		//命中即报错）
		const QStringList notImpl = unimplementedFuncs(expression);
		if (!notImpl.isEmpty())
		{
			errMsg = QStringLiteral("函数尚未实现（函数页红色标注项）：%1")
				.arg(notImpl.join(QStringLiteral(", ")));
			return false;
		}

		//逐点场景无曲线引用（与 evaluateGrid 同口径）：表达式含引用直接报错
		//（与 evaluate 缺项报错同文案口径，不静默）
		const QStringList refNames = extractRefs(expression);
		if (!refNames.isEmpty())
		{
			errMsg = QStringLiteral("引用向量无数据：%1")
				.arg(refNames.join(QStringLiteral(", ")));
			return false;
		}

		//compile 一次、单层循环内改 *xv/*yv 后逐点 eval（z_i=f(xs[i], ys[i])，
		//调用方保证两序列等长——弹窗装配前已按行位配对截齐）
		const int n = qMin(xs.size(), ys.size());
		double xv = 0.0;
		double yv = 0.0;
		try
		{
			mCurveMathExpression engine;
			engine.setVariable(QStringLiteral("x"), &xv);
			engine.setVariable(QStringLiteral("y"), &yv);
			//pi/e 常量由引擎预置
			if (!engine.compile(expression, errMsg))
			{
				outZ.clear();
				return false;
			}

			outZ.resize(n);
			for (int i = 0; i < n; ++i)
			{
				xv = xs.at(i);
				yv = ys.at(i);
				outZ[i] = engine.eval();
			}

			//结果逐值清洗（R40）：±inf→NaN（数学域 NaN 保留），非有限点数
			//带出——弹窗按"部分非法建图+统计提示/全部非法报错不建图"消费该计数
			int nonFinite = 0;
			constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
			for (double& v : outZ)
			{
				if (!std::isfinite(v))
				{
					v = kNaN;
					++nonFinite;
				}
			}
			if (nonFiniteCount)
				*nonFiniteCount = nonFinite;
			return true;
		}
		catch (...)
		{
			errMsg = QStringLiteral("表达式求值发生未知异常");
			outZ.clear();
			return false;
		}
	}

	bool mCurveExpressionEvaluator::validate(const QString& expression,
		const QList<CurveRefData>& refs, QString& errMsg, const QVector<double>& xVec)
	{
		double x0 = 0.0;
		for (const CurveRefData& r : refs)
			if (!r.x.isEmpty())
			{
				x0 = r.x.first();
				break;
			}
		QVector<double> out;
		return evaluate(expression, refs, QVector<double>{ x0 }, out, errMsg, nullptr, xVec);
	}
}
