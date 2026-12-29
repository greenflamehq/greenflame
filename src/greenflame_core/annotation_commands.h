#pragma once

#include "greenflame_core/annotation_types.h"
#include "greenflame_core/command.h"

namespace greenflame::core {

class AnnotationController;

class CompoundCommand final : public ICommand {
  public:
    explicit CompoundCommand(
        std::vector<std::unique_ptr<ICommand>> commands,
        std::string_view description = "Compound annotation change");

    void Undo() override;
    void Redo() override;
    std::string_view Description() const override { return description_; }

  private:
    std::vector<std::unique_ptr<ICommand>> commands_ = {};
    std::string_view description_ = {};
};

class AddAnnotationCommand final : public ICommand {
  public:
    AddAnnotationCommand(AnnotationController *controller, size_t index,
                         Annotation annotation, AnnotationSelection selection_before,
                         AnnotationSelection selection_after);

    void Undo() override;
    void Redo() override;
    std::string_view Description() const override { return "Add annotation"; }

  private:
    AnnotationController *controller_ = nullptr;
    size_t index_ = 0;
    Annotation annotation_ = {};
    AnnotationSelection selection_before_ = {};
    AnnotationSelection selection_after_ = {};
};

class DeleteAnnotationCommand final : public ICommand {
  public:
    DeleteAnnotationCommand(AnnotationController *controller, size_t index,
                            Annotation annotation, AnnotationSelection selection_before,
                            AnnotationSelection selection_after);

    void Undo() override;
    void Redo() override;
    std::string_view Description() const override { return "Delete annotation"; }

  private:
    AnnotationController *controller_ = nullptr;
    size_t index_ = 0;
    Annotation annotation_ = {};
    AnnotationSelection selection_before_ = {};
    AnnotationSelection selection_after_ = {};
};

class UpdateAnnotationCommand final : public ICommand {
  public:
    UpdateAnnotationCommand(AnnotationController *controller, size_t index,
                            Annotation annotation_before, Annotation annotation_after,
                            AnnotationSelection selection_before,
                            AnnotationSelection selection_after,
                            std::string_view description);

    void Undo() override;
    void Redo() override;
    std::string_view Description() const override { return description_; }

  private:
    AnnotationController *controller_ = nullptr;
    size_t index_ = 0;
    Annotation annotation_before_ = {};
    Annotation annotation_after_ = {};
    AnnotationSelection selection_before_ = {};
    AnnotationSelection selection_after_ = {};
    std::string_view description_ = {};
};

struct AnnotationUpdateEntry final {
    size_t index = 0;
    Annotation before = {};
    Annotation after = {};
};

class EditAnnotationsCommand final : public ICommand {
  public:
    EditAnnotationsCommand(AnnotationController *controller,
                           std::vector<AnnotationUpdateEntry> primary_updates,
                           std::vector<AnnotationUpdateEntry> reactive_updates,
                           AnnotationSelection selection_before,
                           AnnotationSelection selection_after,
                           std::string_view description, uint64_t coalesce_id = 0);

    void Undo() override;
    void Redo() override;
    [[nodiscard]] bool Try_merge(ICommand &newer) override;
    std::string_view Description() const override { return description_; }

  private:
    AnnotationController *controller_ = nullptr;
    std::vector<AnnotationUpdateEntry> primary_updates_ = {};
    std::vector<AnnotationUpdateEntry> reactive_updates_ = {};
    AnnotationSelection selection_before_ = {};
    AnnotationSelection selection_after_ = {};
    std::string_view description_ = {};
    uint64_t coalesce_id_ = 0;
};

class AddBubbleAnnotationCommand final : public ICommand {
  public:
    AddBubbleAnnotationCommand(AnnotationController *controller, size_t index,
                               Annotation annotation,
                               AnnotationSelection selection_before,
                               AnnotationSelection selection_after);

    void Undo() override;
    void Redo() override;
    std::string_view Description() const override { return "Add bubble annotation"; }

  private:
    AnnotationController *controller_ = nullptr;
    size_t index_ = 0;
    Annotation annotation_ = {};
    AnnotationSelection selection_before_ = {};
    AnnotationSelection selection_after_ = {};
};

} // namespace greenflame::core
