#include "mPostCorpusUiHelpers.h"   // qDbByName/qCurrentPostDb 过渡折回（X1 1c；1d 末随 db 消亡）
#include "mPostDeformation.h"
#include "mPostBridgeAttach.h"   // findPostCorpusQuery（q 回落/角点矢量读，2026-11-21）；qEffectiveUserCoordinate（T7）
#include "PostBridge/PostCorpusQuery.h"   // q valueAt/elementNodeAt（同上）
#include "PostBridge/MxValueSource.h"   // T7 用户系旋转共享件（buildUserBasisMatrices 等，算式与值层同源）
#include "mCommonFunctions.h"   // unify-addobject-arch：色表值域段经 ColorLegend 台账下发

#include <QHBoxLayout>
#include <QApplication>
#include <QColor>
#include <QDebug>
#include <QFileInfo>
#include <QThread>
#include "mPostCoordinatePanel.h"   // slot_debugApplyDirection 走查链：建系注入跨面板驱动（ui-shot）
#include <cfloat>
#include <cmath>

#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mModelData.h"

//MxFunctions
#include "mGlobalSignals.h"
#include "mOtherFunction.h"
#include "mAppConfiguration.h"
#include "mChoiceGroup.h"
#include "mComboActionRow.h"

//Post
#include "mPostDataManager.h"
#include "mPostInfoHub.h"
#include "mPost3DResult.h"
#include "mColorButton.h"
#include "mMechGlobalSignals.h"     //createUpdateCoordinateSig（P3：坐标系候选联动）
#include "mxr/view/REBUILD_PostRend.h"
#include "mxr/view/REBUILD_PostRender.h"
#include "mxr/view/REBUILD_PostOneFrameRender.h"
#include "mxr/data/IPostRenderDataProxy.h"
#include "mxr/data/IPostRenderDataProxy.h"
#include "mxr/data/IPostRenderDataProxy.h"

//PostIOFile（按变形变量读分量场）
#include "mIMxdbFile1.h"

using namespace PostData;


using namespace MxFunctions;
using namespace MechPreData;

namespace PostWindow
{
	namespace
	{
		// 变形方向基准下发（2026-11-23 变形面板坐标系接入）：guidata->
		// _deformCoordSystem → hub 记录定义（origin/axes/typeIdx，axes 布局=
		// CoordinateSystemDefinition，行主序列=局部轴全局分量）→ 渲染侧
		// 三态：全局=清除（-1）、直角=GPU 折叠矩阵、柱/球=逐节点基烤流
		//（语义/合成单源见渲染侧 mxrPrivate/data_bridge_v2/PostDeformDirection.h，
		// PSB 共享件构基）。全局系或记录不在场（已删/重启后名字失效）=清除
		// 回全局 fail-soft（云图候选联动同口径）。方向系数由同函数伴生的
		// setDeformationScale 承载，两侧独立下发、渲染侧合成；query proxy
		//（数据侧烤流/快照基准）与 postRender（会话权威态+实例扇出+墙组）
		// 双路同推（先例=setDeformationScale 双路）
		void applyDeformDirectionSystem(mxr::REBUILD_PostRender* postRender,
			mxr::IPostRendQueryDataProxy* queryProxy,
			const MechPreData::mPostGUIData* guidata)
		{
			double origin[3] = { 0.0, 0.0, 0.0 };
			double axes[9] = { 1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0 };
			int typeIdx = 0;
			// -1=清除回全局（渲染侧 PostDeformDirectionSystem::kGlobal；GUI 不
			// include mxrPrivate 头，字面量承载）
			int parameterization = -1;
			if (guidata->_deformCoordSystem != QStringLiteral("全局坐标系")
				&& mPostInfoHub::getInstance()->coordinateDefinitionByName(
					guidata->_deformCoordSystem, origin, axes, typeIdx))
			{
				// typeIdx 与渲染侧 parameterization 同序（CoordinateSystemDefinition：
				// 0=直角 1=柱 2=球）
				parameterization = typeIdx;
			}
			if (queryProxy != nullptr)
				queryProxy->setDeformationSystem(parameterization, origin, axes);
			if (postRender != nullptr)
				postRender->setDeformationSystem(parameterization, origin, axes);
		}
	}

	void applyPostDeformation(mxr::REBUILD_PostRend* postRend, MechPreData::mPostGUIData* guidata, bool updateRange)
	{
		if (postRend == nullptr || guidata == nullptr) return;

		auto postRender = postRend->getPostRender();
		if (postRender == nullptr) return;

		auto* dataProxy = postRender->frameProxy(postRender->currentFrame());   // S5 门面直接替换：getCurFrameDataProxy→frameProxy(currentFrame())（F8：换帧/重装载后重取）
		if (dataProxy == nullptr) return;

		auto query_proxy = dynamic_cast<mxr::IPostRendQueryDataProxy*>(dataProxy->getRendQueryDataProxy());
		auto model_proxy = dynamic_cast<mxr::IPostModelRenderDataProxy*>(dataProxy->getModelRenderDataProxy());

		//变形方向基准（2026-11-23 变形面板坐标系）：先于系数下发（柱/球流重烤
		//在渲染侧 applyDeformationState 门控内合成，与本序无耦合）；仅显示
		//初始构型（零系数）分支同样随行——恢复显示时方向态已在位
		applyDeformDirectionSystem(postRender.get(), query_proxy, guidata);

		//guidata 未写入前的界面默认值：仅显示当前构型 + 系数 1（对齐 2.0 默认）。
		//此处不能默认"同时显示"——云图重绘链（slot_showCloud）在模型加载/切帧时
		//即调用本函数，默认叠加会把初始构型在未选择时就显示出来
		QString shapeType = guidata->_shapeType;
		if (shapeType.isEmpty())
			shapeType = QStringLiteral("仅显示当前构型");
		QVector3D factor = guidata->_deformFactor;
		if (factor.isNull())
			factor = QVector3D(1, 1, 1);

		//初始构型显示档（渲染端按档切换无变形线形几何）：0=不显示 1=线框 2=边线 3=特征线。
		//档位以 _initialDisplayMode 为准（面板写入）；空值（旧链路仅写 _shapeType）时兜底：
		//同时显示→线框，其余→不显示
		int initialMode = 0;
		const QString& initialModeStr = guidata->_initialDisplayMode;
		if (initialModeStr == QString("线框"))
			initialMode = 1;
		else if (initialModeStr == QString("边线"))
			initialMode = 2;
		else if (initialModeStr == QString("特征线"))
			initialMode = 3;
		else if (initialModeStr == QString("半透明"))
			initialMode = 4;
		else if (initialModeStr.isEmpty() && shapeType == QString("同时显示"))
			initialMode = 1;

		//初始构型颜色：0=部件（渲染端查部件色表）1=网格（默认黑）2=自定义（用户色）
		int initialColorMode = 0;
		if (guidata->_initialColorMode == QString("网格"))
			initialColorMode = 1;
		else if (guidata->_initialColorMode == QString("自定义"))
			initialColorMode = 2;
		const QColor& initialColor = guidata->_initialCustomColor;

		if (shapeType == QString("仅显示初始构型"))
		{
			if (query_proxy != nullptr)
				query_proxy->setDeformationScale(QVector3D(0, 0, 0));
			postRender->setDeformationScale(QVector3D(0, 0, 0));
			postRender->setInitialShapeMode(0);
			//零系数下重算包围盒（对应 2.0 末尾无条件的 updateThreadAABB），供范围档"部件"取值
			if (model_proxy != nullptr)
				model_proxy->updateAABB();
		}
		else
		{
			//缩放策略三支分派（HyperView 口径，V1.1 §6"缩放策略解析"落地）：
			// 变形系数——k 直用（无单位倍率）；
			// 模型单位——k×位移（模型单位下的真实变形，HyperView "Model
			//   units"）——公式与变形系数完全一致，刻意同路非遗漏，仅语义框架
			//   不同（倍率 vs 模型单位长度）；
			// 模型比例——最大位移渲染为 k% 模型尺寸：k_eff = k × L/(100×dmax)
			// （L=当前模型 AABB 对角线，dmax=当前帧位移最大模；dmax/L 退化时
			// 保持 k——零位移本身不产生形变）。归一乘在等比例/分方向系数向量上
			// （保持方向比例）；只影响渲染值，不写回 guidata 系数（面板显示值不变）。
			if (guidata->_deformScaleStrategy == QString("模型比例"))
			{
				//位移场经新架构数据视图取（零拷贝，与流线渲染
				//REBUILD_PostStreamLineRender 同款口径；旧
				//postDB->getDisplacementDataByFrameID 路径不再用）
				double dmax = 0.0;
				if (model_proxy != nullptr)
				{
					if (IPostDataView* dataView = model_proxy->postDataView())
					{
						const std::vector<glm::vec3> dis =
							dataView->displacementsByFrame(postRender->currentFrame());   // S5：getCurrentAnimationFrame→currentFrame
						for (const auto& dvec : dis)
							dmax = qMax(dmax, double(glm::length(dvec)));
					}
				}
				mxr::AABB aabb = postRender->getCurrentModelData();   // S5 门面直接替换：getOneFrameRender→getModelRender→getModelAABB 下钻链消亡，getCurrentModelData 同源承载（绑定实例模型 AABB）
				const double modelSize = (aabb.maxEdge - aabb.minEdge).length();
				if (dmax > 0.0 && modelSize > 0.0)
					factor *= float(modelSize / (100.0 * dmax));
			}
			else if (guidata->_deformScaleStrategy == QString("模型单位"))
			{
				//模型单位（HyperView "Model units"）：k 直用即真实变形（见上
				//分派注释），无换算分支——显式空支以示三档齐备
			}
			//else：变形系数/未知值——k 直用

			if (query_proxy != nullptr)
				query_proxy->setDeformationScale(factor);
			postRender->setDeformationScale(QVector3D(factor));
			if (model_proxy != nullptr)
				model_proxy->updateAABB();

			postRender->setInitialShapeMode(initialMode);
		}
		//线档不透明（用户裁定）：a 分量渲染端不参与，仅取 rgb
		postRender->setInitialShapeColor(initialColorMode,
			QVector4D(initialColor.redF(), initialColor.greenF(), initialColor.blueF(), 0.0));

		//变形后重算图例最值（自 mPost3DResultPanel::updateDeformRangeValues 迁入）
		if (updateRange && query_proxy != nullptr)
		{
			float maxval = 0;
			float minval = 0;
			bool hasRange = false;
			if (guidata->_rangeIndex == 0)
			{
				maxval = query_proxy->getOriginalMaxData();
				minval = query_proxy->getOriginalMinData();
				hasRange = true;
			}
			else if (guidata->_rangeIndex == 1 && model_proxy != nullptr)
			{
				auto cur_min_max = model_proxy->getPartMinMax();
				minval = cur_min_max.first;
				maxval = cur_min_max.second;
				hasRange = true;
			}

		if (hasRange)
		{
			// 值域非法（倒挂或非有限）＝数据未就绪而非数值错误：结果未装载的
			// 哨兵态（max=-FLT_MAX、min=FLT_MAX）、空值读入落库的 ±DBL_MAX→±inf、
			// 半就绪部件聚合（min=FLT_MAX>max=真值）都算在内——静默跳过图例更新，
			// 不弹"最大值不能小于最小值"打扰
			const bool rangeInvalid = !(maxval >= minval)
				|| !std::isfinite(maxval) || !std::isfinite(minval);
			if (!rangeInvalid)
			{
				{   // 现状首笔窗写（原行含 S5 备注则随段注保留）
				    // 色表值域收编（C4 双效点·窗写段，与本函数伴生 setMinMaxData 成对）
				    mxr::ColorLegendParams _lg;
				    _lg.updateMask = mxr::ColorLegendParams::Mask_ValueRangeWindowOnly;
				    _lg.targetFrame = -1;
				    _lg.valueMin = minval;
				    _lg.valueMax = maxval;
				    PostCommon::ensureUpdateSceneObject(postRender.get(), _lg);
				}
				query_proxy->setCurrentMaxData(maxval);
				query_proxy->setCurrentMinData(minval);
				{
				    // 色表值域收编（C4 双效点·实例写段）：旧 setMinMaxData 原体（含窗写+刷新链）
				    mxr::ColorLegendParams _lg;
				    _lg.updateMask = mxr::ColorLegendParams::Mask_ValueRange;
				    _lg.valueMin = minval;
				    _lg.valueMax = maxval;
				    PostCommon::ensureUpdateSceneObject(postRender.get(), _lg);
				}

				guidata->_cloudMaxValue = maxval;
				guidata->_cloudMinValue = minval;
			}
		}
		}

		postRend->updatePaint();
	}

namespace
{
		//T7 用户系旋转准备段（2026-11-21 向量图"使用跟踪坐标"批）：门=自定义直角系
		//（hub trackCoordApplicable——全局/柱/球/记录不在场不旋，向量图现状口径）；
		//定义=未勾跟踪取活跃静态定义（qEffectiveUserCoordinate 静态档），勾跟踪按帧
		//取随动定义（值层 Kabsch 拟合缓存与云图登记链共享，零重复计算）。基矩阵=
		//PSB 共享件（算式单一来源）。返回 false=不旋（调用方原样返回，fail-soft）
		bool prepareUserSystemRotation(const QString& postName, int frame,
			const MechPreData::mPostGUIData* guidata, const QList<int>& trackNodeIds,
			double invA[9])
		{
			if (guidata == nullptr
				|| !mPostInfoHub::getInstance()->trackCoordApplicable(guidata->_renderCoordSystem))
				return false;
			const MIOFile::PostBridgeUserCoordinate eff = MIOFile::qEffectiveUserCoordinate(
				postName, frame, guidata->_renderCoordSystem,
				guidata->_useTrackingCoord, trackNodeIds);
			if (!eff.isValid())
				return false;   // 活跃定义缺席（未同步/名不匹配/拟合失败）：不旋
			double matA[9];   // 共享件出参占位（向量图只消费 invA）
			return postbridge::buildUserBasisMatrices(eff.origin, eff.axes, matA, invA);
		}

		//懒加载读取线程登记在云图面板的私有哈希（key=规范化结果文件路径），变形面板无法直接访问，
		//经 mPostInfoHub 拿云图面板按路径查（与云图显示链路 slot_showCloud 同口径）。
		//不能 qApp->findChildren 找 reader：reader 父链止于顶层主窗口，不在 QApplication 的
		//QObject 子树内，永远找不到（经最小程序实测验证）
		//读单分量标量场		//读单分量标量场（键为连续节点id，与位移哈希同域）：
		//懒加载原生读取经 reader 重发布后从 getComponeValues() 取；
		//新格式 mxdb 走 mIMxdbFile1 出参重载（只出参、不写数据库缓存，不污染云图显示态）；
		//旧格式 mxdb 不支持（出参键域与位移哈希可能不一致），返回 false
		bool readNodeComponentField(const QString& postName,
			const QString& varName, const QString& compoName, int frame, QHash<int, double>& outField)
	{
			// X1 件2：新格式 mIMxdbFile1 Compones 出参重载为唯一供源（旧格式分支随 201/202 断供删）
			MIOFile::mIMxdbFile1 mxdbReader;
			Compones compone;
			//层传空：变形用矢量变量（分量数≥3）通常无层，有层变量按第一层理解
			if (!mxdbReader.readCloudData(postName, frame, varName, compoName, QString(), QStringLiteral("Real"),
				QStringLiteral("Global"), QVector<double>{}, compone))
				return false;
			outField = compone.value1;
			return !outField.isEmpty();
	}

	// X1 件2：isLegacyMxdbPost 随旧格式断供与 db 退役删（调用面已在前批清零）。
}

//按变量读前三分量组装节点矢量场（键为连续节点id，与位移哈希同域）。
//变形变量切换与矢量图渲染共用；懒加载链路顺序：先恢复云图分量（刷新位移基线/
//显示态）→读三分量→再恢复云图分量（三次分量读取会覆盖结果数据）；
//结果哈希的写入由调用方在返回后执行（变形写位移哈希，矢量图写矢量哈希）
QHash<int, QVector3D> readNodeVectorField(const QString& postName,
	const QString& varName, int frame, const MechPreData::mPostGUIData* guidata,
	const QList<int>& trackNodeIds)
{
	// X1 件2：分量表源换帧表（findPostFrameEntry vars，与 db getVariableCompos 同源）
	QStringList compos;
	MIOFile::MxFrameEntryInfo entry;
	if (MIOFile::findPostFrameEntry(postName, frame, entry))
	{
		for (const auto& v : entry.vars)
			if (v.varName == varName)
			{
				compos = v.compoNames;
				break;
			}
	}
	if (compos.size() < 3)
		return {};


	compos = compos.mid(0, 3);
	QHash<int, double> comps[3];
	// native 会话（.h3d/.rst/.op2/.odb/d3plot，判据=导入分类同一件 isNativeResultFile）
	// 不试 mIMxdbFile1 直读：帧表条目 file 记的是源结果文件而非 mxdb 帧文件，直读族
	// 必败，且每败一次往输出窗口刷一对"版本错误/打开失败"（全帧读场按 2×(帧数+1) 行刷屏）
	// ——直接走下方 q 回落
	const bool directReadable = !isNativeResultFile(entry.file);
	bool directOk = directReadable;
	if (directReadable)
	{
		for (int i = 0; i < 3; ++i)
		{
			if (!readNodeComponentField(postName, varName, compos.at(i), frame, comps[i]))
			{
				directOk = false;
				break;
			}
		}
	}
	QHash<int, QVector3D> field;
	if (directOk)
		field = detail::assembleNodeVectorField(comps[0], comps[1], comps[2]);

	// native 会话回落（2026-11-21 向量图角点批顺带修）：mIMxdbFile1 直读族无
	// native 分支（.rst/.op2/.h3d 打不开），改走 q valueAt ×3——native 值源常驻
	// Dataset 可服务（位移族走 valuesFor 位移缓存派生同径）；mxdb 会话直读成功
	// 不经此路（值/精度与既有链逐位一致）
	if (field.isEmpty())
	{
		const auto q = MIOFile::findPostCorpusQuery(postName);
		if (q && q->valid())
		{
			QHash<int, double> qComps[3];
			bool qOk = true;
			for (int i = 0; i < 3; ++i)
			{
				const auto rows = q->valueAt(frame, varName.toStdString(), compos.at(i).toStdString()).rows();
				if (rows.empty())
				{
					qOk = false;
					break;
				}
				for (const auto& r : rows)
					qComps[i].insert(r.first, double(r.second));
			}
			if (qOk)
				field = detail::assembleNodeVectorField(qComps[0], qComps[1], qComps[2]);
		}
	}

	//T7 用户系旋转（2026-11-21 向量图批，见头注）：门内直角固定基 r=A'⁻¹·v
	//（旋转式=PSB 共享件，与云图值层同源）；模长着色档刚体旋转下不变，
	//分量通道档投影含义=用户系分量（CAE 惯例语义）
	double invA[9];
	if (!field.isEmpty() && prepareUserSystemRotation(postName, frame, guidata, trackNodeIds, invA))
	{
		double basis[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};   // 直角固定基=单位
		for (auto it = field.begin(); it != field.end(); ++it)
		{
			double v0 = it.value().x(), v1 = it.value().y(), v2 = it.value().z();
			postbridge::rotateDisplacementByBasis(invA, basis, v0, v1, v2);
			it.value() = QVector3D(float(v0), float(v1), float(v2));
		}
	}

	return field;
}

QVector<mxr::VectorCornerSpot> readElementNodeVectorField(const QString& postName,
	const QString& varName, int frame, const MechPreData::mPostGUIData* guidata,
	const QList<int>& trackNodeIds)
{
	// 向量图"使用角点数据"（2026-11-21）：q elementNodeAt ×3（前三分量）拼
	// 逐 (属主单元,角点节点) 箭头位——外键=真实单元号/内键=连续节点号（PSB
	// v1.6 口同域）。以首分量表为底，缺分量/缺键按 0.0（对齐云图角点缺键
	// 语义）；q 空/非 element_nodal 场/读失败=空（调用方按读取失败口径处理）
	QVector<mxr::VectorCornerSpot> spots;
	const auto q = MIOFile::findPostCorpusQuery(postName);
	if (!q || !q->valid())
		return spots;
	QStringList compos;
	MIOFile::MxFrameEntryInfo entry;
	if (MIOFile::findPostFrameEntry(postName, frame, entry))
	{
		for (const auto& v : entry.vars)
			if (v.varName == varName)
			{
				compos = v.compoNames;
				break;
			}
	}
	if (compos.size() < 3)
		return spots;
	const auto rowsX = q->elementNodeAt(frame, varName.toStdString(), compos.at(0).toStdString());
	if (rowsX.empty())
		return spots;
	const auto rowsY = q->elementNodeAt(frame, varName.toStdString(), compos.at(1).toStdString());
	const auto rowsZ = q->elementNodeAt(frame, varName.toStdString(), compos.at(2).toStdString());
	// Y/Z 按单元号建索引（外层 vector 转哈希查找）
	QHash<int, QHash<int, double>> tableY;
	QHash<int, QHash<int, double>> tableZ;
	for (const auto& row : rowsY)
		for (const auto& nv : row.second)
			tableY[row.first].insert(nv.first, nv.second);
	for (const auto& row : rowsZ)
		for (const auto& nv : row.second)
			tableZ[row.first].insert(nv.first, nv.second);
	spots.reserve(static_cast<int>(rowsX.size() * 4));
	for (const auto& row : rowsX)
	{
		const QHash<int, double> innerY = tableY.value(row.first);
		const QHash<int, double> innerZ = tableZ.value(row.first);
		for (const auto& nv : row.second)
		{
			mxr::VectorCornerSpot spot;
			spot.elementRid = row.first;
			spot.nodeCid = nv.first;
			spot.direction = QVector3D(nv.second, innerY.value(nv.first, 0.0), innerZ.value(nv.first, 0.0));
			spots.append(spot);
		}
	}
	//T7 用户系旋转（方向矢量同 readNodeVectorField 口径，见头注）
	double invA[9];
	if (!spots.isEmpty()
		&& prepareUserSystemRotation(postName, frame, guidata, trackNodeIds, invA))
	{
		double basis[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
		for (auto& spot : spots)
		{
			double v0 = spot.direction.x(), v1 = spot.direction.y(), v2 = spot.direction.z();
			postbridge::rotateDisplacementByBasis(invA, basis, v0, v1, v2);
			spot.direction = QVector3D(float(v0), float(v1), float(v2));
		}
	}
	return spots;
}

	bool applyDeformVariableField(mxr::REBUILD_PostRend* postRend, MechPreData::mPostGUIData* guidata)
	{
		if (postRend == nullptr || guidata == nullptr) return false;
		auto postRender = postRend->getPostRender();
		if (postRender == nullptr) return false;
		if (postRender->frameProxy(postRender->currentFrame()) == nullptr) return false;   // S5 门面直接替换：getCurFrameDataProxy→frameProxy(currentFrame())（F8）

		QString postName = postRend->getPostDataName();
		// X1 件2（mPostDataBase 退役）：db 折回 qDbByName 自 1d-D 笔2 起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
		return false;
	}

	namespace detail
	{
		//前三分量是否为空间矢量分量。分量名是求解器写入 mxdb 的自由命名
		//（char[32]，格式文档不分量名），实测过两套命名系：
		//①显式 v04 实测（吸能盒压溃语料 2026-11-25 二进制解析变量头）：
		//  Displacement=U1/U2/U3、Velocity=V1/V2/V3、Acceleration=A1/A2/A3；
		//②PostCorpus.cpp 位移装载注实测（v05+ 语料）：位移分量=R0/R1/R2
		// （6 标量布局 [R0 R1 R2 V0 V1 V2] 的实部系，虚部 V0/V1/V2 同注）。
		//另收 OP2 的 T1/T2/T3 与 mxdb 的 X/Y/Z。读值路 readNodeVectorField
		//本就按前三分量位序取值不挑名字——此处只决定变量是否入列表。
		bool isSpatialVectorCompos(const QStringList& compos)
		{
			static const QStringList kSpatialComposTriples = {
				QStringLiteral("X,Y,Z"),       // mxdb 通用
				QStringLiteral("T1,T2,T3"),    // OP2
				QStringLiteral("U1,U2,U3"),    // 显式 v04 实测：位移族 1 基位序系
				QStringLiteral("V1,V2,V3"),
				QStringLiteral("A1,A2,A3"),
				QStringLiteral("R0,R1,R2"),    // PostCorpus 位移装载注实测：0 基 R/V/A 系
				QStringLiteral("V0,V1,V2"),
				QStringLiteral("A0,A1,A2"),
			};
			if (compos.size() < 3)
				return false;
			return kSpatialComposTriples.contains(compos.mid(0, 3).join(QLatin1Char(',')));
		}

		QStringList filterDeformVariables(const QStringList& varNames,
			const QHash<QString, QStringList>& composByName, const QHash<QString, int>& varTypeByName,
			const QHash<QString, int>& isMagByName)
		{
			QStringList outs;
			for (const QString& name : varNames)
			{
				if (!composByName.contains(name) || !varTypeByName.contains(name))
					continue;
				if (varTypeByName.value(name) != 0)
					continue;
				const QStringList compos = composByName.value(name);
				//矢量双通道判定：命名白名单 || 文件 isMag 声明（求解器显式矢量
				//标注，与分量命名解耦）；分量数≥3 是读值硬约束
				//（readNodeVectorField 按前三分量拼矢量）
				if (compos.size() >= 3
					&& (isMagByName.value(name) != 0 || isSpatialVectorCompos(compos)))
					outs.append(name);
			}
			return outs;
		}

		bool isDefaultDeformVariable(const MechPreData::mPostGUIData* guidata)
		{
			if (guidata == nullptr) return true;
			if (guidata->_deformVariable.isEmpty() || guidata->_deformVarNames.isEmpty())
				return true;
			return guidata->_deformVariable == guidata->_deformVarNames.first();
		}

		QHash<int, QVector3D> assembleNodeVectorField(const QHash<int, double>& compoX,
			const QHash<int, double>& compoY, const QHash<int, double>& compoZ)
		{
			QHash<int, QVector3D> field;
			QList<int> ids = compoX.keys();
			ids += compoY.keys();
			ids += compoZ.keys();
			for (int id : ids)
			{
				if (field.contains(id))
					continue;
				field.insert(id, QVector3D(compoX.value(id), compoY.value(id), compoZ.value(id)));
			}
			return field;
		}
	}

	mPostDeformationPanel::mPostDeformationPanel(QWidget* parent) : mPanelBase(parent)
	{
		_mainLayout = new QVBoxLayout(this);
		_mainLayout->setContentsMargins(2, 0, 2, 0);

		/********************变形控制********************/
		FoldSection* deformFold = new FoldSection("变形控制", this);

		_comboDeformVariable = new QComboBox();
		deformFold->addRow("变形变量", _comboDeformVariable);

		_comboScaleStrategy = new QComboBox();
		_comboScaleStrategy->addItems({ "变形系数", "模型比例", "模型单位" });	//后两档渲染端暂未对接（TODO）
		deformFold->addRow("缩放策略", _comboScaleStrategy);

		//系数定义——公共控件 mChoiceGroup（共框圆点单选，原型 mirror-planes）
		_scaleModeChoice = new MxFunctions::mChoiceGroup({ "等比例", "分方向" }, this);
		_scaleModeChoice->setObjectName("deformScaleModeChoice");	//ui-shot 状态驱动：setCurrentIndex(1)=分方向
		deformFold->addRow("系数定义", _scaleModeChoice);

		//变形系数（等比例态）：整行输入；分方向态替换为 X/Y/Z 方向系数三行
		//（原型 vote-scale-rows 行级布局，非一行三输入框）
		_editUniformScale = new QLineEdit();
		_editUniformScale->setText(MxFunctions::mNumberToString(1, 'f', 6));
		_editUniformScale->setValidator(new QDoubleValidator(this));
		deformFold->addRow("变形系数", _editUniformScale);

		_editScaleX = new QLineEdit(); _editScaleX->setText("1");
		_editScaleX->setValidator(new QDoubleValidator(this));
		deformFold->addRow("X方向系数", _editScaleX);
		_editScaleY = new QLineEdit(); _editScaleY->setText("1");
		_editScaleY->setValidator(new QDoubleValidator(this));
		deformFold->addRow("Y方向系数", _editScaleY);
		_editScaleZ = new QLineEdit(); _editScaleZ->setText("1");
		_editScaleZ->setValidator(new QDoubleValidator(this));
		deformFold->addRow("Z方向系数", _editScaleZ);

		//坐标系——公共控件 mComboActionRow（下拉伸展＋H×H"＋"动作钮，原型
		//coordinate-composite）。2026-11-23 起坐标系已接入渲染（分方向系数沿所选
		//系三轴施加，HyperView "Component+System" 口径；直角=GPU 折叠矩阵、柱/球=
		//逐节点基烤流）；"＋"接云图同款全局信号（树侧槽路由 hub createCoordinate，
		//记录增删经既有 createUpdateCoordinateSig 联动刷新本面板候选）
		_coordRow = new MxFunctions::mComboActionRow(this);
		_comboCoordSystem = _coordRow->combo();
		_comboCoordSystem->addItem("全局坐标系");
		_comboCoordSystem->setToolTip(QStringLiteral(
			"分方向系数沿所选坐标系三轴施加：位移分解到该系分量，各乘对应方向系数后回全局显示；系数 0 = 剔除该方向变形分量（等比例模式与坐标系无关）"));
		_btnCoordQuickCreate = _coordRow->actionButton();
		_btnCoordQuickCreate->setObjectName("deformCoordAdd");	//ui-shot 点分驱动用（＋钮走查）
		_btnCoordQuickCreate->setToolTip(QStringLiteral("快速新建坐标系"));
		_btnCoordQuickCreate->setEnabled(true);
		deformFold->addRow("坐标系", _coordRow);


		//P3：坐标系记录增删改名/类型切换经全局信号联动刷新候选（保持当前选中，
		//候选消失回全局；选中持久化由既有 slot_saveDeformOptions 写 _deformCoordSystem）
		connect(MechCommon::mMechGlobalSignals::getInstance(),
			&MechCommon::mMechGlobalSignals::createUpdateCoordinateSig,
			this, [this](bool, int) { mPostInfoHub::fillCoordSystemCombo(_comboCoordSystem); });

		deformFold->refreshLayout();
		m_foldWidgets.append(deformFold);
		_mainLayout->addWidget(deformFold);

		/********************初始构型显示********************/
		FoldSection* initialFold = new FoldSection("初始构型显示", this);

		_comboInitialDisplay = new QComboBox();
		//V1.3 原型 4 项 + "半透明"（2.0 同款幽灵面叠加，HyperView 拉顶点族）；
		//线框/边线/特征线/半透明经 setInitialShapeMode 切换无变形线形/面几何
		//（面线+线/边界边/特征边/无变形透明面）
		_comboInitialDisplay->addItems({ "不显示", "线框", "边线", "特征线", "半透明" });
		initialFold->addRow("初始构型", _comboInitialDisplay);

		_comboInitialColorMode = new QComboBox();
		_comboInitialColorMode->setObjectName("deformInitialColorMode");	//ui-shot 状态驱动：setCurrentIndex(2)=自定义
		_comboInitialColorMode->addItems({ "部件", "网格", "自定义" });	//颜色来源渲染端暂未对接（TODO）
		_btnInitialColor = new mColorButton(QColor("#1890ff"), this);
		_btnInitialColor->setFixedSize(MxFunctions::UiMetrics::controlHeight(), MxFunctions::UiMetrics::controlHeight());
		_btnInitialColor->setCursor(Qt::PointingHandCursor);
		_btnInitialColor->setToolTip("自定义初始构型颜色");
		_btnInitialColor->hide();
		QWidget* colorRow = new QWidget();
		QHBoxLayout* colorLayout = new QHBoxLayout(colorRow);
		colorLayout->setContentsMargins(0, 0, 0, 0);
		colorLayout->setSpacing(6);
		colorLayout->addWidget(_comboInitialColorMode);
		colorLayout->addWidget(_btnInitialColor);
		initialFold->addRow("颜色", colorRow);

		initialFold->refreshLayout();
		m_foldWidgets.append(initialFold);
		_mainLayout->addWidget(initialFold);
		_mainLayout->addStretch();

		//connect
		connect(_comboDeformVariable, SIGNAL(currentIndexChanged(const QString&)), this, SLOT(slot_chooseDeformVariable(const QString&)));
		connect(_editUniformScale, &QLineEdit::returnPressed, this, &mPostDeformationPanel::slot_applyDeformation);
		connect(_editScaleX, &QLineEdit::returnPressed, this, &mPostDeformationPanel::slot_applyDeformation);
		connect(_editScaleY, &QLineEdit::returnPressed, this, &mPostDeformationPanel::slot_applyDeformation);
		connect(_editScaleZ, &QLineEdit::returnPressed, this, &mPostDeformationPanel::slot_applyDeformation);
		connect(_scaleModeChoice, &MxFunctions::mChoiceGroup::currentIndexChanged, this, &mPostDeformationPanel::slot_chooseScaleMode);
		connect(_comboScaleStrategy, SIGNAL(currentIndexChanged(const QString&)), this, SLOT(slot_saveDeformOptions()));
		connect(_comboCoordSystem, SIGNAL(currentIndexChanged(const QString&)), this, SLOT(slot_saveDeformOptions()));
		//快速新建坐标系：云图/向量图同款全局信号（树侧槽校验云图视口后路由
		//hub createCoordinate；建成的记录经上方 createUpdateCoordinateSig 联动
		//刷新进本面板候选）
		connect(_btnCoordQuickCreate, &QPushButton::clicked, this, []() {
			MechCommon::mMechGlobalSignals::getInstance()->clickPostCoordinateCreateSig(0);   //0=直角
			});
		connect(_comboInitialDisplay, SIGNAL(currentIndexChanged(const QString&)), this, SLOT(slot_chooseInitialDisplay(const QString&)));
		connect(_comboInitialColorMode, SIGNAL(currentIndexChanged(const QString&)), this, SLOT(slot_chooseInitialColorMode(const QString&)));
		connect(_btnInitialColor, &QToolButton::clicked, this, &mPostDeformationPanel::slot_pickInitialColor);

		//初始行显隐（等比例：变形系数行；分方向：X/Y/Z 方向系数三行）
		updateScaleModePages();

		//（原 this->setMinimumWidth(300) 已删，2026-11-27 变形控制窄栏裁切排查：
		//与"Info dock 最小宽 280"现行设计矛盾——面板最小宽钉 300 后 dock 拖到
		//280~300 区间整幅右缘被裁；实测本面板内容最小宽 232，280 下完整放得下，
		//下限回归内容最小宽）
	}

	void mPostDeformationPanel::newDeformationPanel(int caseid)
	{
		Q_UNUSED(caseid);

		//变形控制作用于当前激活云图视口
		mxr::REBUILD_PostRend* postRend = getCVM->getPostRenderWidget();
		if (postRend == nullptr) return;

		_curViewName = postRend->getViewportName();
		loadDeformationSettings();
	}

	void mPostDeformationPanel::setCurViewName(const QString& viewName)
	{
		_curViewName = viewName;
		loadDeformationSettings();
	}

	bool mPostDeformationPanel::currentContext(mxr::REBUILD_PostRend** postRendOut, MechPreData::mPostGUIData** guidataOut)
	{
		*postRendOut = nullptr;
		*guidataOut = nullptr;

		mxr::REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
		if (postRend == nullptr) return false;
		if (postRend->getViewportName() != _curViewName)
			return false;

		auto postRender = postRend->getPostRender();
		if (postRender == nullptr) return false;

		if (postRender->frameProxy(postRender->currentFrame()) == nullptr) return false;   // S5 门面直接替换：getCurFrameDataProxy→frameProxy(currentFrame())（F8）

		MechPreData::mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
		if (guidata == nullptr) return false;

		*postRendOut = postRend;
		*guidataOut = guidata;
		return true;
	}

	void mPostDeformationPanel::syncToGUIData()
	{
		mxr::REBUILD_PostRend* postRend = nullptr;
		MechPreData::mPostGUIData* guidata = nullptr;
		if (!currentContext(&postRend, &guidata))
			return;

		guidata->_deformVariable = _comboDeformVariable->currentText();
		guidata->_deformScaleStrategy = _comboScaleStrategy->currentText();
		guidata->_deformCoordSystem = _comboCoordSystem->currentText();
		guidata->_initialDisplayMode = _comboInitialDisplay->currentText();
		guidata->_initialColorMode = _comboInitialColorMode->currentText();

		//显示构型映射（对齐 2.0 三态）：不显示→仅当前构型；线框/边线/特征线→
		//同时显示（叠加初始构型，具体线形由 setInitialShapeMode 按档切换）；
		//仅显示初始构型→变形系数置 0 只看未变形构型
		if (guidata->_initialDisplayMode == QString("不显示"))
			guidata->_shapeType = QString("仅显示当前构型");
		else if (guidata->_initialDisplayMode == QString("仅显示初始构型"))
			guidata->_shapeType = QString("仅显示初始构型");
		else
			guidata->_shapeType = QString("同时显示");

		QVector3D factor = guidata->_deformFactor;
		if (factor.isNull())
			factor = QVector3D(1, 1, 1);
		//系数定义：0=等比例 1=分方向（mChoiceGroup；deformType 沿用 guidata 字符串协议）
		QString deformtype = _scaleModeChoice->currentIndex() == 1 ? QString("不一致") : QString("一致");
		guidata->_deformType = deformtype;

		bool hasInvalid = false;
		//无效输入恢复"上次有效值"（设计稿验收：不覆盖上次有效状态；guidata 现值即上次有效值）
		auto validateValue = [&](QLineEdit* edit, double lastValid) -> double {
			bool ok = false;
			double val = edit->text().trimmed().toDouble(&ok);
			if (!ok)
			{
				edit->setText(MxFunctions::mNumberToString(lastValid, 'f', 6));
				hasInvalid = true;
				return lastValid;
			}
			return val;
		};

		if (deformtype == QString("一致"))
		{
			//等比例与分方向各自保留数值：单值存 _deformUniformScale，XYZ 存 _deformFactor
			double val = validateValue(_editUniformScale, guidata->_deformUniformScale);
			guidata->_deformUniformScale = val;
			factor = QVector3D(val, val, val);
		}
		else
		{
			factor.setX(validateValue(_editScaleX, factor.x()));
			factor.setY(validateValue(_editScaleY, factor.y()));
			factor.setZ(validateValue(_editScaleZ, factor.z()));
		}

		if (hasInvalid)
		{
			if (MAppConfiguration::mAppConfiguration::getInstance()->_language == 0)
			{
				mGlobalSignals::getInstance()->outputMessageSig(2, QString("变形系数输入无效，已恢复上次有效值。"), true);
			}
			else if (MAppConfiguration::mAppConfiguration::getInstance()->_language == 1)
			{
				mGlobalSignals::getInstance()->outputMessageSig(2, QString("Invalid deformation coefficient, restored the last valid value."), true);
			}
		}

		guidata->_deformFactor = factor;
	}

	void mPostDeformationPanel::slot_chooseDeformVariable(const QString& text)
	{
		Q_UNUSED(text);

		mxr::REBUILD_PostRend* postRend = nullptr;
		MechPreData::mPostGUIData* guidata = nullptr;
		if (!currentContext(&postRend, &guidata))
			return;

		QString postName = postRend->getPostDataName();
		// X1 件2（mPostDataBase 退役）：db 折回 qDbByName 自 1d-D 笔2 起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
		return;
	}

	void mPostDeformationPanel::slot_applyDeformation()
	{
		mxr::REBUILD_PostRend* postRend = nullptr;
		MechPreData::mPostGUIData* guidata = nullptr;
		if (!currentContext(&postRend, &guidata))
			return;

		syncToGUIData();
		applyPostDeformation(postRend, guidata);
	}

	void mPostDeformationPanel::slot_chooseScaleMode()
	{
		updateScaleModePages();
		//切换即时保存模式与当前输入（不触发渲染；另一模式的数值保留待切回恢复）
		syncToGUIData();
	}

	void mPostDeformationPanel::slot_saveDeformOptions()
	{
		//缩放策略/坐标系切换：保存选项并即时应用（2026-11-23 坐标系渲染端
		//接入起摘"仅保存"帽——直角 uniform/柱球流重烤随应用生效；缩放策略
		//同款即点即生效；向量图下拉切换同口径）
		syncToGUIData();

		mxr::REBUILD_PostRend* postRend = nullptr;
		MechPreData::mPostGUIData* guidata = nullptr;
		if (!currentContext(&postRend, &guidata))
			return;
		applyPostDeformation(postRend, guidata);
	}

	void mPostDeformationPanel::slot_chooseInitialDisplay(const QString& text)
	{
		Q_UNUSED(text);

		mxr::REBUILD_PostRend* postRend = nullptr;
		MechPreData::mPostGUIData* guidata = nullptr;
		if (!currentContext(&postRend, &guidata))
			return;

		syncToGUIData();
		applyPostDeformation(postRend, guidata);
	}

	void mPostDeformationPanel::slot_chooseInitialColorMode(const QString& text)
	{
		Q_UNUSED(text);

		updateInitialColorVisibility();

		mxr::REBUILD_PostRend* postRend = nullptr;
		MechPreData::mPostGUIData* guidata = nullptr;
		if (!currentContext(&postRend, &guidata))
			return;

		guidata->_initialColorMode = _comboInitialColorMode->currentText();
		//颜色来源切换即时生效（不重算图例最值）
		applyPostDeformation(postRend, guidata, false);
	}

	void mPostDeformationPanel::slot_debugWalkCase(int mode)
	{
		//走查用例表（语义见头注；invokeSlotOnTarget 至多 2 int 故收单参）
		int coordType = -1;   // -1=不建系（全局）
		int rotated = 0;
		double sx = 1000.0, sy = 0.0, sz = 1000.0;
		switch (mode)
		{
		case 0:  coordType = -1; break;                          // 全局 (1000,0,1000)
		case 1:  coordType = 0; rotated = 1; sx = 0.0; sy = 1000.0; break; // 旋转系 (0,1000,1000)
		case 2:  coordType = 0; break;                           // 直角恒等 (1000,0,1000)
		case 3:  coordType = -1; sx = 0.0; sy = 1000.0; break;   // 全局 (0,1000,1000) 阴性对照
		case 4:  coordType = 1; sy = 1.0; break;                 // 柱 (1000,1,1)
		case 5:  coordType = 2; sy = 1.0; break;                 // 球 (1000,1,1)
		default:
			qWarning().noquote() << QString::fromUtf8(
				"UI_SHOT_WARN 未知走查用例: %1").arg(mode);
			return;
		}

		//跨面板兄弟件定位（宿主容器下互为兄弟）：按元对象全 widgets 扫描
		//=D-19 弹窗槽兜底同款。className 带命名空间前缀（PostWindow::Xxx），
		//以后缀匹配（类名无重名风险）
		auto findPanel = [](const char* className) -> QWidget* {
			for (QWidget* w : QApplication::allWidgets())
				if (w != nullptr
					&& QString::fromLatin1(w->metaObject()->className())
						   .endsWith(QLatin1String(className)))
					return w;
			return nullptr;
		};

		//1) 建坐标系记录（hub 单点入口：记录登记+面板预设+树分支重建+候选联动）
		if (coordType >= 0)
			mPostInfoHub::getInstance()->createCoordinate(coordType);

		//2) 云图面板出图（slot_applyRendering=应用渲染正主入口：置
		//   _cloudRenderApplied 后整幅重绘）。先于系数应用——出图链会注册视口/
		//   建帧实例（ui-shot 实测：钩子期 CVM 视口注册尚未发生，先应用后画图
		//   会因 currentContext 失败静默断链），画图即带建图期默认系数
		{
			QWidget* cp = findPanel("mPost3DResultPanel");
			if (cp != nullptr)
				QMetaObject::invokeMethod(cp, "slot_applyRendering");
			else
				qWarning().noquote() << QString::fromUtf8(
					"UI_SHOT_WARN 云图面板未找到（出图跳过）");
			//出图链是异步的（singleShot 延迟整幅重绘+视口注册——实测 applyPost
			//日志晚于钩子同期）：轮询等上下文就绪再走应用（上限 5s）
			{
				mxr::REBUILD_PostRend* pr = nullptr;
				MechPreData::mPostGUIData* gd = nullptr;
				for (int i = 0; i < 25; ++i)
				{
					QCoreApplication::processEvents();
					QThread::msleep(200);
					if (mxr::REBUILD_PostRend* active = getCVM->getPostRenderWidget())
						_curViewName = active->getViewportName();
					if (currentContext(&pr, &gd))
						break;
				}
			}
		}

		//3) 切分方向档+写三系数行（视口就绪后 sync 才有归属）
		if (_scaleModeChoice->currentIndex() != 1)
			_scaleModeChoice->setCurrentIndex(1);   //分方向档（连带行显隐）
		_editScaleX->setText(QString::number(sx));
		_editScaleY->setText(QString::number(sy));
		_editScaleZ->setText(QString::number(sz));
		syncToGUIData();

		//4) 坐标系注入有效三点（建系态）：旋转三点仅直角态有意义
		if (coordType >= 0)
		{
			if (QWidget* cp = findPanel("mPostCoordinatePanel"))
			{
				if (coordType == 0 && rotated != 0)
					QMetaObject::invokeMethod(cp, "slot_debugInjectRotatedPoints");
				else
					QMetaObject::invokeMethod(cp, "slot_debugInjectPoints");
			}
			else
			{
				qWarning().noquote() << QString::fromUtf8(
					"UI_SHOT_WARN 坐标系面板未找到（建系注入跳过）");
			}
		}

		//5) 选系走真实应用链：建系态=坐标系_1（全局后首个候选），否则=全局。
		//先按创建期同款口径刷新视图名（ui-shot 实测：面板持有的 _curViewName
		//在 CVM 按名反查可能 miss（getPostRenderByViewName 返 null→currentContext
		//失败→应用链静默断），活动视口直取对齐）
		if (mxr::REBUILD_PostRend* active = getCVM->getPostRenderWidget())
			_curViewName = active->getViewportName();
		const int targetIndex = (coordType >= 0)
			? qBound(1, _comboCoordSystem->count() - 1, 1)
			: 0;
		if (_comboCoordSystem->currentIndex() != targetIndex)
			_comboCoordSystem->setCurrentIndex(targetIndex);   //连带保存+应用
		slot_applyDeformation();
	}

	void mPostDeformationPanel::slot_pickInitialColor()
	{
		mxr::REBUILD_PostRend* postRend = nullptr;
		MechPreData::mPostGUIData* guidata = nullptr;
		if (!currentContext(&postRend, &guidata))
			return;

		//QColorDialog 模态取色：确定后一次性应用（原弹窗拖动实时预览随统一取消）
		const QColor color = QColorDialog::getColor(guidata->_initialCustomColor, this, QString("选择颜色"));
		if (!color.isValid())
			return;
		applyInitialColor(color);
	}

	void mPostDeformationPanel::applyInitialColor(const QColor& color)
	{
		mxr::REBUILD_PostRend* postRend = nullptr;
		MechPreData::mPostGUIData* guidata = nullptr;
		if (!currentContext(&postRend, &guidata))
			return;

		guidata->_initialCustomColor = color;
		_btnInitialColor->setColor(color);
		//自定义色即时生效（不重算图例最值）
		applyPostDeformation(postRend, guidata, false);
	}

	void mPostDeformationPanel::loadDeformationSettings()
	{
		mxr::REBUILD_PostRend* postRend = getCVM->getPostRenderByViewName(_curViewName);
		if (postRend == nullptr) return;

		MechPreData::mPostGUIData* guidata = getCVM->getGUIDataByPostRender(postRend);
		if (guidata == nullptr) return;

		_comboDeformVariable->blockSignals(true);
		_comboScaleStrategy->blockSignals(true);
		_comboCoordSystem->blockSignals(true);
		_comboInitialDisplay->blockSignals(true);
		_comboInitialColorMode->blockSignals(true);

		//变形变量选项：当前帧节点矢量变量（分量数≥3）；guidata 未同步（面板先于云图打开）时按数据库现查兜底
		QStringList deformVars = guidata->_deformVarNames;
		if (deformVars.isEmpty())
		{
			QString postName = postRend->getPostDataName();
			// X1 件 2：变量元信息源换帧表（与 db getVariable*/getVariableCompos 同源）
			MIOFile::MxFrameEntryInfo entry;
			if (MIOFile::findPostFrameEntry(postName, guidata->_cloudFrame, entry))
			{
				QStringList frameVars;
				QHash<QString, QStringList> composMap;
				QHash<QString, int> varTypes;
				QHash<QString, int> varMags;
				for (const auto& v : entry.vars)
				{
					frameVars << v.varName;
					composMap.insert(v.varName, v.compoNames);
					varTypes.insert(v.varName, v.varType);
					varMags.insert(v.varName, v.isMag ? 1 : 0);
				}
				deformVars = detail::filterDeformVariables(frameVars, composMap, varTypes, varMags);
			}
		}
		_comboDeformVariable->clear();
		_comboDeformVariable->addItems(deformVars);
		if (!guidata->_deformVariable.isEmpty() && deformVars.contains(guidata->_deformVariable))
			_comboDeformVariable->setCurrentText(guidata->_deformVariable);
		else if (!deformVars.isEmpty())
		{
			//默认=列表首项（结果文件的位移变量）；无效旧选项回退首候选（原型口径）
			guidata->_deformVariable = deformVars.first();
			_comboDeformVariable->setCurrentIndex(0);
		}
		else
		{
			//无可变形变量：回退文件位移（isDefaultDeformVariable 口径），不保留占位选项
			guidata->_deformVariable.clear();
		}
		_lastDeformVariable = _comboDeformVariable->currentText();

		if (!guidata->_deformScaleStrategy.isEmpty())
			_comboScaleStrategy->setCurrentText(guidata->_deformScaleStrategy);

		//坐标系：候选=全局+用户坐标系记录（P3：hub 单一源），选中恢复 _deformCoordSystem 持久值
		mPostInfoHub::fillCoordSystemCombo(_comboCoordSystem, guidata->_deformCoordSystem);

		//系数定义回填（setCurrentIndex 同值不发信号，blockSignals 双保险防
		//中途 currentIndexChanged 触发 slot_chooseScaleMode 写编辑缓冲）
		const bool uniform = (guidata->_deformType != QString("不一致"));
		_scaleModeChoice->blockSignals(true);
		_scaleModeChoice->setCurrentIndex(uniform ? 0 : 1);
		_scaleModeChoice->blockSignals(false);

		QVector3D factor = guidata->_deformFactor;
		if (factor.isNull())
			factor = QVector3D(1, 1, 1);
		//等比例与分方向分别回填各自保存值（单值 _deformUniformScale，XYZ _deformFactor）
		_editUniformScale->setText(MxFunctions::mNumberToString(guidata->_deformUniformScale, 'f', 6));
		_editScaleX->setText(MxFunctions::mNumberToString(factor.x(), 'f', 6));
		_editScaleY->setText(MxFunctions::mNumberToString(factor.y(), 'f', 6));
		_editScaleZ->setText(MxFunctions::mNumberToString(factor.z(), 'f', 6));

		if (!guidata->_initialDisplayMode.isEmpty())
			_comboInitialDisplay->setCurrentText(guidata->_initialDisplayMode);
		if (!guidata->_initialColorMode.isEmpty())
			_comboInitialColorMode->setCurrentText(guidata->_initialColorMode);
		_btnInitialColor->setColor(guidata->_initialCustomColor);

		_comboDeformVariable->blockSignals(false);
		_comboScaleStrategy->blockSignals(false);
		_comboCoordSystem->blockSignals(false);
		_comboInitialDisplay->blockSignals(false);
		_comboInitialColorMode->blockSignals(false);

		updateScaleModePages();
		updateInitialColorVisibility();
	}

	void mPostDeformationPanel::updateScaleModePages()
	{
		const bool uniform = _scaleModeChoice->currentIndex() == 0;
		//行级显隐（setRowVisible 整行摘除/插回并同步折叠高度帽—— setVisible
		//不收行距且高度帽不刷新，见 FoldSection::setRowVisible 注释）；
		//非当前模式字段禁用并隐藏（原型口径：切换只改可见性与启用，不清空另一模式数值）
		FoldSection* deformFold = nullptr;
		for (auto fold : m_foldWidgets)
		{
			if (fold && fold->getTitle() == QString("变形控制"))
			{
				deformFold = fold;
				break;
			}
		}
		if (deformFold == nullptr)
			return;

		deformFold->setRowVisible(_editUniformScale, uniform);
		deformFold->setRowVisible(_editScaleX, !uniform);
		deformFold->setRowVisible(_editScaleY, !uniform);
		deformFold->setRowVisible(_editScaleZ, !uniform);
		_editUniformScale->setDisabled(!uniform);
		_editScaleX->setDisabled(uniform);
		_editScaleY->setDisabled(uniform);
		_editScaleZ->setDisabled(uniform);
	}

	void mPostDeformationPanel::updateInitialColorVisibility()
	{
		_btnInitialColor->setVisible(_comboInitialColorMode->currentText() == QString("自定义"));
	}
}
