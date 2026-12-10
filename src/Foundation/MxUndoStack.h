#pragma once

#include <QObject>
#include <QString>
#include <functional>
#include <memory>
#include <vector>

namespace MxFound
{
    // 统一可撤销事务命令接口（几何位姿、装配树编组、草图约束编辑与多体实体操作共用）
    class IMxCommand
    {
    public:
        virtual ~IMxCommand() = default;
        virtual QString description() const = 0;
        virtual void redo() = 0;
        virtual void undo() = 0;
    };

    class MxLambdaCommand final : public IMxCommand
    {
    public:
        MxLambdaCommand(QString desc, std::function<void()> onRedo, std::function<void()> onUndo)
            : m_desc(std::move(desc)), m_redo(std::move(onRedo)), m_undo(std::move(onUndo))
        {
        }
        QString description() const override { return m_desc; }
        void redo() override { if (m_redo) m_redo(); }
        void undo() override { if (m_undo) m_undo(); }

    private:
        QString m_desc;
        std::function<void()> m_redo;
        std::function<void()> m_undo;
    };

    class MxUndoStack final : public QObject
    {
        Q_OBJECT
    public:
        explicit MxUndoStack(QObject* parent = nullptr);

        void pushAndExecute(std::unique_ptr<IMxCommand> cmd);
        void push(QString desc, std::function<void()> onRedo, std::function<void()> onUndo)
        {
            pushAndExecute(std::make_unique<MxLambdaCommand>(std::move(desc), std::move(onRedo), std::move(onUndo)));
        }
        bool canUndo() const { return m_cursor > 0; }
        bool canRedo() const { return m_cursor < m_commands.size(); }
        QString undoText() const;
        QString redoText() const;

        void undo();
        void redo();
        void clear();

    signals:
        void stackChanged();

    private:
        std::vector<std::unique_ptr<IMxCommand>> m_commands;
        std::size_t m_cursor = 0;
    };
} // namespace MxFound
