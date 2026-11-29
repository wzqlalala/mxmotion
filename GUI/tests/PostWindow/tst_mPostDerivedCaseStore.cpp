#include <QtTest/QtTest>

#include "DerivedCase/mPostDerivedCaseStore.h"

using PostWindow::DerivedCaseDefinition;
using PostWindow::DerivedCaseKind;
using PostWindow::DerivedSourceRow;
using PostWindow::mPostDerivedCaseStore;

/*
* mPostDerivedCaseStore 无头回归（批次A0 新增；纯数据类无 QObject/UI 依赖）：
* 覆盖 定义CRUD与id发号 / 名称空间（查重递增、跨kind共用） / 引用校验
* （环/两层上限/引用缺失/草稿模拟/标量禁引用） / 派生来源行枚举（四种类型的
* 行数、行号、帧文本、状态） / 派生行号拼装与解析往返 / 序列化往返
* （id计数器抬升） / 删除引用拦截 / 模型桶回收 / 变更通知。
*/
class tst_mPostDerivedCaseStore : public QObject
{
	Q_OBJECT

private slots:
	void init() { mPostDerivedCaseStore::instance().clearAll_forTest(); }

	//——定义 CRUD 与 id 发号——
	void crudAndIdIssuing();
	//——名称空间：默认命名查重递增 / 跨 kind 共用一名域——
	void nameSpace();
	//——引用校验：环 / 两层上限 / 引用缺失 / 草稿模拟 / 标量禁引用——
	void referenceChecks();
	//——派生来源行枚举：四种类型的行数、行号、帧文本、状态——
	void derivedSourceItems();
	//——派生行号拼装与解析往返——
	void derivedRowIdRoundTrip();
	//——序列化往返 + 恢复后发号不撞——
	void serializeRoundTrip();
	//——删除引用拦截 / 模型桶回收 / 变更通知——
	void removeGuardsAndNotify();

private:
	static DerivedSourceRow nativeRow(const QString& name, const QString& frame,
		const QString& scale = QStringLiteral("1"));
	static DerivedCaseDefinition makeDef(DerivedCaseKind kind, const QString& name);
};

DerivedSourceRow tst_mPostDerivedCaseStore::nativeRow(const QString& name, const QString& frame,
	const QString& scale)
{
	DerivedSourceRow row;
	row.id = name + QLatin1Char('|') + frame;
	row.name = name;
	row.frame = frame;
	row.scale = scale;
	return row;
}

DerivedCaseDefinition tst_mPostDerivedCaseStore::makeDef(DerivedCaseKind kind, const QString& name)
{
	DerivedCaseDefinition def;
	def.kind = kind;
	def.name = name;
	return def;
}

void tst_mPostDerivedCaseStore::crudAndIdIssuing()
{
	mPostDerivedCaseStore& store = mPostDerivedCaseStore::instance();

	const int id1 = store.appendDefinition(7, makeDef(DerivedCaseKind::Steps, QStringLiteral("步序列-1")));
	QVERIFY(id1 > 0);
	const int id2 = store.appendDefinition(7, makeDef(DerivedCaseKind::Envelope, QStringLiteral("包络-1")));
	QVERIFY(id2 > id1);   //id 进程内单调

	//名称空/重名拒绝（不插入）
	QVERIFY(store.appendDefinition(7, makeDef(DerivedCaseKind::Steps, QString())) < 0);
	QVERIFY(store.appendDefinition(7, makeDef(DerivedCaseKind::Steps, QStringLiteral("包络-1"))) < 0);   //跨 kind 重名也拒绝

	//kind 过滤与整体枚举
	QCOMPARE(store.definitions(7).size(), 2);
	QCOMPARE(store.definitions(7, DerivedCaseKind::Steps).size(), 1);
	QCOMPARE(store.definitions(7, DerivedCaseKind::Envelope).size(), 1);
	QCOMPARE(store.definitions(8).size(), 0);   //桶隔离

	//读取
	DerivedCaseDefinition fetched;
	QVERIFY(store.definition(7, id2, &fetched));
	QCOMPARE(fetched.kind, DerivedCaseKind::Envelope);
	QCOMPARE(fetched.envelopeType, 1);   //默认 Max
	QVERIFY(!store.definition(7, 999));

	//更新：改名 + 行回填 + configured
	fetched.name = QStringLiteral("包络-改名");
	fetched.envelopeType = 3;   //Range
	fetched.rows << nativeRow(QStringLiteral("CaseA"), QStringLiteral("0: t=1"));
	fetched.configured = true;
	QVERIFY(store.updateDefinition(7, fetched));
	DerivedCaseDefinition updated;
	QVERIFY(store.definition(7, id2, &updated));
	QCOMPARE(updated.name, QStringLiteral("包络-改名"));
	QCOMPARE(updated.envelopeType, 3);
	QCOMPARE(updated.rows.size(), 1);
	QVERIFY(updated.configured);

	//更新到重名拒绝（保持原值）
	DerivedCaseDefinition dup = updated;
	dup.name = QStringLiteral("步序列-1");   //与 id1 重名
	QVERIFY(!store.updateDefinition(7, dup));
	DerivedCaseDefinition untouched;
	QVERIFY(store.definition(7, id2, &untouched));
	QCOMPARE(untouched.name, QStringLiteral("包络-改名"));
}

void tst_mPostDerivedCaseStore::nameSpace()
{
	mPostDerivedCaseStore& store = mPostDerivedCaseStore::instance();
	store.appendDefinition(1, makeDef(DerivedCaseKind::Steps, QStringLiteral("步序列-1")));

	//查重递增：已有 -1，下一个默认名应为 -2
	QCOMPARE(store.uniqueName(1, QStringLiteral("步序列")), QStringLiteral("步序列-2"));
	//跨 kind 已占用同样避开
	store.appendDefinition(1, makeDef(DerivedCaseKind::Envelope, QStringLiteral("步序列-2")));
	QCOMPARE(store.uniqueName(1, QStringLiteral("步序列")), QStringLiteral("步序列-3"));
	//不同桶互不影响
	QCOMPARE(store.uniqueName(2, QStringLiteral("步序列")), QStringLiteral("步序列-1"));

	QVERIFY(store.nameExists(1, QStringLiteral("步序列-1")));
	QVERIFY(!store.nameExists(1, QStringLiteral("步序列-1"), 1));   //exceptId 自身
}

void tst_mPostDerivedCaseStore::referenceChecks()
{
	mPostDerivedCaseStore& store = mPostDerivedCaseStore::instance();
	typedef mPostDerivedCaseStore::ReferenceError RefErr;

	//A：纯原生（depth=1）
	DerivedCaseDefinition defA = makeDef(DerivedCaseKind::Steps, QStringLiteral("A"));
	defA.rows << nativeRow(QStringLiteral("CaseA"), QStringLiteral("f1"));
	const int idA = store.appendDefinition(2, defA);

	//B：引用 A（depth=2，合法）
	DerivedCaseDefinition defB = makeDef(DerivedCaseKind::Steps, QStringLiteral("B"));
	DerivedSourceRow refA;
	refA.isDerived = true;
	refA.derivedId = idA;
	refA.id = QStringLiteral("derived:%1|0").arg(idA);
	defB.rows << refA;
	const int idB = store.appendDefinition(2, defB);

	//C：引用 B（depth=3 → 超两层）
	DerivedCaseDefinition defC = makeDef(DerivedCaseKind::Steps, QStringLiteral("C"));
	DerivedSourceRow refB;
	refB.isDerived = true;
	refB.derivedId = idB;
	defC.rows << refB;
	const int idC = store.appendDefinition(2, defC);

	QList<DerivedCaseDefinition> defs = store.definitions(2);

	//草稿模拟：编辑 C 草稿引用 B → 超两层
	QCOMPARE(mPostDerivedCaseStore::checkReferences(defs, idC, { idB }), RefErr::DepthExceeded);
	//草稿模拟：编辑 B 草稿引用 A——C 仍引用 B（1+2=3 层），整体图校验按原型语义拒绝
	QCOMPARE(mPostDerivedCaseStore::checkReferences(defs, idB, { idA }), RefErr::DepthExceeded);
	//草稿模拟：自引用 → 环
	QCOMPARE(mPostDerivedCaseStore::checkReferences(defs, idA, { idA }), RefErr::Cycle);
	//草稿模拟：引用不存在的定义 → 引用缺失
	QCOMPARE(mPostDerivedCaseStore::checkReferences(defs, idA, { 999 }), RefErr::MissingTarget);
	//candidate 模拟：A 再勾选 C——A→C→B→A 成环（DFS 先于深度命中环）
	QCOMPARE(mPostDerivedCaseStore::checkReferences(defs, idA, {}, idC), RefErr::Cycle);
	//存量集整体校验（editingId=-1）：C→B→A 链存在 → 超两层
	QCOMPARE(mPostDerivedCaseStore::checkReferences(defs, -1, {}), RefErr::DepthExceeded);
	//存量集去掉 C 后合法
	for (int i = 0; i < defs.size(); ++i)
	{
		if (defs.at(i).name == QStringLiteral("C")) { defs.removeAt(i); break; }
	}
	QCOMPARE(mPostDerivedCaseStore::checkReferences(defs, -1, {}), RefErr::None);
	//去掉 C 后：编辑 B 草稿引用 A 合法（无超层链）
	QCOMPARE(mPostDerivedCaseStore::checkReferences(defs, idB, { idA }), RefErr::None);

	//两定义互相引用成环（存量）
	DerivedCaseDefinition defX = makeDef(DerivedCaseKind::Steps, QStringLiteral("X"));
	DerivedCaseDefinition defY = makeDef(DerivedCaseKind::Steps, QStringLiteral("Y"));
	const int idX = store.appendDefinition(3, defX);
	const int idY = store.appendDefinition(3, defY);
	DerivedSourceRow xRefY;  xRefY.isDerived = true;  xRefY.derivedId = idY;
	DerivedSourceRow yRefX;  yRefX.isDerived = true;  yRefX.derivedId = idX;
	defX = store.definitions(3).at(0);  defX.rows << xRefY;
	defY = store.definitions(3).at(1);  defY.rows << yRefX;
	QList<DerivedCaseDefinition> cycleDefs = { defX, defY };
	QCOMPARE(mPostDerivedCaseStore::checkReferences(cycleDefs, -1, {}), RefErr::Cycle);

	//标量运算不允许被引用：存量引用、草稿引用、候选引用三个入口都拒绝
	DerivedCaseDefinition defS = makeDef(DerivedCaseKind::Scalar, QStringLiteral("S"));
	defS.rows << nativeRow(QStringLiteral("CaseA"), QStringLiteral("f1"));
	defS.configured = true;
	const int idS = store.appendDefinition(12, defS);
	const int idT = store.appendDefinition(12, makeDef(DerivedCaseKind::Steps, QStringLiteral("T")));
	DerivedSourceRow refS;
	refS.isDerived = true;
	refS.derivedId = idS;
	DerivedCaseDefinition defU = makeDef(DerivedCaseKind::Envelope, QStringLiteral("U"));
	defU.rows << refS;   //存量集里带标量引用（旧会话或手工载荷）
	store.appendDefinition(12, defU);
	QList<DerivedCaseDefinition> scalarDefs = store.definitions(12);
	QCOMPARE(mPostDerivedCaseStore::checkReferences(scalarDefs, -1, {}), RefErr::ScalarNotReferenceable);
	QCOMPARE(mPostDerivedCaseStore::checkReferences(scalarDefs, idT, { idS }), RefErr::ScalarNotReferenceable);
	QCOMPARE(mPostDerivedCaseStore::checkReferences(scalarDefs, idT, {}, idS), RefErr::ScalarNotReferenceable);
	//编辑中定义不在集合里时，候选目标同样要判
	QCOMPARE(mPostDerivedCaseStore::checkReferences(scalarDefs, -1, {}, idS), RefErr::ScalarNotReferenceable);
}

void tst_mPostDerivedCaseStore::derivedSourceItems()
{
	mPostDerivedCaseStore& store = mPostDerivedCaseStore::instance();
	typedef mPostDerivedCaseStore::DerivedSourceItem Item;
	typedef Item::State State;

	//A：步序列两行
	DerivedCaseDefinition defA = makeDef(DerivedCaseKind::Steps, QStringLiteral("A"));
	defA.rows << nativeRow(QStringLiteral("CaseA"), QStringLiteral("f1"), QStringLiteral("2"));
	defA.rows << nativeRow(QStringLiteral("CaseB"), QStringLiteral("f3"));
	defA.configured = true;
	const int idA = store.appendDefinition(20, defA);
	//B：线性叠加
	DerivedCaseDefinition defB = makeDef(DerivedCaseKind::Superposition, QStringLiteral("B"));
	DerivedSourceRow b1 = nativeRow(QStringLiteral("CaseA"), QStringLiteral("1"));
	b1.id = QStringLiteral("7");
	b1.frameId = 7;
	defB.rows << b1;
	defB.configured = true;
	const int idB = store.appendDefinition(20, defB);
	//C：包络
	DerivedCaseDefinition defC = makeDef(DerivedCaseKind::Envelope, QStringLiteral("C"));
	defC.rows << nativeRow(QStringLiteral("CaseA"), QStringLiteral("f2"));
	defC.configured = true;
	const int idC = store.appendDefinition(20, defC);
	//D：未配置步序列；E：未配置包络
	const int idD = store.appendDefinition(20, makeDef(DerivedCaseKind::Steps, QStringLiteral("D")));
	const int idE = store.appendDefinition(20, makeDef(DerivedCaseKind::Envelope, QStringLiteral("E")));
	//S：标量运算
	DerivedCaseDefinition defS = makeDef(DerivedCaseKind::Scalar, QStringLiteral("S"));
	defS.rows << nativeRow(QStringLiteral("CaseA"), QStringLiteral("f1"));
	defS.configured = true;
	const int idS = store.appendDefinition(20, defS);

	const QList<DerivedCaseDefinition> defs = store.definitions(20);
	QCOMPARE(defs.size(), 6);

	//无编辑中定义：按定义序成行，步序列每步一行
	const QList<Item> items = mPostDerivedCaseStore::derivedSourceItems(defs, -1, false);
	QCOMPARE(items.size(), 7);
	QCOMPARE(items.at(0).defId, idA);
	QCOMPARE(items.at(0).name, QStringLiteral("A"));
	QCOMPARE(items.at(0).rowId, mPostDerivedCaseStore::makeDerivedRowId(idA, QStringLiteral("CaseA|f1")));
	QCOMPARE(items.at(0).frame, QString::fromUtf8("第 1 步"));
	QCOMPARE(items.at(0).state, State::Normal);
	QCOMPARE(items.at(1).defId, idA);
	QCOMPARE(items.at(1).rowId, mPostDerivedCaseStore::makeDerivedRowId(idA, QStringLiteral("CaseB|f3")));
	QCOMPARE(items.at(1).frame, QString::fromUtf8("第 2 步"));
	QCOMPARE(items.at(2).defId, idB);
	QCOMPARE(items.at(2).rowId, mPostDerivedCaseStore::makeDerivedRowId(idB, QStringLiteral("0")));
	QCOMPARE(items.at(2).frame, QString::fromUtf8("0：线性叠加"));
	QCOMPARE(items.at(2).state, State::Normal);
	QCOMPARE(items.at(3).defId, idC);
	QCOMPARE(items.at(3).frame, QString::fromUtf8("0：包络"));
	QCOMPARE(items.at(3).state, State::Normal);
	QCOMPARE(items.at(4).defId, idD);
	QCOMPARE(items.at(4).rowId, mPostDerivedCaseStore::makeDerivedRowId(idD, QStringLiteral("0")));
	QCOMPARE(items.at(4).frame, QString::fromUtf8("—"));
	QCOMPARE(items.at(4).state, State::Unconfigured);
	QCOMPARE(items.at(5).defId, idE);
	QCOMPARE(items.at(5).frame, QString::fromUtf8("0：包络"));
	QCOMPARE(items.at(5).state, State::Unconfigured);
	QCOMPARE(items.at(6).defId, idS);
	QCOMPARE(items.at(6).rowId, mPostDerivedCaseStore::makeDerivedRowId(idS, QStringLiteral("0")));
	QCOMPARE(items.at(6).frame, QString::fromUtf8("0：标量运算"));
	QCOMPARE(items.at(6).state, State::NotReferenceable);

	//英文帧文本
	const QList<Item> itemsEn = mPostDerivedCaseStore::derivedSourceItems(defs, -1, true);
	QCOMPARE(itemsEn.size(), 7);
	QCOMPARE(itemsEn.at(0).frame, QStringLiteral("Step 1"));
	QCOMPARE(itemsEn.at(2).frame, QStringLiteral("0：Superposition"));
	QCOMPARE(itemsEn.at(3).frame, QStringLiteral("0：Envelope"));
	QCOMPARE(itemsEn.at(4).frame, QString::fromUtf8("—"));
	QCOMPARE(itemsEn.at(6).frame, QStringLiteral("0：Scalar"));

	//编辑中的已配置定义：自身收成一行"当前"，其余行不变
	const QList<Item> editA = mPostDerivedCaseStore::derivedSourceItems(defs, idA, false);
	QCOMPARE(editA.size(), 6);
	QCOMPARE(editA.at(0).defId, idA);
	QCOMPARE(editA.at(0).rowId, mPostDerivedCaseStore::makeDerivedRowId(idA, QStringLiteral("current")));
	QCOMPARE(editA.at(0).frame, QString::fromUtf8("—"));
	QCOMPARE(editA.at(0).state, State::Current);
	QCOMPARE(editA.at(1).defId, idB);
	QCOMPARE(editA.at(5).state, State::NotReferenceable);

	//编辑中的未配置定义同理
	const QList<Item> editD = mPostDerivedCaseStore::derivedSourceItems(defs, idD, false);
	QCOMPARE(editD.size(), 7);
	QCOMPARE(editD.at(4).defId, idD);
	QCOMPARE(editD.at(4).state, State::Current);

	//编辑中的标量定义：同样显示为"当前"
	const QList<Item> editS = mPostDerivedCaseStore::derivedSourceItems(defs, idS, false);
	QCOMPARE(editS.at(6).state, State::Current);

	QVERIFY(mPostDerivedCaseStore::derivedSourceItems({}, -1, false).isEmpty());
}

void tst_mPostDerivedCaseStore::derivedRowIdRoundTrip()
{
	//子行 id 含 '|'（原生行 "工况|帧"、嵌套的派生行）原样往返
	const QString nested = QStringLiteral("CaseA|f3");
	const QString rowId = mPostDerivedCaseStore::makeDerivedRowId(42, nested);
	QCOMPARE(rowId, QStringLiteral("derived:42|CaseA|f3"));
	int defId = 0;
	QString refRowId;
	QVERIFY(mPostDerivedCaseStore::parseDerivedRowId(rowId, &defId, &refRowId));
	QCOMPARE(defId, 42);
	QCOMPARE(refRowId, nested);

	const QString inner = mPostDerivedCaseStore::makeDerivedRowId(7, QStringLiteral("derived:5|CaseB|f0"));
	QVERIFY(mPostDerivedCaseStore::parseDerivedRowId(inner, &defId, &refRowId));
	QCOMPARE(defId, 7);
	QCOMPARE(refRowId, QStringLiteral("derived:5|CaseB|f0"));

	QVERIFY(mPostDerivedCaseStore::parseDerivedRowId(QStringLiteral("derived:7|0"), &defId, &refRowId));
	QCOMPARE(defId, 7);
	QCOMPARE(refRowId, QStringLiteral("0"));
	QVERIFY(mPostDerivedCaseStore::parseDerivedRowId(QStringLiteral("derived:7|current"), &defId, &refRowId));
	QCOMPARE(refRowId, QStringLiteral("current"));

	//原生行号、残缺行号、非法 id 都拒绝，且不改动出参
	defId = 99;
	refRowId = QStringLiteral("keep");
	QVERIFY(!mPostDerivedCaseStore::parseDerivedRowId(QStringLiteral("CaseA|f1"), &defId, &refRowId));
	QVERIFY(!mPostDerivedCaseStore::parseDerivedRowId(QStringLiteral("derived:abc|0"), &defId, &refRowId));
	QVERIFY(!mPostDerivedCaseStore::parseDerivedRowId(QStringLiteral("derived:0|0"), &defId, &refRowId));
	QVERIFY(!mPostDerivedCaseStore::parseDerivedRowId(QStringLiteral("derived:5"), &defId, &refRowId));
	QVERIFY(!mPostDerivedCaseStore::parseDerivedRowId(QStringLiteral("derived:5|"), &defId, &refRowId));
	QVERIFY(!mPostDerivedCaseStore::parseDerivedRowId(QStringLiteral("derived:"), &defId, &refRowId));
	QVERIFY(!mPostDerivedCaseStore::parseDerivedRowId(QString(), &defId, &refRowId));
	QCOMPARE(defId, 99);
	QCOMPARE(refRowId, QStringLiteral("keep"));
}

void tst_mPostDerivedCaseStore::serializeRoundTrip()
{
	mPostDerivedCaseStore& store = mPostDerivedCaseStore::instance();

	//三 kind 各一条（含行/包络类型/派生引用）
	DerivedCaseDefinition steps = makeDef(DerivedCaseKind::Steps, QStringLiteral("步序列-1"));
	steps.rows << nativeRow(QStringLiteral("CaseA"), QStringLiteral("f1"), QStringLiteral("1.5"));
	steps.configured = true;
	const int idSteps = store.appendDefinition(5, steps);

	DerivedCaseDefinition envelope = makeDef(DerivedCaseKind::Envelope, QStringLiteral("包络-1"));
	envelope.envelopeType = 2;
	DerivedSourceRow refSteps;
	refSteps.isDerived = true;
	refSteps.derivedId = idSteps;
	envelope.rows << refSteps;
	envelope.configured = true;
	store.appendDefinition(5, envelope);

	const QByteArray blob = store.serialize(5);
	QVERIFY(!blob.isEmpty());

	//恢复到新桶（模拟重开会话：新模型实例）
	QCOMPARE(store.deserialize(6, blob), 2);
	QList<DerivedCaseDefinition> restored = store.definitions(6);
	QCOMPARE(restored.size(), 2);
	QCOMPARE(restored.at(0).name, QStringLiteral("步序列-1"));
	QCOMPARE(restored.at(0).kind, DerivedCaseKind::Steps);
	QCOMPARE(restored.at(0).rows.at(0).scale, QStringLiteral("1.5"));
	QCOMPARE(restored.at(1).kind, DerivedCaseKind::Envelope);
	QCOMPARE(restored.at(1).envelopeType, 2);
	QCOMPARE(restored.at(1).rows.at(0).derivedId, idSteps);   //引用 id 保序

	//恢复后 id 计数器抬升：新发号不与已恢复 id 相撞
	const int fresh = store.appendDefinition(6, makeDef(DerivedCaseKind::Superposition, QStringLiteral("线性叠加-1")));
	QVERIFY(fresh > idSteps);
	QCOMPARE(store.definitions(6).size(), 3);

	//坏载荷拒绝
	QByteArray garbage("not-a-derived-blob");
	QCOMPARE(store.deserialize(9, garbage), -1);
	QCOMPARE(store.definitions(9).size(), 0);
}

void tst_mPostDerivedCaseStore::removeGuardsAndNotify()
{
	mPostDerivedCaseStore& store = mPostDerivedCaseStore::instance();

	DerivedCaseDefinition defA = makeDef(DerivedCaseKind::Steps, QStringLiteral("A"));
	defA.rows << nativeRow(QStringLiteral("CaseA"), QStringLiteral("f1"));
	const int idA = store.appendDefinition(10, defA);

	DerivedCaseDefinition defB = makeDef(DerivedCaseKind::Steps, QStringLiteral("B"));
	DerivedSourceRow refA;
	refA.isDerived = true;
	refA.derivedId = idA;
	defB.rows << refA;
	const int idB = store.appendDefinition(10, defB);

	//变更通知：append 已触发 2 次（clearAll 清空后累计）
	int notified = 0;
	int lastKey = -1;
	store.addChangeListener([&notified, &lastKey](int key) { ++notified; lastKey = key; });

	//被引用删除拦截
	QList<int> referrers;
	QCOMPARE(store.removeDefinition(10, idA, &referrers), mPostDerivedCaseStore::RemoveResult::Referenced);
	QCOMPARE(referrers, QList<int>() << idB);
	QCOMPARE(store.definitions(10).size(), 2);   //未删
	QCOMPARE(notified, 0);   //拦截路径不发通知

	//先删引用方再删被引用：成功且各发一次通知
	QCOMPARE(store.removeDefinition(10, idB), mPostDerivedCaseStore::RemoveResult::Removed);
	QCOMPARE(notified, 1);
	QCOMPARE(store.removeDefinition(10, idA), mPostDerivedCaseStore::RemoveResult::Removed);
	QCOMPARE(notified, 2);
	QCOMPARE(lastKey, 10);
	QCOMPARE(store.definitions(10).size(), 0);

	//不存在
	QCOMPARE(store.removeDefinition(10, idA), mPostDerivedCaseStore::RemoveResult::NotFound);

	//模型桶回收
	store.appendDefinition(11, makeDef(DerivedCaseKind::Steps, QStringLiteral("X")));
	store.removeModel(11);
	QCOMPARE(store.definitions(11).size(), 0);
}

QTEST_MAIN(tst_mPostDerivedCaseStore)
#include "tst_mPostDerivedCaseStore.moc"
