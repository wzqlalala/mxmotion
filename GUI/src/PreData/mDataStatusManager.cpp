#include "mDataStatusManager.h"

#include <QFileInfo>
#include <QTextStream>
#include <memory>

#include "mModelData.h"
#include "mMaterialManager.h"
#include "mMaterialBase.h"
#include "mMapRelationManager.h"
#include "mPropertyManager.h"
#include "mPropertyBase.h"
#include "mLoadManager.h"
#include "mLoadBase.h"
#include "mBoundaryBase.h"
#include "mBoundaryManager.h"
#include "mConnectorManager.h"
#include "mConnectorBase.h"
#include "mMeshData.h"

#include "LowCPlusDefine.h"
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mMechGlobalSignals.h"
#include "mOtherFunction.h"

using namespace MaterialData;
using namespace PropertyData;
using namespace MechCommon;
using namespace MxFunctions;
using namespace CaseData;
using namespace ConnectorData;
namespace MechPreData
{
	QHash<PhysicalFieldType, QString> phyTypeToStr
	{
		{Physical_Part, "部件"},
		{Physical_Assembly, "装配"},
		{Physical_Material, "材料"},
		{Physical_Case, "分析工况"},
		{Physical_Load, "载荷"},
		{Physical_Boundary, "边界条件"},
		{Physical_Set, "集合"},
		{Physical_Coordinate, "坐标系"},
		{Physical_Function, "函数"},
		{Physical_Property, "截面属性"},
		{Physical_PropertyShape, "截面形状"},
		{Physical_MeshPanel, "网格"},
		{Physical_Contact, "接触"},
		{Physical_Connector,"连接关系"},
	};


	namespace
	{
		QSet<PhysicalFieldType> workbenchFields;
		mDataStatusManager::ModelCheck workbenchCheck = nullptr;
	}

	void mDataStatusManager::setWorkbenchValidation(QSet<PhysicalFieldType> fields, ModelCheck check)
	{
		workbenchFields.swap(fields);
		workbenchCheck = check;
	}

	bool mDataStatusManager::runWorkbenchModelCheck(QWidget* parent)
	{
		if (!workbenchCheck)
			return false;
		workbenchCheck(parent);
		return true;
	}

	BrowserTreeStatus mDataStatusManager::getWorkbenchDataStatus(ModelData::mModelData& model,
		QVector<QPair<QString, QString>>& info, PhysicalFieldType type, int id)
	{
		if (workbenchFields.contains(type))
			return info.isEmpty() ? Tree_Yes : Tree_Failure;
		return model.getDataStatus(info, type, id);
	}

	void mDataStatusManager::clearAllData()
	{
		_normalInfoData.clear();
		_dynamicInfoData.clear();
	}
	void mDataStatusManager::clearNormalInfoData()
	{
		_normalInfoData.clear();
	}
	QList<outputInfoData>& mDataStatusManager::updataDynamicInfoData()
	{
		_dynamicInfoData.clear();
		return _dynamicInfoData;
	}
	void mDataStatusManager::updateDynamicInfoData(MxFunctions::PhysicalFieldType phyType, int phyID)
	{
		if (!phyTypeToStr.contains(phyType))
			return;

		QVector<QPair<QString, QString>> info;
		QHash<QString, QSet<int>> deleteInfoData;
		QString module = phyTypeToStr[phyType];
		QString phyName = getCVM->getModelData()->getNameByPhyID(phyType, phyID);
		BrowserTreeStatus status = getWorkbenchDataStatus(*getCVM->getModelData(), info, phyType, phyID);

		for (int i = _dynamicInfoData.size() - 1; i >= 0; --i)
		{
			if (_dynamicInfoData[i]._module == module && _dynamicInfoData[i]._ID == phyID)
			{
				_dynamicInfoData.removeAt(i);
			}
		}

		deleteInfoData[module].insert(phyID);
		QList<outputInfoData> tabelDynamic;
		AddListOutputInfoData(tabelDynamic, info, module, phyName, phyID);
		_dynamicInfoData += tabelDynamic;
	
		mMechGlobalSignals::getInstance()->updateBrowserTreeStatus(phyType, { { phyID, status } });
		mMechGlobalSignals::getInstance()->updateOutPutInfoTable(deleteInfoData, tabelDynamic);
	}
	void mDataStatusManager::updateDynamicInfoData(QHash<MxFunctions::PhysicalFieldType, std::vector<int>> phyData)
	{
		QHash<QString, QSet<int>> deleteInfoData;
		QList<outputInfoData> tabelDynamic;

		for (auto it = phyData.begin(); it != phyData.end(); ++it)
		{
			PhysicalFieldType phyType = it.key();
			if (!phyTypeToStr.contains(phyType))
				continue;

			QString module = phyTypeToStr[phyType];
			QHash<int, MxFunctions::BrowserTreeStatus> phyIDToStatus;
			for (auto& phyID : it.value())
			{
				QVector<QPair<QString, QString>> info;
				QString phyName = getCVM->getModelData()->getNameByPhyID(phyType, phyID);
				BrowserTreeStatus status = getWorkbenchDataStatus(*getCVM->getModelData(), info, phyType, phyID);

				for (int i = _dynamicInfoData.size() - 1; i >= 0; --i)
				{
					if (_dynamicInfoData[i]._module == module && _dynamicInfoData[i]._ID == phyID)
					{
						_dynamicInfoData.removeAt(i);
					}
				}

				deleteInfoData[module].insert(phyID);
				AddListOutputInfoData(tabelDynamic, info, module, phyName, phyID);
				phyIDToStatus[phyID] = status;
			}

			mMechGlobalSignals::getInstance()->updateBrowserTreeStatus(phyType, phyIDToStatus);
		}
		_dynamicInfoData += tabelDynamic;
		mMechGlobalSignals::getInstance()->updateOutPutInfoTable(deleteInfoData, tabelDynamic);
	}
	void mDataStatusManager::deleteDynamicInfoData(MxFunctions::PhysicalFieldType phyType, std::vector<int> phyIDs)
	{
		if (!phyTypeToStr.contains(phyType))
			return;

		QString module = phyTypeToStr[phyType];
		QHash<QString, QSet<int>> deleteInfoData;


		switch (phyType)
		{
		//case MxFunctions::Physical_Load:
		//{
		//	mLoadManager& loadManager = getCVM->getModelData()->getManager<mLoadManager>(Physical_Load);
		//	for (auto& id : phyIDs)
		//	{
		//		shared_ptr<mLoadBase> base = loadManager.getLoadData(id);
		//		if (base != nullptr)
		//			continue;

		//		deleteInfoData[module].insert(id);
		//	}
		//	break;
		//}
		//case MxFunctions::Physical_Boundary:
		//{
		//	mBoundaryManager& boundaryManager = getCVM->getModelData()->getManager<mBoundaryManager>(Physical_Boundary);
		//	for (auto& id : phyIDs)
		//	{
		//		shared_ptr<mBoundaryBase> base = boundaryManager.getBoundaryData(id);
		//		if (base != nullptr)
		//			continue;

		//		deleteInfoData[module].insert(id);
		//	}
		//	break;
		//}
		default:
			for (int& id : phyIDs)
			{
				deleteInfoData[module].insert(id);
			}
			break;
		}

		removeDynamicInfoData(module, phyIDs);
		getDeleteMapRelation(deleteInfoData);
	}
	void mDataStatusManager::resetName(MxFunctions::PhysicalFieldType phyType, const QString& oldName, const QString& newName, const int& ID)
	{
		if (!phyTypeToStr.contains(phyType))
			return;

		QString module = phyTypeToStr[phyType];
		for (int i = _dynamicInfoData.size() - 1; i >= 0; --i)
		{
			if (_dynamicInfoData[i]._module == module && _dynamicInfoData[i]._ID == ID)
			{
				_dynamicInfoData[i]._object = newName;
			}
		}

		getCVM->getModelData()->resetName(phyType, oldName, newName);
		mMechGlobalSignals::getInstance()->resetNameUpdateOutPutInfoTable(module, ID, newName);
	}

	void mDataStatusManager::readFileErrorInfo(const QString& filename)
	{
		QFileInfo finfo(filename);
		QFile file(filename);
		QList<outputInfoData> tabelDynamic;
		if (file.open(QIODevice::ReadOnly | QIODevice::Text))
		{
			QString linetext;
			QTextStream reader(&file);
			while (!reader.atEnd())
			{
				linetext = reader.readLine();
				if (linetext.contains("*ERROR"))
				{
					linetext = reader.readLine();
					QString lineindex = mOtherFunction::getParenthesesContent(linetext);
					QString content;
					QStringList linelist = linetext.split(")");
					if (linelist.size() > 1)
					{
						QString str1 = linelist.at(1).simplified();
						QStringList str1list = str1.split(":");
						if (str1list.size() > 1)
						{
							content = str1list.at(1).simplified();
						}
						else
						{
							content = str1;
						}
					}
					else
					{
						content = linetext;
					}

					linetext = reader.readLine();

					outputInfoData data;
					data._type = "警告";
					data._module = "文件";
					data._object = content;
					data._explain = linetext;
					data._ID = -1;
					tabelDynamic.append(data);
					_normalInfoData.append(data);
				}
			}
		}

		mMechGlobalSignals::getInstance()->updataNormalInfo(tabelDynamic);
	}
	void mDataStatusManager::getDeleteMapRelation(QHash<QString, QSet<int>> deleteInfoData)
	{
		std::unordered_map<MxFunctions::PhysicalFieldType, std::set<int>> deleteDataMap = getCVM->getModelData()->getMapRelationManager().getDeleteDataMap();
		BrowserTreeStatus status = Tree_Yes;
		QString phyName, module;
		QList<outputInfoData> tabelDynamic;
		for (auto& it : deleteDataMap)
		{
			QHash<int, MxFunctions::BrowserTreeStatus> phyIDToStatus;
			vector<int> phyIDs;
			switch (it.first)
			{
			case MxFunctions::Physical_Part:
			{
				module = "部件";
				mMeshData* meshData = getCVM->getModelData()->getMeshData();
				for (auto& id : it.second)
				{
					mPartData* part = meshData->getPartData(id);
					deleteInfoData[module].insert(id);
					if (part == nullptr)
						continue;

					QVector<QPair<QString, QString>> info;
					status = getWorkbenchDataStatus(*getCVM->getModelData(), info, Physical_Part, id);
					phyIDToStatus[id] = status;
					phyName = part->getPartName();
					phyIDs.push_back(id);
					AddListOutputInfoData(tabelDynamic, info, module, phyName, id);
				}
				break;
			}
			case MxFunctions::Physical_Material:
				break;
			case MxFunctions::Physical_Case:
				break;
			//case MxFunctions::Physical_Load:
			//{
			//	module = "载荷";	
			//	mLoadManager& loadManager = getCVM->getModelData()->getManager<mLoadManager>(Physical_Load);
			//	for (auto& id : it.second)
			//	{
			//		shared_ptr<mLoadBase> base = loadManager.getLoadData(id);
			//		deleteInfoData[module].insert(id);
			//		if (base == nullptr)
			//			continue;

			//		QVector<QPair<QString, QString>> info;
			//		status = getCVM->getModelData()->getDataStatus(info, Physical_Load, id);
			//		phyIDToStatus[id] = status;
			//		phyName = base->getLoadName();
			//		phyIDs.push_back(id);
			//		AddListOutputInfoData(tabelDynamic, info, module, phyName, id);
			//	}
			//	break;
			//}
			//case MxFunctions::Physical_Boundary:
			//{
			//	module = "边界";
			//	mBoundaryManager& boundaryManager = getCVM->getModelData()->getManager<mBoundaryManager>(Physical_Boundary);
			//	for (auto& id : it.second)
			//	{
			//		shared_ptr<mBoundaryBase> base = boundaryManager.getBoundaryData(id);
			//		deleteInfoData[module].insert(id);
			//		if (base == nullptr)
			//			continue;

			//		QVector<QPair<QString, QString>> info;
			//		status = getCVM->getModelData()->getDataStatus(info, Physical_Boundary, id);
			//		phyIDToStatus[id] = status;
			//		phyName = base->getBoundaryName();
			//		phyIDs.push_back(id);
			//		AddListOutputInfoData(tabelDynamic, info, module, phyName, id);
			//	}
			//	break;
			//}
			case MxFunctions::Physical_Connector:
			{
				module = "连接";
				mConnectorManager& connectorManager = getCVM->getModelData()->getManager<mConnectorManager>(Physical_Connector);
				for (auto& id : it.second)
				{
					shared_ptr<mConnectorBase> base = connectorManager.getConnectorData(id);
					if (base == nullptr)
						continue;

					QVector<QPair<QString, QString>> info;
					status = getWorkbenchDataStatus(*getCVM->getModelData(), info, Physical_Connector, id);
					phyIDToStatus[id] = status;
					phyName = base->getConnectorName();
					phyIDs.push_back(id);
					AddListOutputInfoData(tabelDynamic, info, module, phyName, id);
					deleteInfoData[module].insert(id);
				}
				break;
			}
			case MxFunctions::Physical_Set:
				break;
			case MxFunctions::Physical_Coordinate:
				break;
			case MxFunctions::Physical_Function:
				break;
			case MxFunctions::Physical_Property:
			{
				module = "截面属性";
				mPropertyManager& proManager = getCVM->getModelData()->getManager<mPropertyManager>(Physical_Property);
				for (auto& id : it.second)
				{
					mPropertyBase* base = proManager.getPropertyData(id);
					if (base == nullptr)
						continue;

					QVector<QPair<QString, QString>> info;
					status = getWorkbenchDataStatus(*getCVM->getModelData(), info, Physical_Property, id);
					phyIDToStatus[id] = status;
					phyName = base->getPropertyName();
					phyIDs.push_back(id);
					AddListOutputInfoData(tabelDynamic, info, module, phyName, id);
					deleteInfoData[module].insert(id);
				}
				break;
			}
			case MxFunctions::Physical_PropertyShape:
				break;
			case MxFunctions::Physical_MeshPanel:
				break;
			case MxFunctions::Physical_Post:
				break;
			default:
				break;
			}

			removeDynamicInfoData(module, phyIDs);
			mMechGlobalSignals::getInstance()->updateBrowserTreeStatus(it.first, phyIDToStatus);
		}

		_dynamicInfoData += tabelDynamic;
		mMechGlobalSignals::getInstance()->updateOutPutInfoTable(deleteInfoData, tabelDynamic);
		getCVM->getModelData()->getMapRelationManager().clearDeleteDataMap();
	}
	void mDataStatusManager::removeDynamicInfoData(const QString& module, const vector<int>& phyIDs)
	{
		for (int i = _dynamicInfoData.size() - 1; i >= 0; --i)
		{
			if (_dynamicInfoData[i]._module == module &&
				std::find(phyIDs.begin(), phyIDs.end(), _dynamicInfoData[i]._ID) != phyIDs.end())
			{
				_dynamicInfoData.removeAt(i);
			}
		}
	}
	void mDataStatusManager::AddListOutputInfoData(QList<outputInfoData>& tabelDynamic, const QVector<QPair<QString, QString>>& info, const QString& module, const QString& phyName, const int& ID)
	{
		for (auto& its : info)
		{
			outputInfoData data;
			data._type = its.first;
			data._module = module;
			data._object = phyName;
			data._explain = its.second;
			data._ID = ID;
			tabelDynamic.append(data);
		}
	}
}