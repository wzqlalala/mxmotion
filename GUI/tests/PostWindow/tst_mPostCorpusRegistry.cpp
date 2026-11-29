//-----------------------------------------------------------------------------
// tst_mPostCorpusRegistry —— 结果语料登记表单测（mIMxdbFileNewChain 登记表发放面）
//
// 背景（2026-11-26 后处理模型树显示先前模型内容的修复）：桥会话/帧表/集合存储三张
// 进程级登记表按结果名键存取，原口径"空名恒取登记表首条（键序最小者）"让没有点名
// 语境的消费方在后处理模型树重建等处读到别的模型的结果。现口径：点名直查、查无
// 不回落；空名换成当前模型绑定的结果名，解析不出才取首条。
//
// 覆盖（会话用不透明 shared_ptr<void> 替身，只比对指针身份，不还原为 PostCorpus）：
//   名字解析——点名直查（库名/文件名双键皆可）、查无不回落；空名在解析不出当前
//   模型时取键序最小者，与导入先后无关（原口径的基线，也是读错结果的根源）；帧表
//   与桥会话表同一解析口径；无 GUI 应用时 currentModelPostName 为空。
//   模型持有登记——同名多模型持有全部释放才回收；回收连带帧表与文件名键；同名
//   结果重新导入（会话对象换代）后旧持有释放不误删新会话；未登记模型的释放为空
//   操作；同模型同结果重复登记只留一行。
//
// 无 GUI 依赖（QCoreApplication），经 add_postwindow_test 注册 ctest。"空名跟随当前
// 模型"的非空分支依赖真实视口与渲染器，无头不可达，由 GUI 脚本走查覆盖。
//-----------------------------------------------------------------------------
#include <QtTest/QtTest>
#include <QCoreApplication>
#include "mIMxdbFileNewChain.h"

namespace
{
	// 进程级登记表没有"清空"口：用例经持有登记的释放路径回收自己登记的结果。
	// 每个用例一个独立的大号模型ID（不与真实模型ID冲突），用例间互不串扰
	class Sweep
	{
	public:
		Sweep() : m_modelID(s_nextID++) {}
		~Sweep()
		{
			for (const QString& name : m_names)
				MIOFile::retainPostResultForModel(name, m_modelID);
			MIOFile::releasePostResultsOfModel(m_modelID);
		}
		int modelID() const { return m_modelID; }
		void track(const QString& name) { m_names.append(name); }
	private:
		static int s_nextID;
		const int m_modelID;
		QStringList m_names;
	};
	int Sweep::s_nextID = 1900000000;

	const QString kAlphaFile = QStringLiteral("D:/a/Alpha.mxdb0");
	const QString kAlpha = QStringLiteral("Alpha");
	const QString kZetaFile = QStringLiteral("D:/z/Zeta.mxdb0");
	const QString kZeta = QStringLiteral("Zeta");

	//会话身份按地址比对（不透明指针不还原类型）
	quintptr idOf(const void* session)
	{
		return reinterpret_cast<quintptr>(session);
	}

	std::shared_ptr<int> storeResult(Sweep& sweep, const QString& file, const QString& name, int tag)
	{
		//与导入链同序：先入册会话（它会清掉这两个键下的旧帧表），再登记帧表——
		//会话与帧表同生同灭
		auto session = std::make_shared<int>(tag);
		MIOFile::storePostBridgeSession(file, name, session);
		MIOFile::MxFrameEntryInfo entry;
		entry.file = file;
		entry.caseName = name;
		entry.frameNum = 1;
		QVector<MIOFile::MxFrameEntryInfo> table{ entry };
		MIOFile::storePostFrameTable(file, name, table);
		sweep.track(name);
		return session;
	}
}

class TestPostCorpusRegistry : public QObject
{
	Q_OBJECT

private slots:
	//点名直查：库名与文件名两种键形态都取到同一会话
	void namedLookupIsExactOnBothKeys()
	{
		Sweep sweep;
		const auto alpha = storeResult(sweep, kAlphaFile, kAlpha, 1);
		const auto zeta = storeResult(sweep, kZetaFile, kZeta, 2);

		QCOMPARE(idOf(MIOFile::findPostBridgeSession(kAlpha).get()), idOf(alpha.get()));
		QCOMPARE(idOf(MIOFile::findPostBridgeSession(kAlphaFile).get()), idOf(alpha.get()));
		QCOMPARE(idOf(MIOFile::findPostBridgeSession(kZeta).get()), idOf(zeta.get()));
		QCOMPARE(idOf(MIOFile::findPostBridgeSession(kZetaFile).get()), idOf(zeta.get()));
	}

	//点名查无：空句柄/失败，不回落到登记表里的其它结果
	void unregisteredNameNeverFallsBack()
	{
		Sweep sweep;
		storeResult(sweep, kAlphaFile, kAlpha, 1);

		QVERIFY(!MIOFile::findPostBridgeSession(QStringLiteral("NoSuch")));
		QVERIFY(!MIOFile::findPostBridgeSession(QStringLiteral("D:/a/NoSuch.mxdb0")));
		QVector<MIOFile::MxFrameEntryInfo> out;
		QVERIFY(!MIOFile::findPostFrameTable(QStringLiteral("NoSuch"), out));
	}

	//空名且解析不出当前模型（无头进程恒如此）：取键序最小者，与导入先后无关。
	//两段顺序都落在 Alpha（"Alpha" 是四把键里最小的）——后导入 Zeta 时空名领到的
	//仍是先导入的 Alpha，即修复前"后导入的模型树显示先前模型内容"的机制
	void emptyNameTakesSmallestKeyRegardlessOfImportOrder()
	{
		QVERIFY(!MIOFile::findPostBridgeSession(QString()));   //用例间无残留

		{
			Sweep sweep;
			const auto alpha = storeResult(sweep, kAlphaFile, kAlpha, 1);
			storeResult(sweep, kZetaFile, kZeta, 2);
			QCOMPARE(idOf(MIOFile::findPostBridgeSession(QString()).get()), idOf(alpha.get()));
		}
		QVERIFY(!MIOFile::findPostBridgeSession(QString()));   //上一段已回收

		{
			Sweep sweep;
			storeResult(sweep, kZetaFile, kZeta, 2);
			const auto alpha = storeResult(sweep, kAlphaFile, kAlpha, 1);
			QCOMPARE(idOf(MIOFile::findPostBridgeSession(QString()).get()), idOf(alpha.get()));
		}
	}

	//帧表与桥会话表同一解析口径：点名取自己的，空名取键序首条
	void frameTableSharesNameResolution()
	{
		Sweep sweep;
		storeResult(sweep, kAlphaFile, kAlpha, 1);
		storeResult(sweep, kZetaFile, kZeta, 2);

		QVector<MIOFile::MxFrameEntryInfo> out;
		QVERIFY(MIOFile::findPostFrameTable(kZeta, out));
		QCOMPARE(out.size(), 1);
		QCOMPARE(out.first().caseName, kZeta);
		QVERIFY(MIOFile::findPostFrameTable(QString(), out));
		QCOMPARE(out.first().caseName, kAlpha);
	}

	//无 GUI 应用（QCoreApplication）：没有当前模型可言，解析结果恒为空
	void noGuiAppMeansNoCurrentModelName()
	{
		QVERIFY(MIOFile::currentModelPostName().isEmpty());
	}

	//同名结果被两个模型持有：先释放的模型不回收会话，最后一个持有者释放才回收；
	//回收连带帧表与文件名键；另一个只归它的结果在它释放时即回收
	void lastHolderReleasesErasesSessionAndFrameTable()
	{
		Sweep holderA;
		Sweep holderB;
		storeResult(holderA, kAlphaFile, kAlpha, 1);
		storeResult(holderA, kZetaFile, kZeta, 2);

		MIOFile::retainPostResultForModel(kAlpha, holderA.modelID());
		MIOFile::retainPostResultForModel(kZeta, holderA.modelID());
		MIOFile::retainPostResultForModel(kAlpha, holderB.modelID());
		QCOMPARE(MIOFile::postResultRetainingModelIDs().size(), 2);

		MIOFile::releasePostResultsOfModel(holderA.modelID());
		//Zeta 已无持有者：会话与帧表（两种键）全部回收
		QVERIFY(!MIOFile::findPostBridgeSession(kZeta));
		QVERIFY(!MIOFile::findPostBridgeSession(kZetaFile));
		QVector<MIOFile::MxFrameEntryInfo> out;
		QVERIFY(!MIOFile::findPostFrameTable(kZeta, out));
		QVERIFY(!MIOFile::findPostFrameTable(kZetaFile, out));
		//Alpha 仍归 holderB：原样保留
		QVERIFY(MIOFile::findPostBridgeSession(kAlpha));
		QVERIFY(MIOFile::findPostFrameTable(kAlphaFile, out));
		QCOMPARE(MIOFile::postResultRetainingModelIDs(), QVector<int>{ holderB.modelID() });

		MIOFile::releasePostResultsOfModel(holderB.modelID());
		QVERIFY(!MIOFile::findPostBridgeSession(kAlpha));
		QVERIFY(!MIOFile::findPostBridgeSession(kAlphaFile));
		QVERIFY(!MIOFile::findPostFrameTable(kAlpha, out));
		QVERIFY(MIOFile::postResultRetainingModelIDs().isEmpty());
		//两把 Sweep 的收尾回收已回收的结果：空操作，不得崩溃
	}

	//同名结果重新导入后会话对象换代：旧持有者释放时不得误删新会话
	void releaseSparesSessionReplacedByReimport()
	{
		Sweep sweep;
		const auto oldSession = storeResult(sweep, kAlphaFile, kAlpha, 1);
		MIOFile::retainPostResultForModel(kAlpha, sweep.modelID());

		//重新导入同一结果：登记表里换成新会话（旧会话仍被别处持有，如旧模型的渲染器）
		const auto newSession = storeResult(sweep, kAlphaFile, kAlpha, 2);
		QVERIFY(oldSession != newSession);
		QCOMPARE(idOf(MIOFile::findPostBridgeSession(kAlpha).get()), idOf(newSession.get()));

		MIOFile::releasePostResultsOfModel(sweep.modelID());
		QVERIFY(MIOFile::postResultRetainingModelIDs().isEmpty());
		QCOMPARE(idOf(MIOFile::findPostBridgeSession(kAlpha).get()), idOf(newSession.get()));
		QVector<MIOFile::MxFrameEntryInfo> out;
		QVERIFY(MIOFile::findPostFrameTable(kAlpha, out));
	}

	//释放从未登记持有的模型：登记表内容不变
	void releaseOfUnretainedModelIsNoop()
	{
		Sweep sweep;
		const auto alpha = storeResult(sweep, kAlphaFile, kAlpha, 1);

		MIOFile::releasePostResultsOfModel(sweep.modelID() + 1);
		QVERIFY(MIOFile::postResultRetainingModelIDs().isEmpty());
		QCOMPARE(idOf(MIOFile::findPostBridgeSession(kAlpha).get()), idOf(alpha.get()));
	}

	//同模型同结果重复登记（视口逐个绑定/结果更新会重复走到）只留一行；
	//空名与非法模型ID的登记为空操作
	void retainIsIdempotentPerModelAndName()
	{
		Sweep sweep;
		storeResult(sweep, kAlphaFile, kAlpha, 1);

		MIOFile::retainPostResultForModel(kAlpha, sweep.modelID());
		MIOFile::retainPostResultForModel(kAlpha, sweep.modelID());
		MIOFile::retainPostResultForModel(QString(), sweep.modelID());
		MIOFile::retainPostResultForModel(kAlpha, -1);
		QCOMPARE(MIOFile::postResultRetainingModelIDs(), QVector<int>{ sweep.modelID() });

		MIOFile::releasePostResultsOfModel(sweep.modelID());
		QVERIFY(!MIOFile::findPostBridgeSession(kAlpha));
		QVERIFY(MIOFile::postResultRetainingModelIDs().isEmpty());
	}
};

QTEST_GUILESS_MAIN(TestPostCorpusRegistry)
#include "tst_mPostCorpusRegistry.moc"
