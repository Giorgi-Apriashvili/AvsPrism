#pragma once

#include "avs/AvsClip.h"
#include "avs/FrameBuffer.h"

#include <QWidget>

#include <memory>
#include <optional>

class QLabel;
class QTreeWidget;

namespace avsprism::ui {

class InspectorPanel final : public QWidget {
    Q_OBJECT

public:
    explicit InspectorPanel(QWidget* parent = nullptr);

    void setClipInfo(const std::optional<avs::ClipInfo>& info);
    void setFrame(const std::shared_ptr<const avs::FrameBuffer>& frame);
    void setPixelProbe(int x, int y, const avs::PixelSample& sample,
                       const avs::PixelFormatInfo& fmt);
    void clearPixelProbe();

private:
    QTreeWidget* clip_tree_ = nullptr;
    QLabel* probe_label_ = nullptr;
    QTreeWidget* props_tree_ = nullptr;
};

}  // namespace avsprism::ui
