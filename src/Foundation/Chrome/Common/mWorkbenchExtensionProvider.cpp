#include "mWorkbenchExtensionProvider.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QIODevice>
#include <QLibrary>
#include <QPair>
#include <QSet>

namespace MechCommon
{
	namespace
	{
		constexpr quint32 kModelExtensionMagic = 0x4D584558u; // "MXEX"
		constexpr quint32 kModelExtensionVersion = 1u;

		QList<IWorkbenchModule*>& modulesStorage()
		{
			static QList<IWorkbenchModule*> s_modules;
			return s_modules;
		}

		QList<IPreTreeContributor*>& treeContributorsStorage()
		{
			static QList<IPreTreeContributor*> s_contributors;
			return s_contributors;
		}

		QList<IModelStreamParticipant*>& streamParticipantsStorage()
		{
			static QList<IModelStreamParticipant*> s_participants;
			return s_participants;
		}

		QList<PanelUneditCallback>& panelUneditCallbacksStorage()
		{
			static QList<PanelUneditCallback> s_callbacks;
			return s_callbacks;
		}

		QList<QLibrary*>& loadedLibrariesStorage()
		{
			static QList<QLibrary*> s_libs;
			return s_libs;
		}

		void*& sdkHostPointerStorage()
		{
			static void* s_sdkHost = nullptr;
			return s_sdkHost;
		}
	}

	void setPluginSdkHostPointer(void* sdkHostPtr)
	{
		sdkHostPointerStorage() = sdkHostPtr;
	}

	void* pluginSdkHostPointer()
	{
		return sdkHostPointerStorage();
	}

	void registerWorkbenchModule(IWorkbenchModule* module)
	{
		if (!module)
			return;
		auto& list = modulesStorage();
		for (auto* existing : list)
		{
			if (existing == module || existing->moduleId() == module->moduleId())
				return;
		}
		list.append(module);
	}

	const QList<IWorkbenchModule*>& workbenchModules()
	{
		return modulesStorage();
	}

	void loadWorkbenchExtensions()
	{
		static bool s_loaded = false;
		if (s_loaded)
			return;
		s_loaded = true;

		const QString appDir = QCoreApplication::applicationDirPath();
		if (appDir.isEmpty())
			return;

#if defined(Q_OS_WIN)
		const QStringList filters{ QStringLiteral("MxExt_*.dll") };
#elif defined(Q_OS_MAC)
		const QStringList filters{ QStringLiteral("libMxExt_*.dylib"), QStringLiteral("MxExt_*.dylib") };
#else
		const QStringList filters{ QStringLiteral("libMxExt_*.so"), QStringLiteral("MxExt_*.so") };
#endif

		const QStringList searchDirs{
			appDir,
			QDir(appDir).filePath(QStringLiteral("extensions"))
		};

		using RegisterExtensionFn = void (*)();
		using InitializeSdkPluginFn = bool (*)(void*);
		QSet<QString> visitedFiles;

		for (const QString& dirPath : searchDirs)
		{
			QDir dir(dirPath);
			if (!dir.exists())
				continue;

			const QFileInfoList entries = dir.entryInfoList(filters, QDir::Files | QDir::Readable, QDir::Name);
			for (const QFileInfo& fi : entries)
			{
				const QString canonical = fi.canonicalFilePath().isEmpty()
					? fi.absoluteFilePath()
					: fi.canonicalFilePath();
				if (visitedFiles.contains(canonical))
					continue;
				visitedFiles.insert(canonical);

				auto* lib = new QLibrary(fi.absoluteFilePath());
				if (!lib->load())
				{
					delete lib;
					continue;
				}
				loadedLibrariesStorage().append(lib);

				if (auto sdkFn = reinterpret_cast<InitializeSdkPluginFn>(
						lib->resolve("mxInitializeWorkbenchPlugin")))
				{
					if (void* hostPtr = pluginSdkHostPointer())
						sdkFn(hostPtr);
				}
				else if (auto fn = reinterpret_cast<RegisterExtensionFn>(
						lib->resolve("mxRegisterWorkbenchExtension")))
				{
					fn();
				}
			}
		}
	}

	void registerPreTreeContributor(IPreTreeContributor* contributor)
	{
		if (!contributor)
			return;
		auto& list = treeContributorsStorage();
		if (!list.contains(contributor))
			list.append(contributor);
	}

	const QList<IPreTreeContributor*>& preTreeContributors()
	{
		return treeContributorsStorage();
	}

	void registerModelStreamParticipant(IModelStreamParticipant* participant)
	{
		if (!participant)
			return;
		auto& list = streamParticipantsStorage();
		for (auto* existing : list)
		{
			if (existing == participant || existing->participantId() == participant->participantId())
				return;
		}
		list.append(participant);
	}

	const QList<IModelStreamParticipant*>& modelStreamParticipants()
	{
		return streamParticipantsStorage();
	}

	void writeModelExtensionStream(QDataStream& out, int modelID)
	{
		const auto& participants = streamParticipantsStorage();
		if (participants.isEmpty())
			return;

		QList<QPair<QString, QByteArray>> nonEmptyPayloads;
		for (const auto* participant : participants)
		{
			if (!participant)
				continue;
			QByteArray bytes = participant->serializeModel(modelID);
			if (!bytes.isEmpty())
				nonEmptyPayloads.append(qMakePair(participant->participantId(), bytes));
		}

		// 无扩展数据时不写入任何字节，保持与纯底座工程文件 100% 字节级一致
		if (nonEmptyPayloads.isEmpty())
			return;

		out << kModelExtensionMagic;
		out << kModelExtensionVersion;
		out << static_cast<quint32>(nonEmptyPayloads.size());
		for (const auto& entry : nonEmptyPayloads)
		{
			out << entry.first;
			out << entry.second;
		}
	}

	void readModelExtensionStream(QDataStream& in, int modelID)
	{
		const auto& participants = streamParticipantsStorage();
		for (auto* participant : participants)
		{
			if (participant)
				participant->clearModel(modelID);
		}

		if (in.atEnd() || in.status() != QDataStream::Ok)
			return;

		QIODevice* dev = in.device();
		const qint64 savedPos = dev ? dev->pos() : -1;

		quint32 magic = 0;
		in >> magic;
		if (in.status() != QDataStream::Ok || magic != kModelExtensionMagic)
		{
			if (dev && savedPos >= 0)
				dev->seek(savedPos);
			in.resetStatus();
			return;
		}

		quint32 version = 0;
		quint32 count = 0;
		in >> version >> count;
		if (in.status() != QDataStream::Ok || version == 0 || version > kModelExtensionVersion || count > 1024u)
			return;

		for (quint32 i = 0; i < count; ++i)
		{
			QString id;
			QByteArray payload;
			in >> id >> payload;
			if (in.status() != QDataStream::Ok)
				return;

			for (auto* participant : participants)
			{
				if (participant && participant->participantId() == id)
				{
					participant->deserializeModel(modelID, payload);
					break;
				}
			}
		}
	}

	void registerPanelUneditCallback(PanelUneditCallback callback)
	{
		if (callback)
			panelUneditCallbacksStorage().append(std::move(callback));
	}

	void notifyPanelUneditCallbacks(bool clearPicked)
	{
		const auto& callbacks = panelUneditCallbacksStorage();
		for (const auto& cb : callbacks)
		{
			if (cb)
				cb(clearPicked);
		}
	}
}
