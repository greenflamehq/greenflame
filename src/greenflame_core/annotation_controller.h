#pragma once

#include "greenflame_core/annotation_edit_interaction.h"
#include "greenflame_core/annotation_tool_registry.h"
#include "greenflame_core/command.h"
#include "greenflame_core/freehand_smoothing.h"
#include "greenflame_core/obfuscate_raster.h"
#include "greenflame_core/text_edit_controller.h"

namespace greenflame::core {

class UndoStack;

class IObfuscateSourceProvider {
  public:
    IObfuscateSourceProvider() = default;
    IObfuscateSourceProvider(IObfuscateSourceProvider const &) = default;
    IObfuscateSourceProvider &operator=(IObfuscateSourceProvider const &) = default;
    IObfuscateSourceProvider(IObfuscateSourceProvider &&) = default;
    IObfuscateSourceProvider &operator=(IObfuscateSourceProvider &&) = default;
    virtual ~IObfuscateSourceProvider() = default;

    [[nodiscard]] virtual std::optional<BgraBitmap>
    Build_composited_source(RectPx bounds,
                            std::span<const Annotation> lower_annotations) = 0;
};

// Indices of the obfuscates an edit preview changes, ascending: the edited obfuscates,
// every obfuscate above an edited annotation whose old or new visual bounds touch it,
// and, closed upward, every obfuscate above one of those that touches it (its source
// holds the lower one's new raster). Obfuscates below every edit keep their source.
[[nodiscard]] std::vector<size_t>
Obfuscate_preview_indices(std::span<const Annotation> annotations,
                          std::span<const AnnotationEditPreview> previews);

// Indices in after, ascending, of the obfuscates whose raster may differ from a fresh
// build once the document went from before to after (same source, every raster in
// before current). Annotations match by id. An obfuscate is taken when before lacks
// it; when it changed and changed_obfuscates_are_stale (undo and redo restore
// recorded rasters; false when the caller has just built every obfuscate it changed);
// when a changed annotation touches it from below (its old bounds if it was below it
// before, its new bounds if it is below it after); or when an obfuscate taken below
// it touches it (its source holds that one's raster). If the annotations both hold
// are in another order, every obfuscate is taken.
[[nodiscard]] std::vector<size_t>
Obfuscates_to_rebuild(std::span<const Annotation> before,
                      std::span<const Annotation> after,
                      bool changed_obfuscates_are_stale);

// The obfuscate annotation with its raster rebuilt from its source: the capture under
// its bounds with lower_annotations composited in z-order. nullopt when annotation is
// not an obfuscate, its bounds are empty, or the source cannot be built.
[[nodiscard]] std::optional<Annotation>
Rebuild_obfuscate_from_source(Annotation annotation,
                              std::span<const Annotation> lower_annotations,
                              IObfuscateSourceProvider &source_provider);

class AnnotationController final : public IAnnotationToolHost,
                                   public IAnnotationEditInteractionHost {
  public:
    AnnotationController();
    AnnotationController(AnnotationController const &) = delete;
    AnnotationController &operator=(AnnotationController const &) = delete;
    AnnotationController(AnnotationController &&) = delete;
    AnnotationController &operator=(AnnotationController &&) = delete;

    void Reset_for_session();

    [[nodiscard]] std::optional<AnnotationToolId> Active_tool() const noexcept {
        return active_tool_;
    }
    [[nodiscard]] bool Has_active_tool() const noexcept {
        return active_tool_.has_value();
    }
    [[nodiscard]] bool Toggle_tool(AnnotationToolId id);
    [[nodiscard]] bool Select_line_arrow_preset(LineArrowMode mode);
    [[nodiscard]] bool Cycle_line_arrow_mode();
    [[nodiscard]] LineArrowMode Line_arrow_mode() const noexcept {
        return line_arrow_mode_;
    }
    [[nodiscard]] bool Set_line_arrow_mode(LineArrowMode mode) noexcept;
    [[nodiscard]] bool Rect_filled() const noexcept { return rect_filled_; }
    [[nodiscard]] bool Set_rect_filled(bool filled) noexcept;
    [[nodiscard]] bool Ellipse_filled() const noexcept { return ellipse_filled_; }
    [[nodiscard]] bool Set_ellipse_filled(bool filled) noexcept;
    [[nodiscard]] bool Toggle_tool_by_hotkey(wchar_t hotkey, bool shift = false);
    [[nodiscard]] std::vector<AnnotationToolbarButtonView>
    Build_toolbar_button_views() const;
    [[nodiscard]] std::optional<AnnotationToolId>
    Tool_id_from_hotkey(wchar_t hotkey, bool shift = false) const;
    [[nodiscard]] int32_t Tool_size_step(AnnotationToolId tool) const noexcept;
    [[nodiscard]] int32_t Tool_physical_size(AnnotationToolId tool) const noexcept;
    [[nodiscard]] bool Set_tool_size_step(AnnotationToolId tool, int32_t step) noexcept;
    [[nodiscard]] COLORREF Annotation_color() const noexcept {
        return Active_tool() == AnnotationToolId::Highlighter ? highlighter_style_.color
                                                              : freehand_style_.color;
    }
    [[nodiscard]] bool Set_annotation_color(COLORREF color) noexcept;
    [[nodiscard]] COLORREF Brush_annotation_color() const noexcept {
        return freehand_style_.color;
    }
    [[nodiscard]] bool Set_brush_annotation_color(COLORREF color) noexcept;
    [[nodiscard]] FreehandSmoothingMode Brush_smoothing_mode() const noexcept {
        return freehand_smoothing_mode_;
    }
    [[nodiscard]] bool Set_brush_smoothing_mode(FreehandSmoothingMode mode) noexcept;
    [[nodiscard]] COLORREF Highlighter_color() const noexcept {
        return highlighter_style_.color;
    }
    [[nodiscard]] bool Set_highlighter_color(COLORREF color) noexcept;
    [[nodiscard]] FreehandSmoothingMode Highlighter_smoothing_mode() const noexcept {
        return highlighter_smoothing_mode_;
    }
    [[nodiscard]] bool
    Set_highlighter_smoothing_mode(FreehandSmoothingMode mode) noexcept;
    [[nodiscard]] int32_t Highlighter_opacity_percent() const noexcept {
        return highlighter_style_.opacity_percent;
    }
    [[nodiscard]] bool
    Set_highlighter_opacity_percent(int32_t opacity_percent) noexcept;

    [[nodiscard]] std::span<const Annotation> Annotations() const noexcept {
        return document_.annotations;
    }
    [[nodiscard]] Annotation const *Draft_annotation() const noexcept;
    [[nodiscard]] std::span<const PointPx> Draft_freehand_points() const noexcept;
    [[nodiscard]] std::optional<StrokeStyle> Draft_freehand_style() const noexcept;
    [[nodiscard]] FreehandSmoothingMode Draft_freehand_smoothing_mode() const noexcept;
    [[nodiscard]] std::optional<uint64_t> Selected_annotation_id() const noexcept {
        return document_.selected_annotation_ids.size() == 1
                   ? std::optional<uint64_t>{document_.selected_annotation_ids.front()}
                   : std::nullopt;
    }
    [[nodiscard]] std::span<const uint64_t> Selected_annotation_ids() const noexcept {
        return document_.selected_annotation_ids;
    }
    [[nodiscard]] size_t Selected_annotation_count() const noexcept {
        return document_.selected_annotation_ids.size();
    }
    [[nodiscard]] bool Has_selected_annotations() const noexcept {
        return !document_.selected_annotation_ids.empty();
    }
    [[nodiscard]] Annotation const *Selected_annotation() const noexcept;
    [[nodiscard]] std::optional<RectPx> Selected_annotation_bounds() const noexcept;
    [[nodiscard]] std::optional<AnnotationEditTarget>
    Annotation_edit_target_at(PointPx cursor) const noexcept;
    // The selection's handles and body only; no scan of the other annotations.
    [[nodiscard]] std::optional<AnnotationEditTarget>
    Selected_annotation_edit_target_at(PointPx cursor) const noexcept;
    [[nodiscard]] bool Has_active_tool_gesture() const noexcept;
    [[nodiscard]] bool Has_active_edit_interaction() const noexcept;
    [[nodiscard]] bool Has_active_gesture() const noexcept;
    void Set_text_layout_engine(ITextLayoutEngine *engine) noexcept;
    void Set_spell_check_service(ISpellCheckService *service) noexcept;
    void Set_obfuscate_source_provider(IObfuscateSourceProvider *provider) noexcept;
    [[nodiscard]] bool Has_active_text_edit() const noexcept;
    [[nodiscard]] TextEditController *Active_text_edit() noexcept;
    [[nodiscard]] TextEditController const *Active_text_edit() const noexcept;
    void Begin_text_draft(PointPx origin);
    [[nodiscard]] bool Begin_text_edit_on_annotation(uint64_t annotation_id,
                                                     PointPx cursor);
    void Commit_text_annotation(UndoStack &undo_stack, TextAnnotation annotation);
    void Commit_text_edit_annotation(UndoStack &undo_stack, TextAnnotation annotation);
    void Cancel_text_draft();
    [[nodiscard]] std::optional<uint64_t> Editing_annotation_id() const noexcept;
    [[nodiscard]] int32_t Text_point_size() const noexcept;
    [[nodiscard]] TextFontChoice Text_current_font() const noexcept;
    void Set_text_current_font(TextFontChoice choice) noexcept;
    [[nodiscard]] std::wstring_view Text_current_font_family() const noexcept {
        return text_current_font_family_;
    }
    void Set_text_current_font_family(std::wstring_view font_family);
    [[nodiscard]] TextFontChoice Bubble_current_font() const noexcept;
    void Set_bubble_current_font(TextFontChoice choice) noexcept;
    [[nodiscard]] std::wstring_view Bubble_current_font_family() const noexcept {
        return bubble_current_font_family_;
    }
    void Set_bubble_current_font_family(std::wstring_view font_family);
    [[nodiscard]] bool Set_active_text_draft_color(COLORREF color);
    [[nodiscard]] bool Set_active_text_draft_font(TextFontChoice choice);
    [[nodiscard]] bool Set_active_text_draft_font_family(std::wstring_view font_family);
    [[nodiscard]] std::optional<int32_t>
    Adjust_active_text_draft_size(int32_t delta_steps);
    [[nodiscard]] bool Toggle_active_text_draft_style(TextStyleToggle which);
    [[nodiscard]] bool Has_annotations() const noexcept {
        return !document_.annotations.empty();
    }
    [[nodiscard]] bool Is_annotation_dragging() const noexcept {
        return active_edit_interaction_ != nullptr &&
               active_edit_interaction_->Is_move_drag();
    }
    [[nodiscard]] std::optional<AnnotationEditHandleKind>
    Active_annotation_edit_handle() const noexcept;
    [[nodiscard]] std::optional<size_t>
    Active_line_control_point_index() const noexcept;
    [[nodiscard]] std::optional<AnnotationEditPreview>
    Active_annotation_edit_preview() const noexcept;
    [[nodiscard]] std::span<const AnnotationEditPreview>
    Active_annotation_edit_previews() const noexcept;
    [[nodiscard]] std::vector<size_t> Active_obfuscate_preview_indices() const;

    [[nodiscard]] bool Straighten_highlighter_stroke() noexcept;

    [[nodiscard]] bool On_primary_press(PointPx cursor);
    [[nodiscard]] bool On_pointer_move(PointPx cursor, bool primary_down = false);
    [[nodiscard]] bool On_primary_release(UndoStack &undo_stack);
    // True when an edit release, new obfuscate, delete, text re-edit commit,
    // Recompute_obfuscates (Ctrl+K, window-to-region) or
    // Recompute_obfuscates_changed_since (undo, redo) could not build an obfuscate. A
    // commit leaves the document as it was with nothing on the undo stack; a failed
    // recompute may leave earlier obfuscates rebuilt, and after undo/redo the step
    // stays applied. The overlay must close.
    [[nodiscard]] bool Obfuscate_rebuild_failed() const noexcept {
        return obfuscate_rebuild_failed_;
    }
    // Rebuilds every obfuscate's raster from the current source, in z-order, as a
    // commit does: after the source capture changed (Ctrl+K, window-to-region).
    // False, with Obfuscate_rebuild_failed() set, when one cannot be rebuilt; the
    // overlay must then close.
    [[nodiscard]] bool Recompute_obfuscates();
    // Rebuilds, in z-order, the obfuscates Obfuscates_to_rebuild(before, annotations,
    // true) names: after undo or redo, given the annotations before the step. Same
    // failure contract as Recompute_obfuscates.
    [[nodiscard]] bool
    Recompute_obfuscates_changed_since(std::span<const Annotation> before);
    // Counts successful Recompute_obfuscates calls. A step that ran one (a selection
    // undo that switched the source) needs no second pass.
    [[nodiscard]] uint64_t Full_obfuscate_recompute_count() const noexcept {
        return full_obfuscate_recompute_count_;
    }
    [[nodiscard]] bool On_cancel();
    [[nodiscard]] bool Delete_selected_annotation(UndoStack &undo_stack);
    [[nodiscard]] bool Can_edit_selected_annotation() const noexcept;
    [[nodiscard]] std::optional<int32_t> Selected_annotation_size_step() const noexcept;
    void Break_style_edit_coalescing() noexcept;
    [[nodiscard]] bool Apply_style_mutation_to_annotations(
        UndoStack &undo_stack, std::span<const uint64_t> target_ids,
        SelectedAnnotationStyleMutation const &mutation);
    void Clear_annotations() noexcept;
    void Reset_for_selection_mode() noexcept;

    // Tool-support API
    [[nodiscard]] std::optional<uint64_t>
    Annotation_id_at(PointPx cursor) const noexcept;
    [[nodiscard]] bool
    Set_selected_annotation(std::optional<uint64_t> selected_annotation_id) noexcept;
    [[nodiscard]] bool Set_selected_annotations(
        std::span<const uint64_t> selected_annotation_ids) noexcept;
    [[nodiscard]] bool Toggle_selected_annotation(uint64_t annotation_id) noexcept;
    [[nodiscard]] bool Add_selected_annotations(
        std::span<const uint64_t> selected_annotation_ids) noexcept;
    [[nodiscard]] bool Select_topmost_annotation(PointPx cursor);
    [[nodiscard]] bool Begin_annotation_edit(AnnotationEditTarget target,
                                             PointPx cursor);
    [[nodiscard]] bool Begin_line_control_point_insert(uint64_t annotation_id,
                                                       size_t insert_index,
                                                       PointPx initial_point,
                                                       PointPx press_cursor);
    [[nodiscard]] bool Insert_line_control_point(UndoStack &undo_stack,
                                                 uint64_t annotation_id,
                                                 size_t insert_index, PointPx point);
    [[nodiscard]] bool Remove_line_control_point(UndoStack &undo_stack,
                                                 uint64_t annotation_id,
                                                 size_t control_point_index);
    [[nodiscard]] AnnotationSelection
    Annotation_ids_intersecting_selection_rect(RectPx selection_rect) const noexcept;

    void
    Update_annotation_at(size_t index, Annotation annotation,
                         std::span<const uint64_t> selected_annotation_ids) override;
    void Update_annotations_batch(
        std::span<const AnnotationBatchUpdate> updates,
        std::span<const uint64_t> selected_annotation_ids) override;
    void Update_annotation_at(size_t index, Annotation annotation,
                              std::optional<uint64_t> selected_annotation_id);
    void Insert_annotation_at(size_t index, Annotation annotation,
                              std::span<const uint64_t> selected_annotation_ids);
    void Insert_annotation_at(size_t index, Annotation annotation,
                              std::optional<uint64_t> selected_annotation_id);
    void Erase_annotation_at(size_t index,
                             std::span<const uint64_t> selected_annotation_ids);
    void Erase_annotation_at(size_t index,
                             std::optional<uint64_t> selected_annotation_id);

    // Called by AddBubbleAnnotationCommand on Undo/Redo.
    [[nodiscard]] int32_t Current_bubble_counter() const noexcept {
        return bubble_counter_;
    }
    void Increment_bubble_counter() noexcept { ++bubble_counter_; }
    void Decrement_bubble_counter() noexcept {
        if (bubble_counter_ > 1) {
            --bubble_counter_;
        }
    }

  private:
    [[nodiscard]] StrokeStyle Current_stroke_style() const noexcept override;
    [[nodiscard]] LineArrowMode Current_line_arrow_mode() const noexcept override;
    [[nodiscard]] uint64_t Next_annotation_id() const noexcept override;
    [[nodiscard]] std::vector<PointPx>
    Smooth_points(std::span<const PointPx> points) const override;
    [[nodiscard]] int32_t Current_obfuscate_block_size() const noexcept override;
    [[nodiscard]] std::optional<Annotation>
    Build_bubble_annotation(PointPx cursor) const override;
    [[nodiscard]] std::optional<Annotation>
    Build_obfuscate_annotation(RectPx bounds) const override;
    void Commit_new_annotation(UndoStack &undo_stack, Annotation annotation) override;
    [[nodiscard]] Annotation const *Annotation_at(size_t index) const noexcept override;

    [[nodiscard]] IAnnotationTool *Active_tool_impl() noexcept;
    [[nodiscard]] IAnnotationTool const *Active_tool_impl() const noexcept;
    [[nodiscard]] std::optional<size_t> Selected_annotation_index() const noexcept;
    [[nodiscard]] AnnotationSelection Normalized_selection(
        std::span<const uint64_t> selected_annotation_ids) const noexcept;
    [[nodiscard]] std::optional<Annotation>
    Rebuild_obfuscate_annotation(std::span<const Annotation> annotations, size_t index,
                                 Annotation annotation) const;
    [[nodiscard]] FreehandSmoothingMode
    Current_freehand_smoothing_mode() const noexcept;
    // nullopt when an obfuscate could not be rebuilt.
    [[nodiscard]] std::optional<std::vector<std::unique_ptr<ICommand>>>
    Build_reactive_obfuscate_update_commands(
        std::vector<Annotation> const &before_annotations,
        std::vector<Annotation> after_annotations,
        AnnotationSelection const &selection_before,
        AnnotationSelection const &selection_after);
    void Push_annotation_command(
        UndoStack &undo_stack, std::unique_ptr<ICommand> primary_command,
        std::vector<std::unique_ptr<ICommand>> reactive_commands) const;
    void Push_annotation_commands(
        UndoStack &undo_stack, std::vector<std::unique_ptr<ICommand>> primary_commands,
        std::vector<std::unique_ptr<ICommand>> reactive_commands,
        std::string_view description = "Compound annotation change") const;
    [[nodiscard]] bool Commit_single_annotation_mutation(UndoStack &undo_stack,
                                                         size_t index,
                                                         Annotation annotation_after,
                                                         std::string_view description);

    AnnotationDocument document_ = {};
    AnnotationToolRegistry registry_ = {};
    FreehandSmoothingMode freehand_smoothing_mode_ = FreehandSmoothingMode::Smooth;
    FreehandSmoothingMode highlighter_smoothing_mode_ = FreehandSmoothingMode::Smooth;
    std::optional<AnnotationToolId> active_tool_ = std::nullopt;
    StrokeStyle freehand_style_ = {};
    StrokeStyle line_style_ = {};
    LineArrowMode line_arrow_mode_ = LineArrowMode::End;
    bool rect_filled_ = false;
    bool ellipse_filled_ = false;
    StrokeStyle rect_style_ = {};
    StrokeStyle ellipse_style_ = {};
    StrokeStyle highlighter_style_ = {};
    int32_t bubble_size_step_ = 10;
    int32_t text_size_step_ = 10;
    int32_t obfuscate_block_size_ = kObfuscateDefaultBlockSize;
    std::unique_ptr<IAnnotationEditInteraction> active_edit_interaction_ = {};
    ITextLayoutEngine *text_layout_engine_ = nullptr;
    ISpellCheckService *spell_check_service_ = nullptr;
    IObfuscateSourceProvider *obfuscate_source_provider_ = nullptr;
    // mutable: Build_obfuscate_annotation (const, a tool-host query) sets it too.
    mutable bool obfuscate_rebuild_failed_ = false;
    uint64_t full_obfuscate_recompute_count_ = 0;
    uint64_t active_style_coalesce_id_ = 0;
    uint64_t next_style_coalesce_id_ = 1;
    std::optional<TextEditController> text_edit_ctrl_ = std::nullopt;
    std::optional<uint64_t> editing_annotation_id_ = std::nullopt;
    TextFontChoice text_current_font_ = TextFontChoice::Sans;
    std::wstring text_current_font_family_ = {};
    int32_t bubble_counter_ = 1;
    TextFontChoice bubble_current_font_ = TextFontChoice::Sans;
    std::wstring bubble_current_font_family_ = {};
};

} // namespace greenflame::core
