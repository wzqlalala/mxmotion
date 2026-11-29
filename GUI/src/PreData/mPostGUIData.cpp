#include "mPostGUIData.h"

//Qt
#include <QDataStream>
#include <QIODevice>

namespace MechPreData
{
	namespace
	{
		//guiDataChunk 内部版本号：白名单字段演进（追加）时升版本，
		//读端遇到更高版本整体拒绝（回落默认级联），低版本按缺省补齐
		constexpr quint32 kGuiStateChunkVersion = 1;

		QDataStream& operator<<(QDataStream& out, const CloudPresetSnapshot& snap)
		{
			out << snap._presetName << snap._cloudCase << snap._cloudFrame << snap._cloudVarName
				<< snap._cloudCompo << snap._cloudLayerName << snap._cloudComplex
				<< snap._useCornerData << snap._smoothMethod << snap._smoothAcrossParts
				<< snap._smoothVariationEnabled << snap._smoothVariationLimit
				<< snap._rangeMode << snap._cloudMaxValue << snap._cloudMinValue
				<< qint32(snap._cloudDiscrete) << qint32(snap._cloudDiscreteNum)
				<< qint32(snap._cloudIsEquivariance)
				<< snap._cloudCoordinate << snap._currentCoordinateName << snap._renderCoordSystem
				<< snap._legendRange << snap._cloudShowMax << snap._cloudShowMin
				<< snap._cloudShowMaxLine << snap._cloudShowMinLine;
			return out;
		}

		QDataStream& operator>>(QDataStream& in, CloudPresetSnapshot& snap)
		{
			qint32 discrete = 0, discreteNum = 0, equivariance = 0;
			in >> snap._presetName >> snap._cloudCase >> snap._cloudFrame >> snap._cloudVarName
				>> snap._cloudCompo >> snap._cloudLayerName >> snap._cloudComplex
				>> snap._useCornerData >> snap._smoothMethod >> snap._smoothAcrossParts
				>> snap._smoothVariationEnabled >> snap._smoothVariationLimit
				>> snap._rangeMode >> snap._cloudMaxValue >> snap._cloudMinValue
				>> discrete >> discreteNum >> equivariance
				>> snap._cloudCoordinate >> snap._currentCoordinateName >> snap._renderCoordSystem
				>> snap._legendRange >> snap._cloudShowMax >> snap._cloudShowMin
				>> snap._cloudShowMaxLine >> snap._cloudShowMinLine;
			snap._cloudDiscrete = discrete;
			snap._cloudDiscreteNum = discreteNum;
			snap._cloudIsEquivariance = equivariance;
			return in;
		}

		QDataStream& operator<<(QDataStream& out, const SectionCutSpec& spec)
		{
			out << spec._id << spec._name << spec._normal << spec._base
				<< qint32(spec._side) << qint32(spec._styleMode) << spec._bandwidth
				<< spec._offset << qint32(spec._configuration) << spec._fill
				<< qint32(spec._colorMode) << spec._color << spec._crop
				<< spec._ghost << spec._showPlane;
			return out;
		}

		QDataStream& operator>>(QDataStream& in, SectionCutSpec& spec)
		{
			qint32 side = 0, styleMode = 0, configuration = 0, colorMode = 0;
			in >> spec._id >> spec._name >> spec._normal >> spec._base
				>> side >> styleMode >> spec._bandwidth
				>> spec._offset >> configuration >> spec._fill
				>> colorMode >> spec._color >> spec._crop
				>> spec._ghost >> spec._showPlane;
			spec._side = side;
			spec._styleMode = styleMode;
			spec._configuration = configuration;
			spec._colorMode = colorMode;
			return in;
		}
	}
	mPostGUIData::mPostGUIData()
	{
		//云图
		_cloudDiscrete = 1;
		_cloudDiscreteNum = 9;
		_cloudIsEquivariance = 0;
		_pointSize = 10;
		_rangeIndex = 0;

		//变形图
		_deformFactor = QVector3D(1, 1, 1);

		//动画
		_generateAnimate = false;
		_aniFrameInterval = 1;
		_aniFrameRate = 10;
		_aniLoopPlay = true;
		_aniEveryRange = QString("当前帧范围");
		_aniIsStart = true;
		_aniHideFailedElement = true;

		//流线图
		_hasStreamLineView = false;
		_streamLineRatio = 0.1;
		_streamLineNum = 500;
		_streamLineStyle = QString("线");
		_streamLineDirection = QString("两侧");
		_streamLineSphere = false;

		////矢量图
		//_hasVectorArrowView = false;
		//_vectorArrowMethod = QString("固定值");

		////等值线等值面图
		//_hasContourView = false;
		//_contourIsAutoGenerate = true;
		//_contourIsRealTimeGenerate = true;
	}

	mPostGUIData::~mPostGUIData()
	{

	}
	bool mPostGUIData::isClipViewExsit(const QString & name)
	{
		const int nclip = _clipViews.size();
		for (int i = 0; i < nclip; ++i)
		{
			ClipView cv = _clipViews.at(i);
			if (name == cv._clipName)
				return true;
		}
		return false;
	}

	int mPostGUIData::getClipId(const QString & name)
	{
		const int nclip = _clipViews.size();
		for (int i = 0; i < nclip; ++i)
		{
			ClipView cv = _clipViews.at(i);
			if (name == cv._clipName)
				return i;
		}
		return 0;
	}

	ClipView mPostGUIData::getClipViewStruct(const QString & name)
	{
		const int nclip = _clipViews.size();
		for (int i = 0; i < nclip; ++i)
		{
			ClipView cv = _clipViews.at(i);
			if (name == cv._clipName)
				return cv;
		}
		return ClipView{};
	}

	QByteArray mPostGUIData::serializeSessionState() const
	{
		QByteArray buffer;
		QDataStream out(&buffer, QIODevice::WriteOnly);
#if QT_VERSION >= QT_VERSION_CHECK(5, 13, 0)
		out.setVersion(QDataStream::Qt_5_13);
#else
		out.setVersion(QDataStream::Qt_5_12);
#endif
		out << kGuiStateChunkVersion;

		//——云图七元组与渲染开关（白名单顺序，读端须一致）——
		out << _cloudCase << _cloudVarName << _cloudCompo << _cloudLayerName << _cloudComplex;
		out << qint32(_cloudFrameIndex) << qint32(_cloudFrame);
		out << _cloudRenderApplied;

		//——图例与离散——
		out << qint32(_rangeIndex) << _legendRange;
		out << _cloudMaxValue << _cloudMinValue;
		out << qint32(_cloudDiscrete) << qint32(_cloudDiscreteNum) << qint32(_cloudIsEquivariance);
		out << _cloudShowMaxLine << _cloudShowMinLine;

		//——磨平——
		out << _smoothMethod << _smoothAcrossParts << _smoothVariationEnabled << _smoothVariationLimit;

		//——数据口径/坐标系——
		out << _useCornerData << _useTrackingCoord << _renderCoordSystem;

		//——显示杂项——
		out << _cloudInfoLabelVisible << _isColorTableShow << _pointSize;
		out << _filterOpen << _filterRule << _filterMin << _filterMax;
		out << qint32(_modelColorMode);

		//——光源——
		out << qint32(_lightType) << _lightPos << qint32(_lightAmbient)
			<< qint32(_lightDiffuse) << qint32(_lightMirror) << _lightIntensity;

		//——变形控制——
		out << _deformVariable << _deformScaleStrategy << _deformCoordSystem
			<< _deformUniformScale << _deformFactor
			<< _initialDisplayMode << _initialColorMode << _initialCustomColor;

		//——向量图——
		out << _vectorPlotActive << _vectorPlotVarName << _vectorPlotUseCornerData;
		out << quint32(_vectorPlotLabels.size());
		for (const auto& label : _vectorPlotLabels)
			out << label.first << label.second;
		out << _vectorPlotScale << _vectorPlotScaleByMagnitude;
		out << qint32(_vectorPlotArrowType) << qint32(_vectorPlotSymbolPos)
			<< qint32(_vectorPlotHeadForm);
		out << _vectorPlotShowText << _vectorPlotLegendRange
			<< _vectorPlotLegendMax << _vectorPlotLegendMin << _vectorPlotEquivariance;
		out << quint32(_vectorPlotNodeFilterIDs.size());
		for (int id : _vectorPlotNodeFilterIDs)
			out << qint32(id);
		out << quint32(_vectorPlotTrackNodes.size());
		for (int id : _vectorPlotTrackNodes)
			out << qint32(id);

		//——截面剖切——
		out << _sectionCutActive << quint32(_sectionCutSpecs.size());
		for (const SectionCutSpec& spec : _sectionCutSpecs)
			out << spec;

		//——云图缓存快照——
		out << quint32(_cloudPresets.size());
		for (const CloudPresetSnapshot& snap : _cloudPresets)
			out << snap;

		return buffer;
	}

	bool mPostGUIData::deserializeSessionState(const QByteArray& chunk)
	{
		QDataStream in(chunk);
#if QT_VERSION >= QT_VERSION_CHECK(5, 13, 0)
		in.setVersion(QDataStream::Qt_5_13);
#else
		in.setVersion(QDataStream::Qt_5_12);
#endif
		quint32 version = 0;
		in >> version;
		//未知版本（更高/损坏）整体拒绝：不落任何字段，恢复侧回落默认级联
		if (version != kGuiStateChunkVersion)
			return false;
		//入口备份：流中途截断/损坏时已读字段会被改写（QDataStream 出错后后续读取
		//一律落零值），失败时整体还原，保证"要么全落、要么不动"
		const mPostGUIData backup(*this);

		//读写顺序与 serializeSessionState 白名单严格一致
		in >> _cloudCase >> _cloudVarName >> _cloudCompo >> _cloudLayerName >> _cloudComplex;
		qint32 frameIndex = 0, frameNum = 0;
		in >> frameIndex >> frameNum;
		_cloudFrameIndex = frameIndex;
		_cloudFrame = frameNum;
		in >> _cloudRenderApplied;

		qint32 rangeIndex = 0, discrete = 0, discreteNum = 0, equivariance = 0;
		in >> rangeIndex >> _legendRange;
		_rangeIndex = rangeIndex;
		in >> _cloudMaxValue >> _cloudMinValue;
		in >> discrete >> discreteNum >> equivariance;
		_cloudDiscrete = discrete;
		_cloudDiscreteNum = discreteNum;
		_cloudIsEquivariance = equivariance;
		in >> _cloudShowMaxLine >> _cloudShowMinLine;

		in >> _smoothMethod >> _smoothAcrossParts >> _smoothVariationEnabled >> _smoothVariationLimit;

		in >> _useCornerData >> _useTrackingCoord >> _renderCoordSystem;

		in >> _cloudInfoLabelVisible >> _isColorTableShow >> _pointSize;
		in >> _filterOpen >> _filterRule >> _filterMin >> _filterMax;
		qint32 modelColorMode = 0;
		in >> modelColorMode;
		_modelColorMode = modelColorMode;

		qint32 lightType = 0, lightAmbient = 0, lightDiffuse = 0, lightMirror = 0;
		in >> lightType >> _lightPos >> lightAmbient >> lightDiffuse >> lightMirror >> _lightIntensity;
		_lightType = lightType;
		_lightAmbient = lightAmbient;
		_lightDiffuse = lightDiffuse;
		_lightMirror = lightMirror;

		in >> _deformVariable >> _deformScaleStrategy >> _deformCoordSystem
			>> _deformUniformScale >> _deformFactor
			>> _initialDisplayMode >> _initialColorMode >> _initialCustomColor;

		in >> _vectorPlotActive >> _vectorPlotVarName >> _vectorPlotUseCornerData;
		quint32 labelCount = 0;
		in >> labelCount;
		_vectorPlotLabels.clear();
		for (quint32 i = 0; i < labelCount && in.status() == QDataStream::Ok; ++i)
		{
			QString channel;
			QVector3D color;
			in >> channel >> color;
			_vectorPlotLabels.append({ channel, color });
		}
		in >> _vectorPlotScale >> _vectorPlotScaleByMagnitude;
		qint32 arrowType = 0, symbolPos = 0, headForm = 0;
		in >> arrowType >> symbolPos >> headForm;
		_vectorPlotArrowType = arrowType;
		_vectorPlotSymbolPos = symbolPos;
		_vectorPlotHeadForm = headForm;
		in >> _vectorPlotShowText >> _vectorPlotLegendRange
			>> _vectorPlotLegendMax >> _vectorPlotLegendMin >> _vectorPlotEquivariance;
		quint32 filterCount = 0;
		in >> filterCount;
		_vectorPlotNodeFilterIDs.clear();
		for (quint32 i = 0; i < filterCount && in.status() == QDataStream::Ok; ++i)
		{
			qint32 id = 0;
			in >> id;
			_vectorPlotNodeFilterIDs.insert(id);
		}
		quint32 trackCount = 0;
		in >> trackCount;
		_vectorPlotTrackNodes.clear();
		for (quint32 i = 0; i < trackCount && in.status() == QDataStream::Ok; ++i)
		{
			qint32 id = 0;
			in >> id;
			_vectorPlotTrackNodes.append(id);
		}

		in >> _sectionCutActive;
		quint32 specCount = 0;
		in >> specCount;
		_sectionCutSpecs.clear();
		for (quint32 i = 0; i < specCount && in.status() == QDataStream::Ok; ++i)
		{
			SectionCutSpec spec;
			in >> spec;
			_sectionCutSpecs.append(spec);
		}

		quint32 presetCount = 0;
		in >> presetCount;
		_cloudPresets.clear();
		for (quint32 i = 0; i < presetCount && in.status() == QDataStream::Ok; ++i)
		{
			CloudPresetSnapshot snap;
			in >> snap;
			_cloudPresets.append(snap);
		}

		if (in.status() != QDataStream::Ok)
		{
			*this = backup;
			return false;
		}
		return true;
	}
}