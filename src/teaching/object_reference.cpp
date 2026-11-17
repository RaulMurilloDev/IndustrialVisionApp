#include "industrialvision/teaching/object_reference.hpp"

#include <algorithm>
#include <cstdlib>

#include <QCryptographicHash>
#include <QRegularExpression>

#include "industrialvision/teaching/roi_geometry.hpp"

namespace industrialvision::teaching {

QString validateObjectName(const QString& name) {
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty()) {
        return QStringLiteral("Enter a name.");
    }
    if (trimmed != name) {
        return QStringLiteral("The name must not start or end with spaces.");
    }
    if (trimmed.size() > kMaximumObjectNameLength) {
        return QStringLiteral("The name is limited to %1 characters.").arg(kMaximumObjectNameLength);
    }
    static const QRegularExpression allowed(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9_. -]*$"));
    if (!allowed.match(trimmed).hasMatch()) {
        return QStringLiteral("Use letters, digits, space, '_', '-' or '.' and start with a letter or digit.");
    }
    return {};
}

const ObjectState* findState(const ObjectDefinition& definition, const QString& state_id) {
    const auto found = std::find_if(definition.states.begin(), definition.states.end(),
                                    [&](const ObjectState& state) { return state.id == state_id; });
    return found == definition.states.end() ? nullptr : &*found;
}

int stateExampleCount(const ObjectDefinition& definition) {
    int count = 0;
    for (const ObjectState& state : definition.states) {
        count += static_cast<int>(state.examples.size());
    }
    return count;
}

int populatedStateCount(const ObjectDefinition& definition) {
    return static_cast<int>(std::count_if(definition.states.begin(), definition.states.end(),
                                          [](const ObjectState& state) { return !state.examples.empty(); }));
}

QString pixelHash(const cv::Mat& bgr) {
    if (bgr.empty() || bgr.type() != CV_8UC3) {
        return {};
    }
    const cv::Mat contiguous = bgr.isContinuous() ? bgr : bgr.clone();
    const int dimensions[2] = {contiguous.cols, contiguous.rows};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(QByteArrayView(reinterpret_cast<const char*>(dimensions), sizeof(dimensions)));
    hash.addData(QByteArrayView(reinterpret_cast<const char*>(contiguous.data),
                                static_cast<qsizetype>(contiguous.total() * contiguous.elemSize())));
    return QString::fromLatin1(hash.result().toHex());
}

bool isTeachingImage(const ObjectDefinition& definition, const cv::Mat& scene_bgr) {
    const QString hash = pixelHash(scene_bgr);
    if (hash.isEmpty()) {
        return false;
    }
    for (const ReferenceExample& reference : definition.references) {
        if (reference.source_hash == hash) {
            return true;
        }
    }
    for (const ObjectState& state : definition.states) {
        for (const StateExample& example : state.examples) {
            if (example.source_hash == hash) {
                return true;
            }
        }
    }
    return false;
}

ReferenceDraftResult makeReferenceDraft(const cv::Mat& source_bgr, const QRect& roi,
                                        const RecognitionConfig& recognition) {
    ReferenceDraftResult result;
    if (source_bgr.empty() || source_bgr.type() != CV_8UC3) {
        result.error = QStringLiteral("The source image must be a non-empty 8-bit BGR image.");
        return result;
    }
    const RoiValidation validation = validateRoi(roi, QSize(source_bgr.cols, source_bgr.rows));
    if (validation != RoiValidation::Ok) {
        result.error = describeRoiValidation(validation);
        return result;
    }
    result.draft.source = source_bgr.clone();
    result.draft.roi = toCvRect(roi);
    result.draft.crop = result.draft.source(result.draft.roi).clone();
    if (const std::string template_error = checkTemplate(result.draft.crop, recognition);
        !template_error.empty()) {
        result.error = QString::fromStdString(template_error);
        return result;
    }
    result.ok = true;
    return result;
}

QString validateStateExampleGeometry(const ObjectDefinition& definition, const QRect& object_roi,
                                     const QRect& state_roi) {
    if (state_roi.width() < kMinimumStateRoiSize || state_roi.height() < kMinimumStateRoiSize) {
        return QStringLiteral("The State ROI is too small (minimum %1×%1 px).").arg(kMinimumStateRoiSize);
    }
    if (!object_roi.contains(state_roi)) {
        return QStringLiteral("The State ROI must lie completely inside the object ROI.");
    }
    if (!definition.has_state_roi) {
        return {};
    }
    const QRect defined = toQRect(definition.state_roi);
    const QRect relative = relativeToObject(state_roi, object_roi);
    if (relative.size() != defined.size()) {
        return QStringLiteral("The State ROI must be %1×%2 px like the object's defined State ROI "
                              "(drag it to move instead of resizing, or reset the State ROI).")
            .arg(defined.width())
            .arg(defined.height());
    }
    const int tolerance = definition.state.search_margin_px;
    if (std::abs(relative.x() - defined.x()) > tolerance || std::abs(relative.y() - defined.y()) > tolerance) {
        return QStringLiteral("The State ROI lies %1,%2 px from the defined State ROI position; the allowed "
                              "tolerance is ±%3 px. Redraw the object ROI the same way as for the other "
                              "examples, or reset the State ROI.")
            .arg(relative.x() - defined.x())
            .arg(relative.y() - defined.y())
            .arg(tolerance);
    }
    return {};
}

StateExampleDraftResult makeStateExampleDraft(const ObjectDefinition& definition, const cv::Mat& source_bgr,
                                              const QRect& object_roi, const QRect& state_roi) {
    StateExampleDraftResult result;
    if (source_bgr.empty() || source_bgr.type() != CV_8UC3) {
        result.error = QStringLiteral("The source image must be a non-empty 8-bit BGR image.");
        return result;
    }
    const QSize image_size(source_bgr.cols, source_bgr.rows);
    if (const RoiValidation validation = validateRoi(object_roi, image_size); validation != RoiValidation::Ok) {
        result.error = QStringLiteral("Object ROI: %1").arg(describeRoiValidation(validation));
        return result;
    }
    if (const RoiValidation validation = validateRoi(state_roi, image_size, kMinimumStateRoiSize);
        validation != RoiValidation::Ok) {
        result.error = QStringLiteral("State ROI: %1").arg(describeRoiValidation(validation, kMinimumStateRoiSize));
        return result;
    }
    if (const QString geometry_error = validateStateExampleGeometry(definition, object_roi, state_roi);
        !geometry_error.isEmpty()) {
        result.error = geometry_error;
        return result;
    }
    result.draft.source = source_bgr.clone();
    result.draft.object_roi = toCvRect(object_roi);
    result.draft.state_roi = toCvRect(state_roi);
    result.draft.crop = result.draft.source(result.draft.state_roi).clone();
    if (const std::string quality = checkTemplate(result.draft.crop, definition.recognition); !quality.empty()) {
        result.error = QStringLiteral("State ROI: %1").arg(QString::fromStdString(quality));
        return result;
    }
    result.ok = true;
    return result;
}

}  // namespace industrialvision::teaching
