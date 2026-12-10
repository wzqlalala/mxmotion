#include "MxUndoStack.h"

namespace MxFound
{
    MxUndoStack::MxUndoStack(QObject* parent)
        : QObject(parent)
    {
    }

    void MxUndoStack::pushAndExecute(std::unique_ptr<IMxCommand> cmd)
    {
        if (!cmd)
            return;
        if (m_cursor < m_commands.size())
            m_commands.erase(m_commands.begin() + static_cast<std::ptrdiff_t>(m_cursor), m_commands.end());
        cmd->redo();
        m_commands.push_back(std::move(cmd));
        m_cursor = m_commands.size();
        emit stackChanged();
    }

    QString MxUndoStack::undoText() const
    {
        return canUndo() ? m_commands[m_cursor - 1]->description() : QString();
    }

    QString MxUndoStack::redoText() const
    {
        return canRedo() ? m_commands[m_cursor]->description() : QString();
    }

    void MxUndoStack::undo()
    {
        if (!canUndo())
            return;
        --m_cursor;
        m_commands[m_cursor]->undo();
        emit stackChanged();
    }

    void MxUndoStack::redo()
    {
        if (!canRedo())
            return;
        m_commands[m_cursor]->redo();
        ++m_cursor;
        emit stackChanged();
    }

    void MxUndoStack::clear()
    {
        m_commands.clear();
        m_cursor = 0;
        emit stackChanged();
    }
} // namespace MxFound
