#include "mIMxFile.h"
//Qt
#include <QFileInfoList>
#include <QDebug>
#include <QMutexLocker>
#include <QThreadPool>
#include <QString>
#include <QEventLoop>
#include <QMultiHash>
#include <QPair>

//PreData
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mAppConfiguration.h"

//Function
#include "mElementFunction.h"
#include "mGlobalSignals.h"
#include "mLanguageVarible.h"

//BasicData
#include "mMeshData.h"
#include "mPartDataStruct.h"
#include "mParseMeshData.h"
#include "mDataElement.h"
#include "mMaterialBase.h"
#include "mMaterialManager.h"
#include "mSetManager.h"
#include "mNode.h"
#include "mElementSet.h"
#include "mElementSurface.h"
#include "mMixSet.h"
#include "mSolidHomo.h"
#include "mTorsionBar.h"
#include "mShearPlate.h"
#include "mPropertyManager.h"
#include "mMapRelationManager.h"
#include "mCaseImplicitLinearStatic.h"
#include "mContactBase.h"
#include "mContactManager.h"

#define readFileTimeRatio 90

using namespace std;
using namespace ModelData;
using namespace MxFunctions;
using namespace MechPreData;
using namespace MaterialData;
using namespace SetData;
using namespace PropertyData;
using namespace CaseData;
using namespace ContactData;
namespace MechIOFile
{
	mIMxFile::~mIMxFile()
	{

	}


	void mIMxFile::scanMxFile(const QString& filename)
	{
		_modeldata = getCVM->getModelData();
		if (_modeldata == nullptr)
		{
			return;
		}

		_meshData = _modeldata->getMeshData();
		_elementEndLine = 0;
		_curnodenum = _meshData->_nodedata.nodeamount;

		QFile _file(filename);
		if (_file.open(QIODevice::ReadOnly | QIODevice::Text))//以读的方式打开文件
		{
			int tempnode = 0;
			QMap<QString, QVector<QPair<QString, int>>> tempele;
			while (!_file.atEnd())
			{
				if (currentline.startsWith("*Node", Qt::CaseInsensitive))
				{
					while (!_file.atEnd())
					{
						currentline = _file.readLine().simplified();
						if (currentline.contains("*"))
						{
							break;
						}
						else if (currentline.isEmpty())
						{
							continue;
						}
						tempnode++;
					}
				}
				else if (currentline.startsWith("*Element", Qt::CaseInsensitive))
				{
					MxElementMessage mess = GetElementMessage(currentline);
					int typecount = 0;
					while (!_file.atEnd())
					{
						currentline = _file.readLine().simplified();
						if (currentline.contains("*"))
						{
							break;
						}
						else if (currentline.isEmpty())
						{
							continue;
						}
						typecount++;
					}
					QPair<QString, int> elepair(mess.elementString, typecount);
					QVector<QPair<QString, int>> elepair_temp;
					if (tempele.find(mess.partName) != tempele.end())
					{
						elepair_temp = tempele.value(mess.partName);
					}
					elepair_temp.push_back(elepair);
					tempele.insert(mess.partName, elepair_temp);
					_elementEndLine = _file.pos();
				}
				else
				{
					currentline = _file.readLine().simplified();
				}
			}


			if (_meshData->_nodedata.nodeamount > 0)
			{
				int nodeNum = _meshData->_nodedata.nodeamount + tempnode;
				double* NodeXYZ = (double*)malloc(nodeNum * 3 * sizeof(double));
				int* NodeRealids = (int*)malloc(nodeNum * sizeof(int));
				memcpy(NodeRealids, _meshData->_nodedata.realids, _meshData->_nodedata.nodeamount * sizeof(int));
				memcpy(NodeXYZ, _meshData->_nodedata.xyz, _meshData->_nodedata.nodeamount * 3 * sizeof(double));
				free(_meshData->_nodedata.xyz);
				free(_meshData->_nodedata.realids);
				_meshData->_nodedata.nodeamount = nodeNum;
				_meshData->_nodedata.xyz = NodeXYZ;
				_meshData->_nodedata.realids = NodeRealids;
			}
			else
			{
				_meshData->_nodedata.nodeamount = tempnode;
				_meshData->_nodedata.xyz = (double*)malloc(tempnode * 3 * sizeof(double));
				_meshData->_nodedata.realids = (int*)malloc(tempnode * sizeof(int));
			}
			//解析单元汇总信息
			for (auto it = tempele.begin(); it != tempele.end(); ++it)
			{
				int id = _meshData->getMaxPartID() + 1;
				mPartData* pd = new mPartData(it.key(),id );
				_meshData->_partdata.insert(id, pd);
				int& etn = pd->_parteledata.elementtypenum;
				int* et = pd->_parteledata.elementtype;
				int* enc = pd->_parteledata.elementnodecount;

				int elenodeamount = 0;
				int elemount = 0;
				for (auto eletTypeToCount : it.value())
				{
					ElementType etenum = mElementFunction::getElementType(eletTypeToCount.first);
					et[etn] = (int)(etenum);
					int encount = mElementFunction::elementNodeCount(etenum);
					enc[etn * 2] = encount;
					enc[etn * 2 + 1] = eletTypeToCount.second;
					etn++;

					elemount += eletTypeToCount.second;
					elenodeamount += encount * eletTypeToCount.second;
				}

				pd->_parteledata.nodeids = (int*)malloc(elenodeamount * sizeof(int));
				pd->_parteledata.realids = (int*)malloc(elemount * sizeof(int));
			}
		}
		_file.close();
	}

	bool mIMxFile::readMxFile(const QString & filename)
	{
		currentline = "";

		_lastMaxMeshID = _meshData->getMaxEleId();
		_lastMaxNodeID = _meshData->getMaxNodeId();

		QTextCodec *codeC = QTextCodec::codecForName("UTF-8");
		_file.setFileName(filename);
		if (_file.open(QIODevice::ReadOnly | QIODevice::Text))//以读的方式打开文件
		{
			if (_isMeshFile)
			{
				_fileSize = _elementEndLine;
			}
			else
			{
				_fileSize = _file.size();
			}

			while (!_file.atEnd())//文件没到末尾就执行循环体内容
			{
				if (!MAppConfiguration::mAppConfiguration::getInstance()->threadFlag)
				{
					_file.close();
					return false;
				}

				setProgressBarValue(_file.pos());

				if (_isMeshFile && (!currentline.contains("*node", Qt::CaseInsensitive) && !currentline.contains("*Element", Qt::CaseInsensitive)))
				{
					QByteArray line = _file.readLine();
					currentline = codeC->toUnicode(line);
					continue;
				}

				//读取节点信息
				if (currentline.startsWith("*node", Qt::CaseInsensitive))
				{
					mGlobalSignals::getInstance()->outputMessageSig(0, mLanguageVarible::FindLanguageValue("正在读取节点数据..."));
					ReadNodeData();
					mGlobalSignals::getInstance()->outputMessageSig(0, mLanguageVarible::FindLanguageValue("节点读取完成"));
				}
				else if (currentline.startsWith("*Element", Qt::CaseInsensitive))
				{
					readElementData();
					if (!MAppConfiguration::mAppConfiguration::getInstance()->threadFlag)
					{
						_file.close();
						return false;
					}
					else if (_elementEndLine == _file.pos())
					{
						mGlobalSignals::getInstance()->outputMessageSig(0, mLanguageVarible::FindLanguageValue("数据处理中..."));
						//整理数据
						mParseMeshData* pmd = new mParseMeshData(_meshData);
						pmd->ParseMesh();
						delete pmd;
						mGlobalSignals::getInstance()->outputMessageSig(0, mLanguageVarible::FindLanguageValue("数据处理完成"));
						if (_isMeshFile)
						{
							break;
						}
					}
				}
				else
				{
					QByteArray line = _file.readLine();
					currentline = codeC->toUnicode(line).simplified();
				}
			}
		}
		_file.close();

		return true;
	}


	void mIMxFile::setIsMeshFile()
	{
		_isMeshFile = true;
	}

	MxElementMessage mIMxFile::GetElementMessage(QString list)
	{
		QString elementString = getKeyValue(list, "type", "=").toUpper();
		ElementType elementType = mElementFunction::getElementType(elementString);

		QString partname = getKeyValue(list, "part", "=");
		if (!partname.isEmpty())
		{		
			partname = ExistRenamePhysicalName(Physical_Part,partname);
		}

		//获取截面属性名称
		QString sectionname = getKeyValue(list, "section", "=");
		if (!sectionname.isEmpty())
		{
			sectionname = ExistRenamePhysicalName(Physical_Property, sectionname);
		}
	
		MxElementMessage message;
		message.elementType = elementType;
		message.partName = partname;
		message.sectionname = sectionname;
		message.elementString = elementString;
		return message;
	}

	QString mIMxFile::getKeyValue(const QString & str_line, const QString & key)
	{
		QString name = "";

		int pos = str_line.indexOf(key);
		if (pos > -1)
		{
			pos += key.size();
			int pos_end = pos + 1;
			if (str_line[pos] == '\"')
			{
				while (str_line[pos_end] != '\"')
				{
					pos_end++;
				}
				name = str_line.mid(pos + 1, pos_end - pos - 1);
			}
			else
			{
				while (pos_end < str_line.size() && str_line[pos_end] != ',')
				{
					pos_end++;
				}
				name = str_line.mid(pos, pos_end - pos);
			}
		}
		return name;
	}

	QString mIMxFile::getKeyValue(const QString & str_line, const QString & key, const QString & interval)
	{
		QString name = "";

		QString str_Lower = str_line.toLower();
		QString key_Lower = key.toLower();
		int pos = str_Lower.indexOf(key_Lower);
		if (pos > -1)
		{
			pos += key.size();
			QString mid = str_line.mid(pos);
			pos = mid.indexOf(interval);
			if (pos <= -1)
			{
				return name;
			}

			pos += interval.size();
			while (mid[pos] == " ") {
				pos++;
			}

			int pos_end = pos + 1;
			if (mid[pos] == '\"')
			{
				while (mid[pos_end] != '\"')
				{
					pos_end++;
				}
				name = mid.mid(pos + 1, pos_end - pos - 1);
			}
			else
			{
				while (pos_end < mid.size() && mid[pos_end] != ',')
				{
					pos_end++;
				}
				name = mid.mid(pos, pos_end - pos);
			}
		}
		return name;
	}

	QString mIMxFile::getQStringListIndexValue(const QStringList& list, const int& index)
	{
		if (list.size() <= index)
			return QString();

		QStringList strList = list[index].simplified().split("\"");
		if (strList.size() == 1)
			return list[index].simplified();
		else if (strList.size() == 3)
			return strList[1].simplified();

		return QString();
	}


	void mIMxFile::ReadNodeData()
	{
		double* xyz = _meshData->_nodedata.xyz;
		int* ids = _meshData->_nodedata.realids;
		QHash<int, int>& nodeidmap = _meshData->_nodedata.nodeidmap;
		while (!_file.atEnd())
		{
			setProgressBarValue(_file.pos());
			currentline = _file.readLine().simplified();
			if (currentline.contains("*"))
			{
				break;
			}
			else if (currentline.isEmpty())
			{
				continue;
			}
			QStringList list_line = currentline.split(",");
			if (list_line.size() >= 4)
			{
				int id = list_line.at(0).toInt() + _lastMaxNodeID;
				double x = list_line.at(1).toDouble();
				double y = list_line.at(2).toDouble();
				double z = list_line.at(3).toDouble();

				xyz[_curnodenum * 3] = x;
				xyz[_curnodenum * 3 + 1] = y;
				xyz[_curnodenum * 3 + 2] = z;
				ids[_curnodenum] = id;
				nodeidmap.insert(id, _curnodenum);
				_curnodenum++;
			}
		}
	}

	void mIMxFile::readElementData()
	{
		MxElementMessage mess = GetElementMessage(currentline);
		QString pname = mess.partName;

		mPartData* pd = _meshData->getPartData(pname);
		if (pd == nullptr)
		{
			return;
		}
		int partID = pd->getPartID();
		appendMapPhysical(Physical_Part, partID, Physical_Property, mess.sectionname);
		long long int& _ele_node_count = pd->_parteledata._ele_node_count;
		int& elenum = pd->_parteledata.currentelenum;
		int* nodeids = pd->_parteledata.nodeids;
		QHash<int, int>& elementidmap = pd->_parteledata.elementidmap;
		QHash<int, QPair<int,int>>& elenodeposmap = pd->_parteledata.elenodeposmap;
		int* elementids = pd->_parteledata.realids;
		int encount = mElementFunction::elementNodeCount(mess.elementType);

		mGlobalSignals::getInstance()->outputMessageSig(0, mLanguageVarible::FindLanguageValue("正在读取单元%1").arg(mess.elementString));
		while (!_file.atEnd())
		{
			setProgressBarValue(_file.pos());
			currentline = _file.readLine().simplified();
			if (currentline.contains("*"))
			{
				break;
			}
			else if (currentline.isEmpty())
			{
				continue;
			}
			QStringList list_line = currentline.split(",");
			if (list_line.size() > 1)
			{
				//存储单元信息
				int id = list_line.at(0).toInt() + _lastMaxMeshID;
				_elementIDToPartID[id] = partID;
				elementidmap.insert(id, elenum);
				elementids[elenum] = id;
				elenum++;
				elenodeposmap.insert(id, QPair<int,int>(_ele_node_count,encount));
				
				//获取节点
				for (int i = 0; i < encount; ++i)
				{
					int nidi = list_line.at(i + 1).toInt() + _lastMaxNodeID;
					nodeids[_ele_node_count] = nidi;
					_ele_node_count++;
					_meshData->addNodeFindElementData(pd, nidi, id);
				}
				setElementExtraData(id, mess.elementType, currentline);
			}
		}
	}

    void mIMxFile::setElementExtraData(int elementId, ElementType elementType, QString currentline)
    {
    }

	void mIMxFile::setProgressBarValue(int pos)
	{
		double num = (double)pos / (double)_fileSize;
		quint64 tempNum = num * readFileTimeRatio;
		int value = tempNum;
		mGlobalSignals::getInstance()->setProgressBarValue(value);
	}

	QString mIMxFile::ExistRenamePhysicalName(MxFunctions::PhysicalFieldType type, const QString& name)
	{
		if (_readPhyName[type].find(name) != _readPhyName[type].end())
		{
			return _readPhyName[type].value(name);
		}

		if (!_modeldata->isExistName(type, name))
		{
			_readPhyName[type][name] = name;
			return name;
		}

		int i = 1;
		while (1)
		{
			QString Rename = QString("%1_%2").arg(name).arg(i++);
			if (!_modeldata->isExistName(type, Rename))
			{
				_readPhyName[type][name] = Rename;
				return Rename;
			}
		}
	}
	void mIMxFile::appendMapPhysical(MxFunctions::PhysicalFieldType phyType1, int id1, MxFunctions::PhysicalFieldType type2, QString name2)
	{
		int phyID2 = _modeldata->getPhyIDByName(type2, name2);
		if (phyID2 == -1)
		{
			_mapPhysical[phyType1][id1][type2] = name2;
		}
		else
		{
			_modeldata->getMapRelationManager().appendMapRelation({ phyType1, id1 }, { type2, phyID2 });
		}
	}
}
