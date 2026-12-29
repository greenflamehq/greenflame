#pragma once

namespace greenflame::core {

class ICommand {
  public:
    virtual ~ICommand() = default;
    virtual void Undo() = 0;
    virtual void Redo() = 0;
    [[nodiscard]] virtual bool Try_merge(ICommand &newer) {
        (void)newer;
        return false;
    }
    virtual std::string_view Description() const { return ""; }
};

} // namespace greenflame::core
