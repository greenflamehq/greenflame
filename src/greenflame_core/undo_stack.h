#pragma once

#include "greenflame_core/command.h"

namespace greenflame::core {

class UndoStack {
  public:
    void Push(std::unique_ptr<ICommand> cmd);
    void Push_coalescable(std::unique_ptr<ICommand> cmd);

    bool Can_undo() const;
    bool Can_redo() const;

    void Undo();
    void Redo();

    void Clear();

    std::size_t Count() const;
    int Index() const;

    void Set_undo_limit(int limit);
    int Undo_limit() const;

  private:
    std::vector<std::unique_ptr<ICommand>> commands_;
    int index_ = 0;
    int undoLimit_ = 0;
};

} // namespace greenflame::core
