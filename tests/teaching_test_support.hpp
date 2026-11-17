#pragma once

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>

#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

#include "industrialvision/teaching/object_reference.hpp"
#include "industrialvision/teaching/reference_store.hpp"

// Synthetic images and fixtures shared by the teaching tests. Everything is generated in code so the
// tests need neither a camera nor repository image files.
namespace ts {

constexpr int kSceneWidth = 640;
constexpr int kSceneHeight = 480;
const cv::Size kObjectSize(96, 64);       // MVP 1 style object
const cv::Size kDeviceSize(160, 100);     // object with a state feature
const cv::Rect kLatchInObject(100, 30, 36, 28);  // the region that changes between states

inline cv::Mat blurredNoise(cv::Size size, uint64 seed, double sigma, double contrast) {
    cv::RNG rng(seed);
    cv::Mat noise(size, CV_32FC1);
    rng.fill(noise, cv::RNG::UNIFORM, 0.0, 1.0);
    cv::GaussianBlur(noise, noise, cv::Size(0, 0), sigma);
    cv::normalize(noise, noise, 0.0, 1.0, cv::NORM_MINMAX);
    cv::Mat gray;
    noise.convertTo(gray, CV_8UC1, contrast, 128.0 - contrast / 2.0);
    return gray;
}

inline cv::Mat toBgr(const cv::Mat& gray) {
    cv::Mat bgr;
    cv::cvtColor(gray, bgr, cv::COLOR_GRAY2BGR);
    return bgr;
}

inline cv::Mat backgroundScene(uint64 seed) {
    return toBgr(blurredNoise({kSceneWidth, kSceneHeight}, seed, 6.0, 90.0));
}

inline cv::Mat shiftBrightness(cv::Mat scene, double shift, double noise_sigma = 0.0) {
    scene.convertTo(scene, -1, 1.0, shift);
    if (noise_sigma > 0.0) {
        cv::Mat noise(scene.size(), CV_16SC3);
        cv::randn(noise, 0, noise_sigma);
        cv::Mat widened;
        scene.convertTo(widened, CV_16SC3);
        widened += noise;
        widened.convertTo(scene, CV_8UC3);
    }
    return scene;
}

// MVP 1 style connector-like object with a distinctive, non-repeating structure.
inline cv::Mat makeObject() {
    cv::Mat object = toBgr(blurredNoise(kObjectSize, 4242, 1.5, 200.0));
    cv::rectangle(object, cv::Rect(6, 6, 40, 22), cv::Scalar(20, 30, 200), cv::FILLED);
    cv::circle(object, cv::Point(70, 20), 11, cv::Scalar(230, 220, 30), cv::FILLED);
    cv::line(object, cv::Point(4, 58), cv::Point(88, 36), cv::Scalar(255, 255, 255), 3);
    cv::rectangle(object, cv::Rect(0, 0, kObjectSize.width, kObjectSize.height), cv::Scalar(10, 10, 10), 2);
    return object;
}

inline cv::Mat sceneWithObject(uint64 background_seed, cv::Point position, double brightness_shift = 0.0,
                               double noise_sigma = 0.0) {
    cv::Mat scene = backgroundScene(background_seed);
    makeObject().copyTo(scene(cv::Rect(position, kObjectSize)));
    return shiftBrightness(scene, brightness_shift, noise_sigma);
}

inline cv::Mat latchTexture(bool closed) { return toBgr(blurredNoise(kLatchInObject.size(), closed ? 11 : 22, 1.2, 220.0)); }

// Object whose only difference between states is the latch region (about 6% of its area).
inline cv::Mat makeDevice(bool closed, const cv::Mat* custom_latch = nullptr) {
    cv::Mat device = toBgr(blurredNoise(kDeviceSize, 4243, 1.5, 200.0));
    cv::rectangle(device, cv::Rect(6, 6, 40, 22), cv::Scalar(20, 30, 200), cv::FILLED);
    cv::circle(device, cv::Point(70, 20), 11, cv::Scalar(230, 220, 30), cv::FILLED);
    cv::line(device, cv::Point(4, 80), cv::Point(88, 50), cv::Scalar(255, 255, 255), 3);
    cv::rectangle(device, cv::Rect(0, 0, kDeviceSize.width, kDeviceSize.height), cv::Scalar(10, 10, 10), 2);
    (custom_latch ? *custom_latch : latchTexture(closed)).copyTo(device(kLatchInObject));
    return device;
}

inline cv::Mat sceneWithDevice(uint64 background_seed, cv::Point position, bool closed,
                               double brightness_shift = 0.0, double noise_sigma = 0.0,
                               const cv::Mat* custom_latch = nullptr) {
    cv::Mat scene = backgroundScene(background_seed);
    makeDevice(closed, custom_latch).copyTo(scene(cv::Rect(position, kDeviceSize)));
    return shiftBrightness(scene, brightness_shift, noise_sigma);
}

inline QRect deviceRoi(cv::Point position) { return QRect(position.x, position.y, kDeviceSize.width, kDeviceSize.height); }
inline QRect latchRoi(cv::Point position, cv::Point offset = {0, 0}) {
    return QRect(position.x + kLatchInObject.x + offset.x, position.y + kLatchInObject.y + offset.y,
                 kLatchInObject.width, kLatchInObject.height);
}

inline cv::Mat unrelatedScene() {
    cv::Mat scene = backgroundScene(777);
    cv::circle(scene, cv::Point(200, 200), 40, cv::Scalar(30, 160, 30), cv::FILLED);
    cv::rectangle(scene, cv::Rect(400, 100, 90, 50), cv::Scalar(180, 60, 60), cv::FILLED);
    cv::line(scene, cv::Point(50, 400), cv::Point(300, 380), cv::Scalar(255, 255, 255), 4);
    return scene;
}

inline QImage toQImage(const cv::Mat& bgr) {
    cv::Mat rgb;
    cv::cvtColor(bgr, rgb, cv::COLOR_BGR2RGB);
    return QImage(rgb.data, rgb.cols, rgb.rows, static_cast<int>(rgb.step), QImage::Format_RGB888).copy();
}

inline QString writePng(const QDir& directory, const QString& name, const cv::Mat& bgr) {
    const QString path = directory.filePath(name);
    return toQImage(bgr).save(path) ? path : QString();
}

inline bool overwrite(const QString& path, const QByteArray& bytes) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size();
}

inline QByteArray readAll(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

inline industrialvision::teaching::ReferenceDraft makeDraft(const cv::Mat& scene, const QRect& roi,
                                                            const industrialvision::teaching::RecognitionConfig& config = {}) {
    return industrialvision::teaching::makeReferenceDraft(scene, roi, config).draft;
}

// Writes an object folder exactly as MVP 1 (schema 1) stored it.
inline QString writeLegacyReference(const QString& root, const QString& id, const QString& name,
                                    const cv::Mat& source, const cv::Rect& roi, double threshold = 0.8) {
    const QDir folder(QDir(root).filePath(id));
    QDir().mkpath(folder.path());
    const cv::Mat crop = source(roi).clone();
    std::vector<uchar> source_png;
    std::vector<uchar> crop_png;
    cv::imencode(".png", source, source_png);
    cv::imencode(".png", crop, crop_png);
    overwrite(folder.filePath("source.png"), QByteArray(reinterpret_cast<const char*>(source_png.data()), static_cast<qsizetype>(source_png.size())));
    overwrite(folder.filePath("crop.png"), QByteArray(reinterpret_cast<const char*>(crop_png.data()), static_cast<qsizetype>(crop_png.size())));
    const QJsonObject json{
        {"created_utc", "2026-11-17T21:19:58Z"},
        {"crop_image", "crop.png"},
        {"crop_size", QJsonObject{{"height", crop.rows}, {"width", crop.cols}}},
        {"id", id},
        {"name", name},
        {"recognition", QJsonObject{{"ambiguity_margin", 0.05}, {"match_threshold", threshold},
                                    {"method", "template_matching_ccoeff_normed"}, {"min_template_stddev", 4},
                                    {"min_window_stddev", 2}, {"threshold_provisional", true}}},
        {"roi", QJsonObject{{"height", roi.height}, {"width", roi.width}, {"x", roi.x}, {"y", roi.y}}},
        {"schema_version", 1},
        {"source_image", "source.png"},
        {"source_size", QJsonObject{{"height", source.rows}, {"width", source.cols}}},
    };
    overwrite(folder.filePath("reference.json"), QJsonDocument(json).toJson(QJsonDocument::Indented));
    return folder.path();
}

struct TaughtDevice {
    QString object_id;
    QString closed_state_id;
    QString open_state_id;
};

// "CPA_Type_A": three reference examples (two closed, one open) and CLOSED/OPEN states with two
// examples each, all taken from different images and positions.
inline TaughtDevice teachDevice(const industrialvision::teaching::ReferenceStore& store,
                                const QString& name = QStringLiteral("CPA_Type_A")) {
    using namespace industrialvision::teaching;
    TaughtDevice taught;
    const cv::Point p1(120, 80);
    const StoreResult created = store.createObject(name, makeDraft(sceneWithDevice(1, p1, true), deviceRoi(p1)));
    taught.object_id = created.id;
    const cv::Point p2(300, 200);
    const cv::Point p3(40, 300);
    store.addReference(taught.object_id, makeDraft(sceneWithDevice(2, p2, false, 6.0), deviceRoi(p2)));
    store.addReference(taught.object_id, makeDraft(sceneWithDevice(3, p3, true, -6.0), deviceRoi(p3)));
    taught.closed_state_id = store.addState(taught.object_id, "CLOSED").id;
    taught.open_state_id = store.addState(taught.object_id, "OPEN").id;

    const auto teach_state = [&](const QString& state_id, const cv::Mat& scene, cv::Point position) {
        const ObjectLoad loaded = store.load(taught.object_id);
        const StateExampleDraftResult draft =
            makeStateExampleDraft(loaded.definition, scene, deviceRoi(position), latchRoi(position));
        return store.addStateExample(taught.object_id, state_id, draft.draft);
    };
    teach_state(taught.closed_state_id, sceneWithDevice(11, {60, 60}, true), {60, 60});
    teach_state(taught.closed_state_id, sceneWithDevice(12, {350, 250}, true, 10.0), {350, 250});
    teach_state(taught.open_state_id, sceneWithDevice(13, {200, 100}, false), {200, 100});
    teach_state(taught.open_state_id, sceneWithDevice(14, {100, 280}, false, -10.0), {100, 280});
    return taught;
}

}  // namespace ts
