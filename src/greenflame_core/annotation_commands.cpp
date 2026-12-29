#include "greenflame_core/annotation_commands.h"

#include "greenflame_core/annotation_controller.h"

namespace greenflame::core {

CompoundCommand::CompoundCommand(std::vector<std::unique_ptr<ICommand>> commands,
                                 std::string_view description)
    : commands_(std::move(commands)), description_(description) {}

void CompoundCommand::Undo() {
    for (size_t index = commands_.size(); index > 0; --index) {
        commands_[index - 1u]->Undo();
    }
}

void CompoundCommand::Redo() {
    for (auto &command : commands_) {
        command->Redo();
    }
}

AddAnnotationCommand::AddAnnotationCommand(AnnotationController *controller,
                                           size_t index, Annotation annotation,
                                           AnnotationSelection selection_before,
                                           AnnotationSelection selection_after)
    : controller_(controller), index_(index), annotation_(std::move(annotation)),
      selection_before_(std::move(selection_before)),
      selection_after_(std::move(selection_after)) {}

void AddAnnotationCommand::Undo() {
    if (controller_ != nullptr) {
        controller_->Erase_annotation_at(index_, selection_before_);
    }
}

void AddAnnotationCommand::Redo() {
    if (controller_ != nullptr) {
        controller_->Insert_annotation_at(index_, annotation_, selection_after_);
    }
}

DeleteAnnotationCommand::DeleteAnnotationCommand(AnnotationController *controller,
                                                 size_t index, Annotation annotation,
                                                 AnnotationSelection selection_before,
                                                 AnnotationSelection selection_after)
    : controller_(controller), index_(index), annotation_(std::move(annotation)),
      selection_before_(std::move(selection_before)),
      selection_after_(std::move(selection_after)) {}

void DeleteAnnotationCommand::Undo() {
    if (controller_ != nullptr) {
        controller_->Insert_annotation_at(index_, annotation_, selection_before_);
    }
}

void DeleteAnnotationCommand::Redo() {
    if (controller_ != nullptr) {
        controller_->Erase_annotation_at(index_, selection_after_);
    }
}

UpdateAnnotationCommand::UpdateAnnotationCommand(
    AnnotationController *controller, size_t index, Annotation annotation_before,
    Annotation annotation_after, AnnotationSelection selection_before,
    AnnotationSelection selection_after, std::string_view description)
    : controller_(controller), index_(index),
      annotation_before_(std::move(annotation_before)),
      annotation_after_(std::move(annotation_after)),
      selection_before_(std::move(selection_before)),
      selection_after_(std::move(selection_after)), description_(description) {}

void UpdateAnnotationCommand::Undo() {
    if (controller_ != nullptr) {
        controller_->Update_annotation_at(index_, annotation_before_,
                                          selection_before_);
    }
}

void UpdateAnnotationCommand::Redo() {
    if (controller_ != nullptr) {
        controller_->Update_annotation_at(index_, annotation_after_, selection_after_);
    }
}

EditAnnotationsCommand::EditAnnotationsCommand(
    AnnotationController *controller,
    std::vector<AnnotationUpdateEntry> primary_updates,
    std::vector<AnnotationUpdateEntry> reactive_updates,
    AnnotationSelection selection_before, AnnotationSelection selection_after,
    std::string_view description, uint64_t coalesce_id)
    : controller_(controller), primary_updates_(std::move(primary_updates)),
      reactive_updates_(std::move(reactive_updates)),
      selection_before_(std::move(selection_before)),
      selection_after_(std::move(selection_after)), description_(description),
      coalesce_id_(coalesce_id) {}

void EditAnnotationsCommand::Undo() {
    if (controller_ == nullptr) {
        return;
    }
    std::vector<AnnotationBatchUpdate> batch = {};
    batch.reserve(reactive_updates_.size() + primary_updates_.size());
    for (size_t i = reactive_updates_.size(); i > 0; --i) {
        AnnotationUpdateEntry const &entry = reactive_updates_[i - 1u];
        batch.push_back(AnnotationBatchUpdate{entry.index, entry.before});
    }
    for (size_t i = primary_updates_.size(); i > 0; --i) {
        AnnotationUpdateEntry const &entry = primary_updates_[i - 1u];
        batch.push_back(AnnotationBatchUpdate{entry.index, entry.before});
    }
    controller_->Update_annotations_batch(batch, selection_before_);
}

void EditAnnotationsCommand::Redo() {
    if (controller_ == nullptr) {
        return;
    }
    std::vector<AnnotationBatchUpdate> batch = {};
    batch.reserve(primary_updates_.size() + reactive_updates_.size());
    for (AnnotationUpdateEntry const &entry : primary_updates_) {
        batch.push_back(AnnotationBatchUpdate{entry.index, entry.after});
    }
    for (AnnotationUpdateEntry const &entry : reactive_updates_) {
        batch.push_back(AnnotationBatchUpdate{entry.index, entry.after});
    }
    controller_->Update_annotations_batch(batch, selection_after_);
}

bool EditAnnotationsCommand::Try_merge(ICommand &newer) {
    if (coalesce_id_ == 0) {
        return false;
    }
    auto *const other = dynamic_cast<EditAnnotationsCommand *>(&newer);
    if (other == nullptr || other->coalesce_id_ != coalesce_id_ ||
        other->controller_ != controller_ ||
        other->primary_updates_.size() != primary_updates_.size()) {
        return false;
    }
    for (size_t i = 0; i < primary_updates_.size(); ++i) {
        if (primary_updates_[i].index != other->primary_updates_[i].index) {
            return false;
        }
    }
    for (size_t i = 0; i < primary_updates_.size(); ++i) {
        primary_updates_[i].after = std::move(other->primary_updates_[i].after);
    }
    for (AnnotationUpdateEntry &reactive : other->reactive_updates_) {
        auto const it = std::ranges::find_if(
            reactive_updates_, [&](AnnotationUpdateEntry const &existing) {
                return existing.index == reactive.index;
            });
        if (it != reactive_updates_.end()) {
            it->after = std::move(reactive.after);
        } else {
            reactive_updates_.push_back(std::move(reactive));
        }
    }
    selection_after_ = std::move(other->selection_after_);
    return true;
}

AddBubbleAnnotationCommand::AddBubbleAnnotationCommand(
    AnnotationController *controller, size_t index, Annotation annotation,
    AnnotationSelection selection_before, AnnotationSelection selection_after)
    : controller_(controller), index_(index), annotation_(std::move(annotation)),
      selection_before_(std::move(selection_before)),
      selection_after_(std::move(selection_after)) {}

void AddBubbleAnnotationCommand::Undo() {
    if (controller_ != nullptr) {
        controller_->Erase_annotation_at(index_, selection_before_);
        controller_->Decrement_bubble_counter();
    }
}

void AddBubbleAnnotationCommand::Redo() {
    if (controller_ != nullptr) {
        controller_->Insert_annotation_at(index_, annotation_, selection_after_);
        controller_->Increment_bubble_counter();
    }
}

} // namespace greenflame::core
