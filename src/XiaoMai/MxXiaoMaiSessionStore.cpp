#include "XiaoMai/MxXiaoMaiSessionStore.h"

#include "XiaoMai/MxXiaoMaiLlmClient.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUuid>

#include <algorithm>

namespace MxXiaoMai
{
    namespace
    {
        bool writeSessionJsonAtomic(const QString& path, const QJsonObject& obj, QString* errorOut)
        {
            QDir().mkpath(QFileInfo(path).absolutePath());
            QSaveFile sf(path);
            if (!sf.open(QIODevice::WriteOnly | QIODevice::Truncate))
            {
                if (errorOut)
                    *errorOut = QStringLiteral("无法写入会话文件: %1").arg(path);
                return false;
            }
            sf.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
            if (!sf.commit())
            {
                if (errorOut)
                    *errorOut = QStringLiteral("无法原子提交会话文件: %1").arg(path);
                return false;
            }
            return true;
        }

        void sortSessionEntries(QVector<SessionIndexEntry>& entries)
        {
            std::stable_sort(entries.begin(), entries.end(), [](const SessionIndexEntry& a, const SessionIndexEntry& b) {
                if (a.pinned != b.pinned)
                    return a.pinned && !b.pinned;
                return a.updatedAtEpochMs > b.updatedAtEpochMs;
            });
        }
    } // namespace

    QJsonObject ChatHistoryItem::toJson() const
    {
        QJsonArray tracesArr;
        for (const QString& s : stepTraces)
            tracesArr.push_back(s);
        return QJsonObject{
            {QStringLiteral("kind"),               static_cast<int>(kind)},
            {QStringLiteral("text"),               text},
            {QStringLiteral("reasoningTrace"),     reasoningTrace},
            {QStringLiteral("stepTraces"),         tracesArr},
            {QStringLiteral("cardTitle"),          cardTitle},
            {QStringLiteral("cardDetail"),         cardDetail},
            {QStringLiteral("cardBlockedOrError"), cardBlockedOrError},
            {QStringLiteral("timestampEpochMs"),   timestampEpochMs}
        };
    }

    ChatHistoryItem ChatHistoryItem::fromJson(const QJsonObject& obj)
    {
        ChatHistoryItem it;
        it.kind = static_cast<ChatItemKind>(std::clamp(obj.value(QStringLiteral("kind")).toInt(1), 0, 4));
        it.text = obj.value(QStringLiteral("text")).toString();
        it.reasoningTrace = obj.value(QStringLiteral("reasoningTrace")).toString();
        for (const auto& v : obj.value(QStringLiteral("stepTraces")).toArray())
            it.stepTraces.push_back(v.toString());
        it.cardTitle          = obj.value(QStringLiteral("cardTitle")).toString();
        it.cardDetail         = obj.value(QStringLiteral("cardDetail")).toString();
        it.cardBlockedOrError = obj.value(QStringLiteral("cardBlockedOrError")).toBool(false);
        it.timestampEpochMs   = static_cast<qint64>(obj.value(QStringLiteral("timestampEpochMs")).toDouble(0.0));
        return it;
    }

    QString XiaoMaiChatSession::buildPreviewSnippet() const
    {
        for (int i = items.size() - 1; i >= 0; --i)
        {
            QString t = items[i].text.trimmed();
            if (t.isEmpty())
                t = items[i].cardTitle.trimmed();
            if (t.isEmpty())
                continue;
            t.replace(QRegularExpression(QStringLiteral("\\s+")), QStringLiteral(" "));
            t.remove(QLatin1Char('*'));
            t.remove(QLatin1Char('#'));
            t.remove(QLatin1Char('`'));
            if (t.size() > 46)
                t = t.left(45) + QStringLiteral("…");
            return t;
        }
        return QStringLiteral("空白工程对话");
    }

    QJsonObject XiaoMaiChatSession::toJson() const
    {
        QJsonArray itemsArr;
        for (const auto& it : items)
            itemsArr.push_back(it.toJson());
        return QJsonObject{
            {QStringLiteral("schemaVersion"),     1},
            {QStringLiteral("sessionId"),         sessionId},
            {QStringLiteral("title"),             title},
            {QStringLiteral("titleLockedByUser"), titleLockedByUser},
            {QStringLiteral("pinned"),            pinned},
            {QStringLiteral("createdAtEpochMs"),  createdAtEpochMs},
            {QStringLiteral("updatedAtEpochMs"),  updatedAtEpochMs},
            {QStringLiteral("lastProfileId"),     lastProfileId},
            {QStringLiteral("activeDomainIndex"), activeDomainIndex},
            {QStringLiteral("items"),             itemsArr},
            {QStringLiteral("llmConversation"),   MxXiaoMaiSessionStore::sanitizeLlmConversationForDisk(llmConversation)}
        };
    }

    XiaoMaiChatSession XiaoMaiChatSession::fromJson(const QJsonObject& obj)
    {
        XiaoMaiChatSession s;
        s.sessionId         = obj.value(QStringLiteral("sessionId")).toString().trimmed();
        s.title             = obj.value(QStringLiteral("title")).toString(QStringLiteral("新对话")).trimmed();
        s.titleLockedByUser = obj.value(QStringLiteral("titleLockedByUser")).toBool(false);
        s.pinned            = obj.value(QStringLiteral("pinned")).toBool(false);
        s.createdAtEpochMs  = static_cast<qint64>(obj.value(QStringLiteral("createdAtEpochMs")).toDouble(0.0));
        s.updatedAtEpochMs  = static_cast<qint64>(obj.value(QStringLiteral("updatedAtEpochMs")).toDouble(0.0));
        s.lastProfileId     = obj.value(QStringLiteral("lastProfileId")).toString();
        s.activeDomainIndex = obj.value(QStringLiteral("activeDomainIndex")).toInt(0);
        for (const auto& v : obj.value(QStringLiteral("items")).toArray())
        {
            if (v.isObject())
                s.items.push_back(ChatHistoryItem::fromJson(v.toObject()));
        }
        s.llmConversation = obj.value(QStringLiteral("llmConversation")).toArray();
        if (s.sessionId.isEmpty())
            s.sessionId = QStringLiteral("sess_") + QUuid::createUuid().toString(QUuid::Id128).left(14);
        if (s.title.isEmpty())
            s.title = QStringLiteral("新对话");
        return s;
    }

    QJsonObject SessionIndexEntry::toJson() const
    {
        return QJsonObject{
            {QStringLiteral("sessionId"),        sessionId},
            {QStringLiteral("title"),            title},
            {QStringLiteral("previewSnippet"),   previewSnippet},
            {QStringLiteral("messageCount"),     messageCount},
            {QStringLiteral("pinned"),           pinned},
            {QStringLiteral("createdAtEpochMs"), createdAtEpochMs},
            {QStringLiteral("updatedAtEpochMs"), updatedAtEpochMs}
        };
    }

    SessionIndexEntry SessionIndexEntry::fromJson(const QJsonObject& obj)
    {
        SessionIndexEntry e;
        e.sessionId        = obj.value(QStringLiteral("sessionId")).toString().trimmed();
        e.title            = obj.value(QStringLiteral("title")).toString(QStringLiteral("新对话")).trimmed();
        e.previewSnippet   = obj.value(QStringLiteral("previewSnippet")).toString();
        e.messageCount     = obj.value(QStringLiteral("messageCount")).toInt(0);
        e.pinned           = obj.value(QStringLiteral("pinned")).toBool(false);
        e.createdAtEpochMs = static_cast<qint64>(obj.value(QStringLiteral("createdAtEpochMs")).toDouble(0.0));
        e.updatedAtEpochMs = static_cast<qint64>(obj.value(QStringLiteral("updatedAtEpochMs")).toDouble(0.0));
        return e;
    }

    QString MxXiaoMaiSessionStore::sessionsDirectoryPath()
    {
        return QDir::cleanPath(LlmConfigStore::storageDirectoryPath() + QStringLiteral("/xiaomai_sessions"));
    }

    QString MxXiaoMaiSessionStore::indexFilePath()
    {
        return QDir::cleanPath(sessionsDirectoryPath() + QStringLiteral("/sessions_index.json"));
    }

    QString MxXiaoMaiSessionStore::sessionFilePath(const QString& sessionId)
    {
        QString safeId = sessionId.trimmed();
        safeId.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9_\\-]")), QStringLiteral("_"));
        return QDir::cleanPath(sessionsDirectoryPath() + QStringLiteral("/") + safeId + QStringLiteral(".json"));
    }

    QVector<SessionIndexEntry> MxXiaoMaiSessionStore::loadIndex(QString* outLastActiveSessionId)
    {
        QVector<SessionIndexEntry> entries;
        QString activeId;

        QFile f(indexFilePath());
        if (f.exists() && f.open(QIODevice::ReadOnly))
        {
            const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
            if (doc.isObject())
            {
                const QJsonObject root = doc.object();
                activeId = root.value(QStringLiteral("lastActiveSessionId")).toString().trimmed();
                for (const auto& v : root.value(QStringLiteral("sessions")).toArray())
                {
                    if (v.isObject())
                    {
                        SessionIndexEntry e = SessionIndexEntry::fromJson(v.toObject());
                        if (!e.sessionId.isEmpty() && QFileInfo::exists(sessionFilePath(e.sessionId)))
                            entries.push_back(std::move(e));
                    }
                }
            }
        }
        sortSessionEntries(entries);
        if (outLastActiveSessionId)
        {
            bool activeValid = false;
            for (const auto& e : entries)
            {
                if (e.sessionId == activeId)
                {
                    activeValid = true;
                    break;
                }
            }
            *outLastActiveSessionId = activeValid
                ? activeId
                : (entries.isEmpty() ? QString() : entries.front().sessionId);
        }
        return entries;
    }

    bool MxXiaoMaiSessionStore::saveIndex(const QVector<SessionIndexEntry>& entries,
                                          const QString& activeSessionId,
                                          QString* errorOut)
    {
        QVector<SessionIndexEntry> sorted = entries;
        sortSessionEntries(sorted);
        QJsonArray arr;
        for (const auto& e : sorted)
            arr.push_back(e.toJson());
        const QJsonObject root{
            {QStringLiteral("schemaVersion"),       1},
            {QStringLiteral("lastActiveSessionId"), activeSessionId},
            {QStringLiteral("sessions"),            arr}
        };
        return writeSessionJsonAtomic(indexFilePath(), root, errorOut);
    }

    XiaoMaiChatSession MxXiaoMaiSessionStore::loadSession(const QString& sessionId, bool* outOk)
    {
        if (outOk) *outOk = false;
        if (sessionId.trimmed().isEmpty())
            return {};
        QFile f(sessionFilePath(sessionId));
        if (!f.exists() || !f.open(QIODevice::ReadOnly))
            return {};
        const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
        if (!doc.isObject())
            return {};
        if (outOk) *outOk = true;
        return XiaoMaiChatSession::fromJson(doc.object());
    }

    bool MxXiaoMaiSessionStore::saveSession(const XiaoMaiChatSession& session,
                                            bool setAsLastActive,
                                            QString* errorOut)
    {
        XiaoMaiChatSession clean = session;
        const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
        if (clean.sessionId.trimmed().isEmpty())
            clean.sessionId = QStringLiteral("sess_") + QUuid::createUuid().toString(QUuid::Id128).left(14);
        if (clean.title.trimmed().isEmpty())
            clean.title = QStringLiteral("新对话");
        if (clean.createdAtEpochMs <= 0)
            clean.createdAtEpochMs = nowMs;
        clean.updatedAtEpochMs = nowMs;

        if (!writeSessionJsonAtomic(sessionFilePath(clean.sessionId), clean.toJson(), errorOut))
            return false;

        QString prevActiveId;
        QVector<SessionIndexEntry> entries = loadIndex(&prevActiveId);

        SessionIndexEntry meta;
        meta.sessionId        = clean.sessionId;
        meta.title            = clean.title;
        meta.previewSnippet   = clean.buildPreviewSnippet();
        meta.messageCount     = clean.items.size();
        meta.pinned           = clean.pinned;
        meta.createdAtEpochMs = clean.createdAtEpochMs;
        meta.updatedAtEpochMs = clean.updatedAtEpochMs;

        bool replaced = false;
        for (auto& e : entries)
        {
            if (e.sessionId == clean.sessionId)
            {
                e = meta;
                replaced = true;
                break;
            }
        }
        if (!replaced)
            entries.push_back(meta);

        const QString nextActive = setAsLastActive
            ? clean.sessionId
            : (prevActiveId.isEmpty() ? clean.sessionId : prevActiveId);
        return saveIndex(entries, nextActive, errorOut);
    }

    XiaoMaiChatSession MxXiaoMaiSessionStore::createNewSession(const QString& initialProfileId,
                                                               const QString& customTitle)
    {
        const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
        XiaoMaiChatSession s;
        s.sessionId         = QStringLiteral("sess_") + QUuid::createUuid().toString(QUuid::Id128).left(14);
        s.title             = customTitle.trimmed().isEmpty() ? QStringLiteral("新对话") : customTitle.trimmed();
        s.titleLockedByUser = !customTitle.trimmed().isEmpty();
        s.createdAtEpochMs  = nowMs;
        s.updatedAtEpochMs  = nowMs;
        s.lastProfileId     = initialProfileId;
        saveSession(s, true);
        return s;
    }

    bool MxXiaoMaiSessionStore::renameSession(const QString& sessionId,
                                              const QString& newTitle,
                                              QString* errorOut)
    {
        const QString trimmed = newTitle.trimmed();
        if (trimmed.isEmpty())
        {
            if (errorOut) *errorOut = QStringLiteral("会话标题不能为空");
            return false;
        }
        bool ok = false;
        XiaoMaiChatSession s = loadSession(sessionId, &ok);
        if (!ok)
        {
            if (errorOut) *errorOut = QStringLiteral("未找到待重命名的会话");
            return false;
        }
        s.title             = trimmed;
        s.titleLockedByUser = true;
        return saveSession(s, false, errorOut);
    }

    bool MxXiaoMaiSessionStore::setSessionPinned(const QString& sessionId,
                                                 bool pinned,
                                                 QString* errorOut)
    {
        bool ok = false;
        XiaoMaiChatSession s = loadSession(sessionId, &ok);
        if (!ok)
        {
            if (errorOut) *errorOut = QStringLiteral("未找到目标会话");
            return false;
        }
        s.pinned = pinned;
        return saveSession(s, false, errorOut);
    }

    bool MxXiaoMaiSessionStore::clearSessionMessages(const QString& sessionId,
                                                     QString* errorOut)
    {
        bool ok = false;
        XiaoMaiChatSession s = loadSession(sessionId, &ok);
        if (!ok)
            return false;
        s.items.clear();
        s.llmConversation = QJsonArray();
        if (!s.titleLockedByUser)
            s.title = QStringLiteral("新对话");
        return saveSession(s, true, errorOut);
    }

    bool MxXiaoMaiSessionStore::deleteSession(const QString& sessionId,
                                              QString* outNextActiveSessionId,
                                              QString* errorOut)
    {
        QString lastActive;
        QVector<SessionIndexEntry> entries = loadIndex(&lastActive);
        int foundIdx = -1;
        for (int i = 0; i < entries.size(); ++i)
        {
            if (entries[i].sessionId == sessionId)
            {
                foundIdx = i;
                break;
            }
        }
        QFile::remove(sessionFilePath(sessionId));
        if (foundIdx >= 0)
            entries.removeAt(foundIdx);

        QString nextActive = lastActive;
        if (nextActive == sessionId || nextActive.isEmpty())
            nextActive = entries.isEmpty() ? QString() : entries.front().sessionId;
        if (outNextActiveSessionId)
            *outNextActiveSessionId = nextActive;
        return saveIndex(entries, nextActive, errorOut);
    }

    QString MxXiaoMaiSessionStore::makeAutoTitleFromPrompt(const QString& prompt)
    {
        QString s = prompt.trimmed();
        s.remove(QStringLiteral("[已附带三维视口快照]"));
        s.remove(QStringLiteral("· 已附带三维视口快照"));
        s.replace(QRegularExpression(QStringLiteral("\\s+")), QStringLiteral(" "));
        s = s.trimmed();
        if (s.startsWith(QLatin1Char('/')))
            s.remove(0, 1);
        if (s.isEmpty())
            return QStringLiteral("新对话");
        if (s.size() > 20)
            s = s.left(19) + QStringLiteral("…");
        return s;
    }

    QJsonArray MxXiaoMaiSessionStore::sanitizeLlmConversationForDisk(const QJsonArray& rawConversation)
    {
        QJsonArray out;
        for (const auto& mv : rawConversation)
        {
            if (!mv.isObject())
                continue;
            QJsonObject mo = mv.toObject();
            if (mo.value(QStringLiteral("content")).isArray())
            {
                // 视觉多模态消息：将巨型 data:image Base64 缩减为纯文本占位，防止会话 JSON 体积膨胀
                QStringList textParts;
                for (const auto& pv : mo.value(QStringLiteral("content")).toArray())
                {
                    const QJsonObject po = pv.toObject();
                    if (po.value(QStringLiteral("type")).toString() == QLatin1String("text"))
                        textParts.push_back(po.value(QStringLiteral("text")).toString());
                    else if (po.value(QStringLiteral("type")).toString() == QLatin1String("image_url"))
                        textParts.push_back(QStringLiteral("历史三维视口截图已省略"));
                }
                mo[QStringLiteral("content")] = textParts.join(QLatin1Char('\n'));
            }
            out.push_back(mo);
        }
        while (out.size() > 32)
            out.removeFirst();
        return out;
    }

    bool MxXiaoMaiSessionStore::exportSessionToMarkdown(const XiaoMaiChatSession& session,
                                                        const QString& filePath,
                                                        QString* errorOut)
    {
        QDir().mkpath(QFileInfo(filePath).absolutePath());
        QFile f(filePath);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        {
            if (errorOut) *errorOut = QStringLiteral("无法写入 Markdown 文件: %1").arg(filePath);
            return false;
        }

        QString md;
        md += QStringLiteral("# %1\n\n").arg(session.title.isEmpty() ? QStringLiteral("小迈工程对话记录") : session.title);
        md += QStringLiteral("- 会话标识: %1\n").arg(session.sessionId);
        if (session.updatedAtEpochMs > 0)
        {
            md += QStringLiteral("- 更新时间: %1\n").arg(
                QDateTime::fromMSecsSinceEpoch(session.updatedAtEpochMs).toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")));
        }
        md += QStringLiteral("- 消息总数: %1\n\n---\n\n").arg(session.items.size());

        for (const auto& it : session.items)
        {
            const QString ts = (it.timestampEpochMs > 0)
                ? QDateTime::fromMSecsSinceEpoch(it.timestampEpochMs).toString(QStringLiteral("HH:mm:ss"))
                : QString();
            if (it.kind == ChatItemKind::UserPrompt)
            {
                md += QStringLiteral("## 工程师%1\n\n%2\n\n")
                          .arg(ts.isEmpty() ? QString() : QStringLiteral(" · %1").arg(ts), it.text);
            }
            else if (it.kind == ChatItemKind::AssistantReply)
            {
                md += QStringLiteral("## 小迈智能体%1\n\n").arg(ts.isEmpty() ? QString() : QStringLiteral(" · %1").arg(ts));
                if (!it.stepTraces.isEmpty())
                {
                    md += QStringLiteral("<details><summary>执行过程记录 · %1 项工具调用</summary>\n\n```\n%2\n```\n</details>\n\n")
                              .arg(it.stepTraces.size())
                              .arg(it.stepTraces.join(QLatin1Char('\n')));
                }
                if (!it.reasoningTrace.trimmed().isEmpty())
                {
                    md += QStringLiteral("<details><summary>推理思考过程</summary>\n\n%1\n\n</details>\n\n")
                              .arg(it.reasoningTrace.trimmed());
                }
                md += it.text + QStringLiteral("\n\n");
            }
            else
            {
                md += QStringLiteral("### %1 · %2\n\n%3\n\n")
                          .arg(it.cardBlockedOrError ? QStringLiteral("检查或诊断告警") : QStringLiteral("工程核验通过"),
                               it.cardTitle,
                               it.text);
                if (!it.cardDetail.trimmed().isEmpty())
                    md += QStringLiteral("```\n%1\n```\n\n").arg(it.cardDetail.trimmed());
            }
        }
        f.write(md.toUtf8());
        f.close();
        return true;
    }

    bool MxXiaoMaiSessionStore::exportSessionToJson(const XiaoMaiChatSession& session,
                                                    const QString& filePath,
                                                    QString* errorOut)
    {
        return writeSessionJsonAtomic(filePath, session.toJson(), errorOut);
    }
} // namespace MxXiaoMai
