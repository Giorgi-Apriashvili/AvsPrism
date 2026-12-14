#pragma once

#include "engine/BookmarkManager.h"
#include "render/GpuScopes.h"

#include <QWidget>

class QComboBox;
class QLabel;
class QListWidget;
class QSpinBox;

namespace avsprism::ui {

class CropTrimPanel final : public QWidget {
    Q_OBJECT

public:
    explicit CropTrimPanel(QWidget* parent = nullptr);

    void setFrameContext(int frame_width, int frame_height, int total_frames, double fps);
    void setCurrentFrame(int frame) noexcept { current_frame_ = frame; }
    void applyAutocropRect(const render::AutocropRect& rect);

    void toggleBookmarkAtCurrent();
    void jumpNextBookmark();
    void jumpPrevBookmark();
    void addTrimRangeAndRefresh(int start_frame, int end_frame);

    [[nodiscard]] engine::BookmarkManager& bookmarkManager() noexcept { return mgr_; }

signals:
    void insertSnippetRequested(const QString& snippet);
    void seekRequested(int frame);
    void gpuAutocropRequested(int mod_align);
    void openCropEditorRequested();
    void openAudioTrimRequested();
    void timelineMarkersChanged(const std::vector<int>& bookmarks,
                                const std::vector<avsprism::engine::TrimRange>& trims);

private:
    void updateCropReadout();
    void refreshListsAndEmit();
    void exportBookmarksDialog();
    void importBookmarksDialog();

    engine::BookmarkManager mgr_;
    int frame_w_ = 0;
    int frame_h_ = 0;
    int total_frames_ = 0;
    double fps_ = 24.0;
    int current_frame_ = 0;
    int pending_trim_start_ = 0;

    QSpinBox* crop_left_ = nullptr;
    QSpinBox* crop_top_ = nullptr;
    QSpinBox* crop_right_ = nullptr;
    QSpinBox* crop_bottom_ = nullptr;
    QComboBox* crop_mod_ = nullptr;
    QLabel* crop_result_ = nullptr;

    QLabel* trim_mark_label_ = nullptr;
    QListWidget* trim_list_ = nullptr;
    QListWidget* bookmark_list_ = nullptr;
};

}  // namespace avsprism::ui
