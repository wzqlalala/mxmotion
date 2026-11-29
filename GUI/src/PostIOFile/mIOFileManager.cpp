#include "mIOFileManager.h"
#include "mIMxdbFile1.h"
#include "mIF06File.h"
#include "mGlobalSignals.h"

using namespace MxFunctions;
namespace MIOFile
{
	mIOFileManager* mIOFileManager::_instance = nullptr;
	std::mutex mIOFileManager::_mutex_mIOFileManager;
	mIOFileManager* mIOFileManager::getInstance()
	{
		std::lock_guard<std::mutex> lock(_mutex_mIOFileManager);
		if (_instance == nullptr)
			_instance = new mIOFileManager;
		return _instance;
	}

	bool mIOFileManager::hasRunningThread()
	{
		return false;
	}

	void mIOFileManager::killFileThread()
	{}

	// readMxdbFile（曾经的第二处 mIMxdbFile1 构造点，全仓无调用方的遗留路径）
	// 已随 D 阶段旧链退役删除

	QHash<mIMxdbFile1*, QThread*> mIOFileManager::getMxdbThreads()
	{
		return _mxdbThreads;
	}

	mIMxdbFile1 * mIOFileManager::getMxdb(const QString & postname)
	{
		foreach(mIMxdbFile1* mxdbFile, _mxdbThreads.keys())
		{
			if (mxdbFile == nullptr)
				return nullptr;
			if (mxdbFile->getPostDataName() == postname)
				return mxdbFile;
		}
		return nullptr;
	}


	QThread * mIOFileManager::getThread1(mIMxdbFile1 * mxdb)
	{
		return _mxdbThreads.value(mxdb, nullptr);
	}

	void MIOFile::mIOFileManager::inital()
	{
	}


	void mIOFileManager::saveToDataPosttoRend()
	{
		QString postname;
		mIMxdbFile1* mxdb = qobject_cast<mIMxdbFile1*>(sender());
		if (mxdb != nullptr)
		{
			postname = mxdb->getPostDataName();

			QThread* thread = _mxdbThreads.value(mxdb);
			if (thread != nullptr)
			{
				disconnect(mxdb);
				thread->exit(1);
				thread->wait(2);
				delete mxdb;
				mxdb = nullptr;
				delete thread;
				thread = nullptr;
			}
		}
		mGlobalSignals::getInstance()->finishedReadPostFileSig(postname);
	}

	mIOFileManager::mIOFileManager()
	{
		inital();
	}

	mIOFileManager::~mIOFileManager()
	{
		this->killFileThread();
	}
}