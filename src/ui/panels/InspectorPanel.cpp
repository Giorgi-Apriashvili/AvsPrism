#include "ui/panels/InspectorPanel.h"

#include <QFont>
#include <QHeaderView>
#include <QLabel>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <cmath>
#include <numeric>

namespace avsprism::ui {

namespace {

QString annotateStandardProp(const std::string& key, const avs::FramePropertyValue& val) {
    const QString base = QString::fromStdString(val.formatDisplay());
    if (val.kind != avs::FramePropertyValue::Kind::Int || val.ints.empty()) {
        return base;
    }
    const auto v = val.ints[0];
    if (key == "_Matrix") {
        switch (v) {
            case 0: return QStringLiteral("0 (RGB)");
            case 1: return QStringLiteral("1 (BT.709)");
            case 4: return QStringLiteral("4 (FCC)");
            case 5: return QStringLiteral("5 (BT.470BG / 601)");
            case 6: return QStringLiteral("6 (SMPTE 170M / 601)");
            case 8: return QStringLiteral("8 (YCgCo)");
            case 9: return QStringLiteral("9 (BT.2020 NCL)");
            case 10: return QStringLiteral("10 (BT.2020 CL)");
            default: break;
        }
    } else if (key == "_ColorRange") {
        return v == 0 ? QStringLiteral("0 (Full / PC)") : QStringLiteral("1 (Limited / TV)");
    } else if (key == "_Transfer") {
        switch (v) {
            case 1: return QStringLiteral("1 (BT.709)");
            case 13: return QStringLiteral("13 (sRGB)");
            case 14: return QStringLiteral("14 (BT.2020 10-bit)");
            case 15: return QStringLiteral("15 (BT.2020 12-bit)");
            case 16: return QStringLiteral("16 (ST.2084 PQ / HDR10)");
            case 18: return QStringLiteral("18 (ARIB STD-B67 HLG)");
            default: break;
        }
    } else if (key == "_FieldBased") {
        switch (v) {
            case 0: return QStringLiteral("0 (Progressive)");
            case 1: return QStringLiteral("1 (BFF)");
            case 2: return QStringLiteral("2 (TFF)");
            default: break;
        }
    } else if (key == "_ChromaLocation") {
        switch (v) {
            case 0: return QStringLiteral("0 (Left / MPEG2)");
            case 1: return QStringLiteral("1 (Center / MPEG1)");
            case 2: return QStringLiteral("2 (Top-Left / UHD)");
            default: break;
        }
    }
    return base;
}

void addPropRow(QTreeWidget* tree, const QString& key, const QString& value) {
    auto* item = new QTreeWidgetItem(tree);
    item->setText(0, key);
    item->setText(1, value);
}

}  // namespace

InspectorPanel::InspectorPanel(QWidget* parent) : QWidget(parent) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(6, 6, 6, 6);
    root->setSpacing(6);

    auto* lbl_clip = new QLabel(QStringLiteral("Clip Info"), this);
    lbl_clip->setStyleSheet(QStringLiteral("font-weight: 600; color: #4cc2ff;"));
    root->addWidget(lbl_clip);

    clip_tree_ = new QTreeWidget(this);
    clip_tree_->setRootIsDecorated(false);
    clip_tree_->setAlternatingRowColors(true);
    clip_tree_->setHeaderLabels({QStringLiteral("Field"), QStringLiteral("Value")});
    clip_tree_->header()->setStretchLastSection(true);
    clip_tree_->setColumnWidth(0, 108);
    clip_tree_->setMaximumHeight(165);
    root->addWidget(clip_tree_);

    auto* lbl_probe = new QLabel(QStringLiteral("Pixel Probe"), this);
    lbl_probe->setStyleSheet(QStringLiteral("font-weight: 600; color: #4cc2ff;"));
    root->addWidget(lbl_probe);

    probe_label_ = new QLabel(QStringLiteral("Hover over video to inspect native pixel values"), this);
    probe_label_->setWordWrap(true);
    probe_label_->setFont(QFont(QStringLiteral("Cascadia Code"), 9));
    probe_label_->setStyleSheet(QStringLiteral("padding: 4px;"));
    root->addWidget(probe_label_);

    auto* lbl_props = new QLabel(QStringLiteral("Frame Properties (v9-v14)"), this);
    lbl_props->setStyleSheet(QStringLiteral("font-weight: 600; color: #4cc2ff;"));
    root->addWidget(lbl_props);

    props_tree_ = new QTreeWidget(this);
    props_tree_->setRootIsDecorated(false);
    props_tree_->setAlternatingRowColors(true);
    props_tree_->setHeaderLabels({QStringLiteral("Property"), QStringLiteral("Value")});
    props_tree_->header()->setStretchLastSection(true);
    props_tree_->setColumnWidth(0, 130);
    root->addWidget(props_tree_, 1);
}

void InspectorPanel::setClipInfo(const std::optional<avs::ClipInfo>& info) {
    clip_tree_->clear();
    if (!info.has_value()) {
        addPropRow(clip_tree_, QStringLiteral("Status"), QStringLiteral("No active clip"));
        return;
    }
    const auto& ci = *info;
    const int g = std::gcd(std::max(1, ci.width), std::max(1, ci.height));
    addPropRow(clip_tree_, QStringLiteral("Resolution"),
               QStringLiteral("%1 x %2 (%3:%4)")
                   .arg(ci.width)
                   .arg(ci.height)
                   .arg(ci.width / g)
                   .arg(ci.height / g));
    addPropRow(clip_tree_, QStringLiteral("Pixel Format"),
               QStringLiteral("%1 (%2-bit)")
                   .arg(QString::fromUtf8(ci.format.name.data(),
                                          static_cast<qsizetype>(ci.format.name.size())))
                   .arg(ci.format.bits_per_component));
    addPropRow(clip_tree_, QStringLiteral("Frame Rate"),
               QStringLiteral("%1 fps (%2/%3)")
                   .arg(ci.fps(), 0, 'f', 3)
                   .arg(ci.fps_num)
                   .arg(ci.fps_den));
    addPropRow(clip_tree_, QStringLiteral("Frames"),
               QStringLiteral("%1 (%2 s)")
                   .arg(ci.num_frames)
                   .arg(ci.durationSeconds(), 0, 'f', 2));
    addPropRow(clip_tree_, QStringLiteral("Scan Order"),
               ci.is_field_based ? (ci.is_tff ? QStringLiteral("Interlaced (TFF)")
                                              : QStringLiteral("Interlaced (BFF)"))
                                 : QStringLiteral("Progressive"));
    addPropRow(clip_tree_, QStringLiteral("Audio"),
               ci.has_audio ? QStringLiteral("%1 Hz, %2 ch (%3 samples)")
                                  .arg(ci.audio_sample_rate)
                                  .arg(ci.audio_channels)
                                  .arg(ci.num_audio_samples)
                            : QStringLiteral("None"));
}

void InspectorPanel::setFrame(const std::shared_ptr<const avs::FrameBuffer>& frame) {
    props_tree_->clear();
    if (!frame) {
        return;
    }
    addPropRow(props_tree_, QStringLiteral("Frame #"), QString::number(frame->frame_number));
    for (const auto& [k, v] : frame->properties.entries) {
        addPropRow(props_tree_, QString::fromStdString(k), annotateStandardProp(k, v));
    }
}

void InspectorPanel::setPixelProbe(int x, int y, const avs::PixelSample& s,
                                   const avs::PixelFormatInfo& fmt) {
    if (!s.valid) {
        clearPixelProbe();
        return;
    }
    const char* names = (fmt.family == avs::ColorFamily::Rgb) ? "RGBA" : "YUVA";
    const double max_v =
        s.is_float ? 1.0 : static_cast<double>((1U << fmt.bits_per_component) - 1U);

    QString out = QStringLiteral("Pos: (%1, %2)\n").arg(x).arg(y);
    for (int i = 0; i < s.component_count; ++i) {
        const auto idx = static_cast<std::size_t>(i);
        if (s.is_float) {
            out += QStringLiteral("%1: %2  ").arg(QLatin1Char(names[i])).arg(s.float_values[idx], 0, 'f', 5);
        } else {
            const double norm = (max_v > 0.0) ? (static_cast<double>(s.int_values[idx]) / max_v) : 0.0;
            out += QStringLiteral("%1: %2 (%3)  ")
                       .arg(QLatin1Char(names[i]))
                       .arg(s.int_values[idx])
                       .arg(norm, 0, 'f', 3);
        }
    }
    probe_label_->setText(out.trimmed());
}

void InspectorPanel::clearPixelProbe() {
    probe_label_->setText(QStringLiteral("Hover over video to inspect native pixel values"));
}

}  // namespace avsprism::ui
