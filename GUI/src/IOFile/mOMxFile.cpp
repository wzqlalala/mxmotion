#include "mOMxFile.h"

//QT
#include <QCoreApplication>
#include <QFileInfo>
#include <QTextStream>
#include <QString>

//MxFunction
#include "mGlobalSignals.h"
#include "mElementFunction.h"
#include "mVariableFunction.h"
#include "mWidgetOperation.h"
#include "mAppConfiguration.h"
#include "mModelStruct.h"

//BasicData
#include "mModelData.h"
#include "mMeshData.h"
#include "mDataElement.h"
#include "mElementBase.h"
#include "mMapRelationManager.h"
#include "mMaterialBase.h"
#include "mMaterialManager.h"
#include "mSetBase.h"
#include "mSetManager.h"
#include "mNode.h"
#include "mElementSet.h"
#include "mElementSurface.h"
#include "mGeoSet.h"
#include "mMixSet.h"
#include "mSolidHomo.h"
#include "mShearPlate.h"
#include "mPropertyManager.h"
#include "mMapRelationManager.h"
#include "mContactBase.h"
#include "mContactManager.h"

//PreData
#include "mViewportModelManager.h"
#include "mViewportModel.h"

using namespace MxFunctions;
using namespace MechPreData;
using namespace std;
using namespace ElementData;
using namespace MaterialData;
using namespace SetData;
using namespace PropertyData;
using namespace ContactData;
namespace MechIOFile
{
	mOMxFile::mOMxFile()
	{
		_modelData = nullptr;
		_meshData = nullptr;
	}

	mOMxFile::mOMxFile(QString jobName) :_jobName(jobName)
	{
		_modelData = nullptr;
		_meshData = nullptr;
	}

	mOMxFile::mOMxFile(const QString& fname, const QString& jobname) : _outputFileName(fname), _jobName(jobname)
	{
		_modelData = nullptr;
		_meshData = nullptr;
	}


	mOMxFile::~mOMxFile()
	{
	}

	bool mOMxFile::writeMxFile()
	{
		_file.setFileName(_outputFileName);
		if (!_file.open(QIODevice::Truncate | QIODevice::WriteOnly))//以写的方式打开文件
		{
			mGlobalSignals::getInstance()->outputMessageSig(2, "文件打开失败");
			return false;
		}

		_out.setDevice(&_file);
		_out.setCodec("UTF-8");

		_modelData = getCVM->getModelData();
		_meshData = _modelData->getMeshData();

		_out << "*implicit_analysis\r\n";

		if (!writeNodeData())
		{
			_file.close();
			return false;
		}
		if (!writeElementData())
		{
			_file.close();
			return false;
		}

		_out << "*end*" << "\r\n";
		_file.close();
		//成功写文件
		return true;
	}

	
	bool mOMxFile::writeNodeData()
	{
		mGlobalSignals::getInstance()->outputMessageSig(0, QString("节点写文件开始"),true,true);
		_out << "*node" << "\r\n";

		map<int, int> nodeId;
		for (auto it = _meshData->_nodedata.nodeidmap.begin(); it != _meshData->_nodedata.nodeidmap.end(); ++it)
		{
			nodeId[it.key()] = it.value();
		}
		writeNodeData(nodeId);
	

		mGlobalSignals::getInstance()->outputMessageSig(0, QString("节点写文件完成"), true, true);
		return true;

	}

	void mOMxFile::writeNodeData(std::map<int, int> NodeId)
	{
		double* xyz = _meshData->_nodedata.xyz;
		for (auto it = NodeId.begin(); it != NodeId.end(); ++it)
		{
			int nodeKey = it->first;
			int nodeID = it->second;
			double x = xyz[3 * nodeID];
			double y = xyz[3 * nodeID + 1];
			double z = xyz[3 * nodeID + 2];
			_out << QString("%1").arg(nodeKey, 8) << ", " << QString("%1").arg(x, 15, 'f', 8) << ", " << QString("%1").arg(y, 15, 'f', 8) << ", " << QString("%1").arg(z, 15, 'f', 8) << "\r\n";
		}
	}

	bool mOMxFile::writeElementData()
	{
		mGlobalSignals::getInstance()->outputMessageSig(0, "单元写文件开始...", true, true);
		QStringList partNames;
		partNames = _meshData->getAllPartNames();
		if (partNames.size() == 0)
		{
			return true;
		}

		//获取单元数据
		mDataElement* elements = _modelData->getElementData();
		mMapRelationManager& mapManager = _modelData->getMapRelationManager();

		for (QString partName : partNames)
		{
			if (!MAppConfiguration::mAppConfiguration::getInstance()->threadFlag)
			{
				_file.close();
				return false;
			}
			int partID = _meshData->getPartIdByPartName(partName);
			int propertyID = mapManager.getMapRelation<int>({ Physical_Part,partID }, Physical_Property);
			QString propertyName = _modelData->getNameByPhyID(Physical_Property, propertyID);
			QHash<ElementType, vector<int>> group;//单元类型-----单元ID列表
			//三维
			vector<int> meshIDs = _meshData->getMeshID(partName);
			for (int meshID : meshIDs)
			{
				mElementBase* elementBase = elements->getElementDataByMeshID(meshID);
				if (elementBase == nullptr || elementBase->elementType == MxFunctions::NoneElement)
				{
					continue;
				}
				group[elementBase->elementType].push_back(meshID);
			}
			QHashIterator<ElementType, vector<int>> iter3(group);
			while (iter3.hasNext())
			{
				iter3.next();
				_out << QString("*element, type = %1, part = \"%2\"").arg(mElementFunction::getElementString(iter3.key())).arg(partName);
				if (propertyName.isEmpty())
				{
					_out << QString("\r\n");
				}
				else
				{
					_out << QString(", section = \"%1\"\r\n").arg(propertyName);
				}

				vector<int> eleIDs = iter3.value();
				for (int eleID : eleIDs)
				{
					vector<int> indexs = _meshData->getNodeIndexByID(eleID);
					_out << QString("%1, ").arg(eleID, 10);
					for (int i = 0; i < indexs.size(); ++i)
					{
						if (i == indexs.size() - 1)
						{
							_out << QString("%1\r\n").arg(indexs.at(i), 10);
						}

						else
						{
							_out << QString("%1, ").arg(indexs.at(i), 10);
						}
					}
				}
			}

			//二维
			group.clear();
			vector<int>geoFaceIDs = _meshData->getSurfaceMeshID(partName);
			for (int meshID : geoFaceIDs)
			{
				mElementBase* elementBase = elements->getElementDataByMeshID(meshID);
				if (elementBase == nullptr || elementBase->elementType == MxFunctions::NoneElement)
				{
					continue;
				}
				group[elementBase->elementType].push_back(meshID);
			}
			QHashIterator<ElementType, vector<int>> iter2(group);
			while (iter2.hasNext())
			{
				iter2.next();
				{
					_out << QString("*element, type = %1, part = \"%2\"").arg(mElementFunction::getElementString(iter2.key())).arg(partName);
					if (propertyName.isEmpty())
					{
						_out << QString("\r\n");
					}
					else
					{
						_out << QString(", section = \"%1\"\r\n").arg(propertyName);
					}

					vector<int> eleIDs = iter2.value();
					for (int eleID : eleIDs)
					{
						vector<int> indexs = _meshData->getNodeIndexByID(eleID);
						_out << QString("%1, ").arg(eleID, 10);
						for (int i = 0; i < indexs.size(); ++i)
						{
							if (i == indexs.size() - 1)
							{
								_out << QString("%1\r\n").arg(indexs.at(i), 10);
							}

							else
							{
								_out << QString("%1, ").arg(indexs.at(i), 10);
							}
						}
					}
				}
			}

			//一维
			group.clear();
			vector<int> geoLineIDs = _meshData->get1DLineID(partName);
			for (int geoLineID : geoLineIDs)
			{
				mElementBase* elementBase = elements->getElementDataByMeshID(geoLineID);
				if (elementBase == nullptr || elementBase->elementType == MxFunctions::NoneElement)
				{
					continue;
				}
				group[elementBase->elementType].push_back(geoLineID);
			}
			QHashIterator<ElementType, vector<int>> iter1(group);
			while (iter1.hasNext())
			{
				iter1.next();
				_out << QString("*element, type = %1, part = \"%2\"").arg(mElementFunction::getElementString(iter1.key())).arg(partName);
				if (propertyName.isEmpty())
				{
					_out << QString("\r\n");
				}
				else
				{
					_out << QString(", section = \"%1\"\r\n").arg(propertyName);
				}

				vector<int> eleIDs = iter1.value();
				for (int eleID : eleIDs)
				{
					vector<int> indexs = _meshData->getNodeIndexByID(eleID);
					int num = indexs.size();
					_out << QString("%1, ").arg(eleID, 10);
					for (int i = 0; i < indexs.size(); ++i)
					{
						if (i == indexs.size() - 1)
						{
							_out << QString("%1\r\n").arg(indexs.at(i), 10);

						}
						else
						{
							_out << QString("%1, ").arg(indexs.at(i), 10);
						}
					}
				}
			}

			//0维
			group.clear();
			meshIDs = _meshData->getMassIDs(partName);
			for (int meshID : meshIDs)
			{
				mElementBase* elementBase = elements->getElementDataByMeshID(meshID);
				if (elementBase == nullptr || elementBase->elementType == NoneElement)
				{
					continue;
				}
				group[elementBase->elementType].push_back(meshID);
			}
			QHashIterator<ElementType, vector<int>> iter0(group);
			while (iter0.hasNext())
			{
				iter0.next();
				_out << QString("*element, type = %1, part = \"%2\"\r\n").arg(mElementFunction::getElementString(iter0.key())).arg(partName);
				vector<int> eleIDs = iter0.value();
				for (int eleID : eleIDs)
				{
					mElementBase* elementBase = elements->getElementDataByMeshID(eleID);
					vector<int> indexs = _meshData->getNodeIndexByID(eleID);
					_out << QString("%1, %2, %3\r\n").arg(eleID, 10).arg(indexs[0], 10).arg(elementBase->getParameter());
				}
			}
		}

		mGlobalSignals::getInstance()->outputMessageSig("单元写文件完成");
		return true;
	}
	
		
	

	auto transformSetInt = [](const vector<RenderPickResultData>& datas) {
		set<int> ids;
		for (int i = 0; i < datas.size(); i++)
			ids.insert(datas[i].result_id);
		return ids;
		};

	auto transformVecInt = [](const vector<RenderPickResultData>& datas) {
		vector<int> ids;
		for (int i = 0; i < datas.size(); i++)
			ids.push_back(datas[i].result_id);
		return ids;
		};

	auto transformPartResult = [](const vector<int>& datas) {
		vector<RenderPickResultData> ids;
		for (int i = 0; i < datas.size(); i++)
		{
			RenderPickResultData data;
			data.part_id = datas[i];
			ids.push_back(data);
		}
		return ids;
		};

	auto transform = [](const vector<RenderPickResultData>& datas, set<int>& ids) {
		for (int i = 0; i < datas.size(); i++)
			ids.insert(datas[i].result_id);
		};

}
