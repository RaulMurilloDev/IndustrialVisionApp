#include "industrialvision/teaching/reference_store.hpp"

#include <algorithm>
#include <cmath>

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QUuid>

#include <opencv2/imgcodecs.hpp>

#include "industrialvision/teaching/roi_geometry.hpp"

namespace industrialvision::teaching {

namespace {

const QString kMetadataFile = QStringLiteral("reference.json");
const QString kLegacyBackupFile = QStringLiteral("reference.v1.json");
const QString kLegacySourceFile = QStringLiteral("source.png");
const QString kLegacyCropFile = QStringLiteral("crop.png");
const QString kSourceName = QStringLiteral("source.png");
const QString kCropName = QStringLiteral("crop.png");

QString newId() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
QString nowUtc() { return QDateTime::currentDateTimeUtc().toString(Qt::ISODate); }

bool isValidId(const QString& id) {
    const QUuid uuid = QUuid::fromString(id);
    return !uuid.isNull() && uuid.toString(QUuid::WithoutBraces) == id;
}

// Relative paths inside an object folder: no absolute paths, no "." or ".." segments.
bool isSafeRelativePath(const QString& path) {
    static const QRegularExpression pattern(
        QStringLiteral("^[A-Za-z0-9_-][A-Za-z0-9_.-]*(/[A-Za-z0-9_-][A-Za-z0-9_.-]*)*$"));
    return pattern.match(path).hasMatch();
}

bool isHash(const QString& value) {
    static const QRegularExpression pattern(QStringLiteral("^[0-9a-f]{64}$"));
    return pattern.match(value).hasMatch();
}

QString sha256Hex(const QByteArray& bytes) {
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

bool writeFileAtomically(const QString& path, const QByteArray& bytes, QString& error) {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        error = QStringLiteral("Cannot write %1: %2").arg(QFileInfo(path).fileName(), file.errorString());
        return false;
    }
    return true;
}

bool encodePng(const cv::Mat& image, QByteArray& bytes, QString& error) {
    std::vector<uchar> encoded;
    if (image.empty() || !cv::imencode(".png", image, encoded)) {
        error = QStringLiteral("Cannot encode an image as PNG.");
        return false;
    }
    bytes = QByteArray(reinterpret_cast<const char*>(encoded.data()), static_cast<qsizetype>(encoded.size()));
    return true;
}

bool readImageFile(const QString& path, cv::Mat& image, QByteArray* raw, QString& error) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = QStringLiteral("Missing or unreadable file: %1").arg(QFileInfo(path).fileName());
        return false;
    }
    const QByteArray bytes = file.readAll();
    if (bytes.isEmpty()) {
        error = QStringLiteral("Empty file: %1").arg(QFileInfo(path).fileName());
        return false;
    }
    const cv::Mat buffer(1, static_cast<int>(bytes.size()), CV_8UC1, const_cast<char*>(bytes.constData()));
    image = cv::imdecode(buffer, cv::IMREAD_COLOR);
    if (image.empty()) {
        error = QStringLiteral("Corrupted image: %1").arg(QFileInfo(path).fileName());
        return false;
    }
    if (raw) {
        *raw = bytes;
    }
    return true;
}

// Checks that a source image exists and has the stored dimensions without decoding its pixels.
QString checkSourceHeader(const QString& path, cv::Size expected) {
    if (!QFileInfo::exists(path)) {
        return QStringLiteral("Missing source image: %1").arg(QFileInfo(path).fileName());
    }
    QImageReader reader(path);
    const QSize size = reader.size();
    if (!size.isValid()) {
        return QStringLiteral("Corrupted source image: %1").arg(QFileInfo(path).fileName());
    }
    if (size.width() != expected.width || size.height() != expected.height) {
        return QStringLiteral("Source image dimensions do not match the metadata.");
    }
    return {};
}

// ---- JSON helpers --------------------------------------------------------------------------

QJsonObject sizeToJson(cv::Size size) { return QJsonObject{{"width", size.width}, {"height", size.height}}; }

QJsonObject rectToJson(const cv::Rect& rect) {
    return QJsonObject{{"x", rect.x}, {"y", rect.y}, {"width", rect.width}, {"height", rect.height}};
}

bool readInt(const QJsonObject& object, const char* key, int& value) {
    const QJsonValue field = object.value(QLatin1String(key));
    if (!field.isDouble() || field.toDouble() != std::floor(field.toDouble()) ||
        std::abs(field.toDouble()) > 1e9) {
        return false;
    }
    value = field.toInt();
    return true;
}

bool readDouble(const QJsonObject& object, const char* key, double& value) {
    const QJsonValue field = object.value(QLatin1String(key));
    if (!field.isDouble() || !std::isfinite(field.toDouble())) {
        return false;
    }
    value = field.toDouble();
    return true;
}

bool readString(const QJsonObject& object, const char* key, QString& value) {
    const QJsonValue field = object.value(QLatin1String(key));
    if (!field.isString() || field.toString().isEmpty()) {
        return false;
    }
    value = field.toString();
    return true;
}

bool readSize(const QJsonObject& object, const char* key, cv::Size& size) {
    const QJsonObject json = object.value(QLatin1String(key)).toObject();
    return readInt(json, "width", size.width) && readInt(json, "height", size.height);
}

bool readRect(const QJsonObject& object, const char* key, cv::Rect& rect) {
    const QJsonObject json = object.value(QLatin1String(key)).toObject();
    return readInt(json, "x", rect.x) && readInt(json, "y", rect.y) && readInt(json, "width", rect.width) &&
           readInt(json, "height", rect.height);
}

QString validRecognitionError(const RecognitionConfig& config) {
    if (config.method != kTemplateMatchingMethod) {
        return QStringLiteral("Invalid recognition configuration");
    }
    if (!(config.match_threshold > 0.0 && config.match_threshold <= 1.0) || !(config.ambiguity_margin >= 0.0) ||
        !(config.min_template_stddev >= 0.0) || !(config.min_window_stddev >= 0.0)) {
        return QStringLiteral("Invalid recognition configuration");
    }
    return {};
}

QString validStateConfigError(const StateConfig& config) {
    if (!(config.min_similarity > 0.0 && config.min_similarity <= 1.0) ||
        !(config.min_separation >= 0.0 && config.min_separation < 1.0) || config.search_margin_px < 0 ||
        config.search_margin_px > 200) {
        return QStringLiteral("Invalid state criteria");
    }
    return {};
}

QJsonObject recognitionToJson(const RecognitionConfig& config) {
    return QJsonObject{{"method", QString::fromStdString(config.method)},
                       {"match_threshold", config.match_threshold},
                       {"ambiguity_margin", config.ambiguity_margin},
                       {"min_template_stddev", config.min_template_stddev},
                       {"min_window_stddev", config.min_window_stddev},
                       {"threshold_provisional", config.threshold_provisional}};
}

QString parseRecognition(const QJsonObject& root, RecognitionConfig& config) {
    const QJsonObject json = root.value("recognition").toObject();
    config.method = json.value("method").toString().toStdString();
    if (!readDouble(json, "match_threshold", config.match_threshold) ||
        !readDouble(json, "ambiguity_margin", config.ambiguity_margin) ||
        !readDouble(json, "min_template_stddev", config.min_template_stddev) ||
        !readDouble(json, "min_window_stddev", config.min_window_stddev) ||
        !json.value("threshold_provisional").isBool()) {
        return QStringLiteral("Incomplete recognition configuration");
    }
    config.threshold_provisional = json.value("threshold_provisional").toBool();
    return validRecognitionError(config);
}

QString parseStateConfig(const QJsonObject& root, StateConfig& config) {
    const QJsonObject json = root.value("state_config").toObject();
    if (!readDouble(json, "min_similarity", config.min_similarity) ||
        !readDouble(json, "min_separation", config.min_separation) ||
        !readInt(json, "search_margin_px", config.search_margin_px) || !json.value("provisional").isBool()) {
        return QStringLiteral("Incomplete state criteria");
    }
    config.provisional = json.value("provisional").toBool();
    return validStateConfigError(config);
}

QByteArray metadataJson(const ObjectDefinition& definition) {
    QJsonArray references;
    for (const ReferenceExample& reference : definition.references) {
        references.append(QJsonObject{{"id", reference.id},
                                      {"label", reference.label},
                                      {"created_utc", reference.created_utc},
                                      {"source_file", reference.source_file},
                                      {"crop_file", reference.crop_file},
                                      {"source_hash", reference.source_hash},
                                      {"crop_hash", reference.crop_hash},
                                      {"source_size", sizeToJson(reference.source_size)},
                                      {"crop_size", sizeToJson(reference.crop.size())},
                                      {"roi", rectToJson(reference.roi)}});
    }
    QJsonArray states;
    for (const ObjectState& state : definition.states) {
        QJsonArray examples;
        for (const StateExample& example : state.examples) {
            examples.append(QJsonObject{{"id", example.id},
                                        {"label", example.label},
                                        {"created_utc", example.created_utc},
                                        {"source_file", example.source_file},
                                        {"crop_file", example.crop_file},
                                        {"source_hash", example.source_hash},
                                        {"crop_hash", example.crop_hash},
                                        {"source_size", sizeToJson(example.source_size)},
                                        {"object_roi", rectToJson(example.object_roi)},
                                        {"state_roi", rectToJson(example.state_roi)}});
        }
        states.append(QJsonObject{{"id", state.id},
                                  {"name", state.name},
                                  {"created_utc", state.created_utc},
                                  {"next_example_number", state.next_example_number},
                                  {"examples", examples}});
    }
    QJsonObject root{
        {"schema_version", kReferenceSchemaVersion},
        {"id", definition.id},
        {"name", definition.name},
        {"created_utc", definition.created_utc},
        {"next_reference_number", definition.next_reference_number},
        {"recognition", recognitionToJson(definition.recognition)},
        {"state_config", QJsonObject{{"min_similarity", definition.state.min_similarity},
                                     {"min_separation", definition.state.min_separation},
                                     {"search_margin_px", definition.state.search_margin_px},
                                     {"provisional", definition.state.provisional}}},
        {"references", references},
        {"states", states},
    };
    if (definition.fixture.enabled) {
        root.insert("fixture", QJsonObject{
            {"enabled", true},
            {"expected_roi", rectToJson(definition.fixture.expected_roi)},
            {"tolerance_x", definition.fixture.tolerance_x},
            {"tolerance_y", definition.fixture.tolerance_y},
            {"required_state_id", definition.fixture.required_state_id},
            {"required_state_name", definition.fixture.required_state_name}});
    }
    if (definition.has_state_roi) {
        root.insert("state_roi", rectToJson(definition.state_roi));
    }
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

// ---- loading ---------------------------------------------------------------------------------

ObjectLoad loadFailure(const QString& message) {
    ObjectLoad load;
    load.error = message;
    return load;
}

QString referenceLabel(int number) { return QStringLiteral("Reference_%1").arg(number, 3, 10, QLatin1Char('0')); }

QString exampleLabel(const QString& state_name, int number) {
    return QStringLiteral("%1_%2").arg(state_name).arg(number, 3, 10, QLatin1Char('0'));
}

// Schema 1 (MVP 1): one reference per object. Loaded with the strict checks MVP 1 used, including
// decoding the source image once to verify the crop, and mapped to a schema 2 definition in memory.
ObjectLoad loadLegacy(const QDir& directory, const QJsonObject& root, ObjectDefinition definition) {
    cv::Size source_size;
    cv::Size crop_size;
    cv::Rect roi;
    if (!readSize(root, "source_size", source_size) || !readSize(root, "crop_size", crop_size) ||
        !readRect(root, "roi", roi)) {
        return loadFailure(QStringLiteral("Incomplete size or ROI metadata"));
    }
    if (validateRoi(toQRect(roi), QSize(source_size.width, source_size.height)) != RoiValidation::Ok ||
        crop_size != roi.size()) {
        return loadFailure(QStringLiteral("ROI metadata is invalid or inconsistent"));
    }
    if (root.value("source_image").toString() != kLegacySourceFile ||
        root.value("crop_image").toString() != kLegacyCropFile) {
        return loadFailure(QStringLiteral("Unexpected image file names"));
    }
    ReferenceExample reference;
    QString error;
    cv::Mat source;
    QByteArray crop_bytes;
    if (!readImageFile(directory.filePath(kLegacySourceFile), source, nullptr, error) ||
        !readImageFile(directory.filePath(kLegacyCropFile), reference.crop, &crop_bytes, error)) {
        return loadFailure(error);
    }
    if (source.size() != source_size || reference.crop.size() != crop_size) {
        return loadFailure(QStringLiteral("Image dimensions do not match the metadata"));
    }
    if (cv::norm(reference.crop, source(roi), cv::NORM_INF) != 0.0) {
        return loadFailure(QStringLiteral("Cropped reference does not match the source image ROI"));
    }
    if (const std::string quality = checkTemplate(reference.crop, definition.recognition); !quality.empty()) {
        return loadFailure(QString::fromStdString(quality));
    }
    // Stable id derived from the object id so it stays the same until the object is rewritten.
    static const QUuid kNamespace(QStringLiteral("{6f1c2a60-8d3e-4b7a-9d52-0c1f4e5a7b10}"));
    reference.id = QUuid::createUuidV5(kNamespace, definition.id.toUtf8()).toString(QUuid::WithoutBraces);
    reference.label = referenceLabel(1);
    reference.created_utc = definition.created_utc;
    reference.source_file = kLegacySourceFile;
    reference.crop_file = kLegacyCropFile;
    reference.source_hash = pixelHash(source);
    reference.crop_hash = sha256Hex(crop_bytes);
    reference.source_size = source_size;
    reference.roi = roi;
    definition.references.push_back(std::move(reference));
    definition.next_reference_number = 2;
    definition.loaded_from_legacy = true;
    ObjectLoad load;
    load.ok = true;
    load.definition = std::move(definition);
    return load;
}

QString loadCrop(const QDir& directory, const QString& crop_file, const QString& expected_hash, cv::Mat& crop) {
    QString error;
    QByteArray bytes;
    if (!readImageFile(directory.filePath(crop_file), crop, &bytes, error)) {
        return error;
    }
    if (sha256Hex(bytes) != expected_hash) {
        return QStringLiteral("Crop image does not match its stored checksum: %1").arg(crop_file);
    }
    return {};
}

QString parseReferences(const QDir& directory, const QJsonObject& root, ObjectDefinition& definition,
                        QSet<QString>& ids) {
    const QJsonArray references = root.value("references").toArray();
    if (references.isEmpty()) {
        return QStringLiteral("The object has no reference examples");
    }
    for (const QJsonValue& value : references) {
        const QJsonObject json = value.toObject();
        ReferenceExample reference;
        cv::Size crop_size;
        if (!readString(json, "id", reference.id) || !readString(json, "label", reference.label) ||
            !readString(json, "created_utc", reference.created_utc) ||
            !readString(json, "source_file", reference.source_file) ||
            !readString(json, "crop_file", reference.crop_file) ||
            !readString(json, "source_hash", reference.source_hash) ||
            !readString(json, "crop_hash", reference.crop_hash) || !readSize(json, "source_size", reference.source_size) ||
            !readSize(json, "crop_size", crop_size) || !readRect(json, "roi", reference.roi)) {
            return QStringLiteral("Incomplete reference example metadata");
        }
        if (!isValidId(reference.id) || ids.contains(reference.id)) {
            return QStringLiteral("Reference example id is invalid or duplicated");
        }
        ids.insert(reference.id);
        if (!isSafeRelativePath(reference.source_file) || !isSafeRelativePath(reference.crop_file) ||
            !isHash(reference.source_hash) || !isHash(reference.crop_hash)) {
            return QStringLiteral("Invalid reference example file reference");
        }
        if (validateRoi(toQRect(reference.roi), QSize(reference.source_size.width, reference.source_size.height)) !=
                RoiValidation::Ok ||
            crop_size != reference.roi.size()) {
            return QStringLiteral("Reference example ROI is invalid or inconsistent");
        }
        if (const QString error = checkSourceHeader(directory.filePath(reference.source_file), reference.source_size);
            !error.isEmpty()) {
            return error;
        }
        if (const QString error = loadCrop(directory, reference.crop_file, reference.crop_hash, reference.crop);
            !error.isEmpty()) {
            return error;
        }
        if (reference.crop.size() != crop_size) {
            return QStringLiteral("Image dimensions do not match the metadata");
        }
        if (const std::string quality = checkTemplate(reference.crop, definition.recognition); !quality.empty()) {
            return QString::fromStdString(quality);
        }
        definition.references.push_back(std::move(reference));
    }
    return {};
}

QString parseStates(const QDir& directory, const QJsonObject& root, ObjectDefinition& definition,
                    QSet<QString>& ids) {
    if (root.contains("state_roi")) {
        if (!readRect(root, "state_roi", definition.state_roi) ||
            definition.state_roi.width < kMinimumStateRoiSize ||
            definition.state_roi.height < kMinimumStateRoiSize) {
            return QStringLiteral("Invalid State ROI");
        }
        definition.has_state_roi = true;
    }
    QSet<QString> names;
    for (const QJsonValue& state_value : root.value("states").toArray()) {
        const QJsonObject state_json = state_value.toObject();
        ObjectState state;
        if (!readString(state_json, "id", state.id) || !readString(state_json, "name", state.name) ||
            !readString(state_json, "created_utc", state.created_utc) ||
            !readInt(state_json, "next_example_number", state.next_example_number) ||
            state.next_example_number < 1 || !state_json.value("examples").isArray()) {
            return QStringLiteral("Incomplete state metadata");
        }
        if (!isValidId(state.id) || ids.contains(state.id) || !validateObjectName(state.name).isEmpty() ||
            names.contains(state.name.toLower())) {
            return QStringLiteral("State id or name is invalid or duplicated");
        }
        ids.insert(state.id);
        names.insert(state.name.toLower());
        for (const QJsonValue& example_value : state_json.value("examples").toArray()) {
            const QJsonObject json = example_value.toObject();
            StateExample example;
            if (!readString(json, "id", example.id) || !readString(json, "label", example.label) ||
                !readString(json, "created_utc", example.created_utc) ||
                !readString(json, "source_file", example.source_file) ||
                !readString(json, "crop_file", example.crop_file) ||
                !readString(json, "source_hash", example.source_hash) ||
                !readString(json, "crop_hash", example.crop_hash) ||
                !readSize(json, "source_size", example.source_size) || !readRect(json, "object_roi", example.object_roi) ||
                !readRect(json, "state_roi", example.state_roi)) {
                return QStringLiteral("Incomplete state example metadata");
            }
            if (!isValidId(example.id) || ids.contains(example.id)) {
                return QStringLiteral("State example id is invalid or duplicated");
            }
            ids.insert(example.id);
            if (!isSafeRelativePath(example.source_file) || !isSafeRelativePath(example.crop_file) ||
                !isHash(example.source_hash) || !isHash(example.crop_hash)) {
                return QStringLiteral("Invalid state example file reference");
            }
            const QSize image_size(example.source_size.width, example.source_size.height);
            const QRect object_roi = toQRect(example.object_roi);
            const QRect state_roi = toQRect(example.state_roi);
            if (validateRoi(object_roi, image_size) != RoiValidation::Ok ||
                validateRoi(state_roi, image_size, kMinimumStateRoiSize) != RoiValidation::Ok ||
                !object_roi.intersects(state_roi)) {
                return QStringLiteral("State example ROI is invalid or inconsistent");
            }
            if (const QString error = checkSourceHeader(directory.filePath(example.source_file), example.source_size);
                !error.isEmpty()) {
                return error;
            }
            if (const QString error = loadCrop(directory, example.crop_file, example.crop_hash, example.crop);
                !error.isEmpty()) {
                return error;
            }
            if (const std::string quality = checkTemplate(example.crop, definition.recognition); !quality.empty()) {
                return QString::fromStdString(quality);
            }
            state.examples.push_back(std::move(example));
        }
        definition.states.push_back(std::move(state));
    }
    if (definition.has_state_roi && stateExampleCount(definition) == 0) {
        return QStringLiteral("A State ROI is defined without any state example");
    }
    return {};
}

ObjectLoad loadFromDirectory(const QDir& directory, const QString& expected_id) {
    QFile metadata_file(directory.filePath(kMetadataFile));
    if (!metadata_file.open(QIODevice::ReadOnly)) {
        return loadFailure(QStringLiteral("Missing reference.json"));
    }
    QJsonParseError parse_error;
    const QJsonDocument document = QJsonDocument::fromJson(metadata_file.readAll(), &parse_error);
    if (parse_error.error != QJsonParseError::NoError || !document.isObject()) {
        return loadFailure(QStringLiteral("Corrupted reference.json"));
    }
    const QJsonObject root = document.object();

    int schema = 0;
    if (!readInt(root, "schema_version", schema) || (schema != kLegacySchemaVersion && schema != kReferenceSchemaVersion)) {
        return loadFailure(QStringLiteral("Unsupported or missing schema version"));
    }
    ObjectDefinition definition;
    definition.id = root.value("id").toString();
    if (!isValidId(definition.id) || definition.id != expected_id) {
        return loadFailure(QStringLiteral("Object id is missing or does not match its folder"));
    }
    definition.name = root.value("name").toString();
    if (!validateObjectName(definition.name).isEmpty()) {
        return loadFailure(QStringLiteral("Object name is missing or invalid"));
    }
    definition.created_utc = root.value("created_utc").toString();
    if (const QString error = parseRecognition(root, definition.recognition); !error.isEmpty()) {
        return loadFailure(error);
    }
    if (schema == kLegacySchemaVersion) {
        return loadLegacy(directory, root, std::move(definition));
    }

    if (!readInt(root, "next_reference_number", definition.next_reference_number) ||
        definition.next_reference_number < 1) {
        return loadFailure(QStringLiteral("Incomplete object metadata"));
    }
    if (const QString error = parseStateConfig(root, definition.state); !error.isEmpty()) {
        return loadFailure(error);
    }
    const QJsonObject fixture = root.value("fixture").toObject();
    if (!fixture.isEmpty()) {
        definition.fixture.enabled = fixture.value("enabled").toBool();
        if (!readRect(fixture, "expected_roi", definition.fixture.expected_roi) ||
            !readInt(fixture, "tolerance_x", definition.fixture.tolerance_x) ||
            !readInt(fixture, "tolerance_y", definition.fixture.tolerance_y)) {
            return loadFailure(QStringLiteral("Incomplete fixture configuration"));
        }
        definition.fixture.required_state_id =
            fixture.value("required_state_id").toString();
        definition.fixture.required_state_name =
            fixture.value("required_state_name").toString();
        if (definition.fixture.tolerance_x < 0 ||
            definition.fixture.tolerance_y < 0 ||
            definition.fixture.expected_roi.width <= 0 ||
            definition.fixture.expected_roi.height <= 0) {
            return loadFailure(QStringLiteral("Invalid fixture ROI or tolerance"));
        }
    }
    QSet<QString> ids{definition.id};
    if (const QString error = parseReferences(directory, root, definition, ids); !error.isEmpty()) {
        return loadFailure(error);
    }
    if (const QString error = parseStates(directory, root, definition, ids); !error.isEmpty()) {
        return loadFailure(error);
    }
    ObjectLoad load;
    load.ok = true;
    load.definition = std::move(definition);
    return load;
}

// ---- writing ---------------------------------------------------------------------------------

QString validateDraftImages(const cv::Mat& source, const cv::Rect& roi, const cv::Mat& crop,
                            const RecognitionConfig& recognition) {
    if (source.empty() || source.type() != CV_8UC3 || crop.empty()) {
        return QStringLiteral("The images are missing or not 8-bit BGR.");
    }
    if (roi.width <= 0 || roi.height <= 0 || (roi & cv::Rect(0, 0, source.cols, source.rows)) != roi) {
        return QStringLiteral("The ROI is outside the source image.");
    }
    if (crop.size() != roi.size() || crop.type() != source.type() || cv::norm(crop, source(roi), cv::NORM_INF) != 0.0) {
        return QStringLiteral("The cropped image does not match the source image ROI.");
    }
    if (const std::string quality = checkTemplate(crop, recognition); !quality.empty()) {
        return QString::fromStdString(quality);
    }
    return {};
}

// Writes source.png and crop.png into <object_dir>/<relative_dir> through a staging folder.
QString placeExampleFiles(const QDir& object_dir, const QString& relative_dir, const cv::Mat& source,
                          const cv::Mat& crop, QString& source_hash, QString& crop_hash) {
    QDir base = object_dir;
    const QString staging = QStringLiteral(".staging-") + newId();
    QString error;
    QByteArray source_bytes;
    QByteArray crop_bytes;
    if (!encodePng(source, source_bytes, error) || !encodePng(crop, crop_bytes, error)) {
        return error;
    }
    if (!base.mkpath(staging) ||
        !writeFileAtomically(base.filePath(staging + QLatin1Char('/') + kSourceName), source_bytes, error) ||
        !writeFileAtomically(base.filePath(staging + QLatin1Char('/') + kCropName), crop_bytes, error)) {
        QDir(base.filePath(staging)).removeRecursively();
        return error.isEmpty() ? QStringLiteral("Cannot create the staging folder.") : error;
    }
    const QString parent = QFileInfo(relative_dir).path();
    if ((parent != QLatin1String(".") && !base.mkpath(parent)) || !base.rename(staging, relative_dir)) {
        QDir(base.filePath(staging)).removeRecursively();
        return QStringLiteral("Cannot finalize the example folder.");
    }
    source_hash = pixelHash(source);
    crop_hash = sha256Hex(crop_bytes);
    return {};
}

void deleteExampleFiles(const QDir& object_dir, const QString& source_file, const QString& crop_file) {
    const QString folder = QFileInfo(source_file).path();
    if (folder != QLatin1String(".")) {
        QDir(object_dir.filePath(folder)).removeRecursively();
        return;
    }
    QFile::remove(object_dir.filePath(source_file));
    QFile::remove(object_dir.filePath(crop_file));
}

StoreResult failure(const QString& message) {
    StoreResult result;
    result.error = message;
    return result;
}

StoreResult success(const QString& id = {}) {
    StoreResult result;
    result.ok = true;
    result.id = id;
    return result;
}

}  // namespace

ReferenceStore::ReferenceStore(QString root_directory)
    : root_directory_(std::move(root_directory)) {}

QString ReferenceStore::directoryFor(const QString& object_id) const {
    return QDir(root_directory_).filePath(object_id);
}

ObjectLoad ReferenceStore::load(const QString& object_id) const {
    if (!isValidId(object_id)) {
        return loadFailure(QStringLiteral("Invalid object id"));
    }
    const QDir directory(directoryFor(object_id));
    if (root_directory_.isEmpty() || !directory.exists()) {
        return loadFailure(QStringLiteral("Object not found"));
    }
    return loadFromDirectory(directory, object_id);
}

cv::Mat ReferenceStore::loadImage(const QString& object_id, const QString& relative_file, QString* error) const {
    cv::Mat image;
    QString message;
    if (!isValidId(object_id) || !isSafeRelativePath(relative_file)) {
        message = QStringLiteral("Invalid image reference");
    } else {
        readImageFile(QDir(directoryFor(object_id)).filePath(relative_file), image, nullptr, message);
    }
    if (error) {
        *error = message;
    }
    return image;
}

ObjectListing ReferenceStore::list() const {
    ObjectListing listing;
    const QDir root(root_directory_);
    if (root_directory_.isEmpty() || !root.exists()) {
        return listing;
    }
    // Hidden staging folders from interrupted saves are not objects.
    for (const QString& folder : root.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        const ObjectLoad loaded = load(folder);
        if (loaded.ok) {
            listing.objects.push_back({loaded.definition.id, loaded.definition.name,
                                       static_cast<int>(loaded.definition.references.size()),
                                       static_cast<int>(loaded.definition.states.size()),
                                       stateExampleCount(loaded.definition)});
        } else {
            listing.problems.append(QStringLiteral("%1: %2").arg(folder, loaded.error));
        }
    }
    std::sort(listing.objects.begin(), listing.objects.end(), [](const ObjectSummary& a, const ObjectSummary& b) {
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    return listing;
}

StoreResult ReferenceStore::commit(ObjectDefinition& definition) const {
    const QDir directory(directoryFor(definition.id));
    if (definition.loaded_from_legacy) {
        const QString backup = directory.filePath(kLegacyBackupFile);
        if (!QFileInfo::exists(backup) && !QFile::copy(directory.filePath(kMetadataFile), backup)) {
            return failure(QStringLiteral("Cannot back up the existing MVP 1 reference before upgrading it."));
        }
    }
    definition.schema_version = kReferenceSchemaVersion;
    QString error;
    if (!writeFileAtomically(directory.filePath(kMetadataFile), metadataJson(definition), error)) {
        return failure(error);
    }
    definition.loaded_from_legacy = false;
    return success(definition.id);
}

StoreResult ReferenceStore::modify(const QString& object_id,
                                   const std::function<QString(ObjectDefinition&)>& change) const {
    ObjectLoad loaded = load(object_id);
    if (!loaded.ok) {
        return failure(QStringLiteral("Cannot load the object: %1").arg(loaded.error));
    }
    if (const QString error = change(loaded.definition); !error.isEmpty()) {
        return failure(error);
    }
    return commit(loaded.definition);
}

StoreResult ReferenceStore::createObject(const QString& name, const ReferenceDraft& first_reference,
                                         const RecognitionConfig& recognition) const {
    if (root_directory_.isEmpty()) {
        return failure(QStringLiteral("Reference storage location is not available."));
    }
    if (const QString name_error = validateObjectName(name); !name_error.isEmpty()) {
        return failure(name_error);
    }
    if (const QString config_error = validRecognitionError(recognition); !config_error.isEmpty()) {
        return failure(config_error);
    }
    if (const QString draft_error = validateDraftImages(first_reference.source, first_reference.roi,
                                                        first_reference.crop, recognition);
        !draft_error.isEmpty()) {
        return failure(draft_error);
    }
    if (!QDir().mkpath(root_directory_)) {
        return failure(QStringLiteral("Cannot create the reference directory %1.").arg(root_directory_));
    }
    for (const ObjectSummary& existing : list().objects) {
        if (existing.name.compare(name, Qt::CaseInsensitive) == 0) {
            return failure(QStringLiteral("An object named '%1' already exists; choose a different name or add "
                                          "a reference example to it.")
                               .arg(existing.name));
        }
    }

    ObjectDefinition definition;
    definition.id = newId();
    definition.name = name;
    definition.created_utc = nowUtc();
    definition.recognition = recognition;
    ReferenceExample reference;
    reference.id = newId();
    reference.label = referenceLabel(1);
    reference.created_utc = definition.created_utc;
    reference.source_file = QStringLiteral("references/%1/%2").arg(reference.id, kSourceName);
    reference.crop_file = QStringLiteral("references/%1/%2").arg(reference.id, kCropName);
    reference.source_size = first_reference.source.size();
    reference.roi = first_reference.roi;
    reference.crop = first_reference.crop;
    definition.next_reference_number = 2;

    QDir root(root_directory_);
    const QString staging_name = QStringLiteral(".staging-") + definition.id;
    const QString staging_path = root.filePath(staging_name);
    QDir(staging_path).removeRecursively();
    if (!QDir().mkpath(staging_path)) {
        return failure(QStringLiteral("Cannot create the staging folder."));
    }
    QString error = placeExampleFiles(QDir(staging_path), QStringLiteral("references/") + reference.id,
                                      first_reference.source, first_reference.crop, reference.source_hash,
                                      reference.crop_hash);
    definition.references.push_back(std::move(reference));
    if (error.isEmpty() &&
        !writeFileAtomically(QDir(staging_path).filePath(kMetadataFile), metadataJson(definition), error)) {
        // error already set
    }
    if (!error.isEmpty()) {
        QDir(staging_path).removeRecursively();
        return failure(error);
    }
    if (!root.rename(staging_name, definition.id)) {
        QDir(staging_path).removeRecursively();
        return failure(QStringLiteral("Cannot finalize the object folder."));
    }
    if (const ObjectLoad verified = load(definition.id); !verified.ok) {
        QDir(directoryFor(definition.id)).removeRecursively();
        return failure(QStringLiteral("Saved object failed verification: %1").arg(verified.error));
    }
    return success(definition.id);
}

StoreResult ReferenceStore::removeObject(const QString& object_id) const {
    if (!isValidId(object_id)) {
        return failure(QStringLiteral("Invalid object id."));
    }
    const ObjectLoad loaded = load(object_id);
    if (!loaded.ok) {
        return failure(QStringLiteral("Cannot delete object: %1").arg(loaded.error));
    }
    QDir object_directory(directoryFor(object_id));
    if (!object_directory.removeRecursively()) {
        return failure(QStringLiteral("Cannot remove the object folder."));
    }
    return success(object_id);
}

StoreResult ReferenceStore::addReference(const QString& object_id, const ReferenceDraft& draft) const {
    QString placed;
    QString new_id;
    StoreResult result = modify(object_id, [&](ObjectDefinition& definition) -> QString {
        if (const QString error = validateDraftImages(draft.source, draft.roi, draft.crop, definition.recognition);
            !error.isEmpty()) {
            return error;
        }
        ReferenceExample reference;
        reference.id = newId();
        reference.label = referenceLabel(definition.next_reference_number++);
        reference.created_utc = nowUtc();
        reference.source_size = draft.source.size();
        reference.roi = draft.roi;
        reference.crop = draft.crop;
        const QString relative = QStringLiteral("references/") + reference.id;
        reference.source_file = relative + QLatin1Char('/') + kSourceName;
        reference.crop_file = relative + QLatin1Char('/') + kCropName;
        if (const QString error = placeExampleFiles(QDir(directoryFor(object_id)), relative, draft.source,
                                                    draft.crop, reference.source_hash, reference.crop_hash);
            !error.isEmpty()) {
            return error;
        }
        placed = relative;
        new_id = reference.id;
        definition.references.push_back(std::move(reference));
        return {};
    });
    if (!result.ok) {
        if (!placed.isEmpty()) {
            QDir(QDir(directoryFor(object_id)).filePath(placed)).removeRecursively();
        }
        return result;
    }
    result.id = new_id;
    return result;
}

StoreResult ReferenceStore::removeReference(const QString& object_id, const QString& reference_id) const {
    QString source_file;
    QString crop_file;
    StoreResult result = modify(object_id, [&](ObjectDefinition& definition) -> QString {
        const auto found = std::find_if(definition.references.begin(), definition.references.end(),
                                        [&](const ReferenceExample& r) { return r.id == reference_id; });
        if (found == definition.references.end()) {
            return QStringLiteral("Reference example not found.");
        }
        if (definition.references.size() == 1) {
            return QStringLiteral("An object needs at least one reference example. Add another one before "
                                  "removing this one.");
        }
        source_file = found->source_file;
        crop_file = found->crop_file;
        definition.references.erase(found);
        return {};
    });
    if (result.ok) {
        deleteExampleFiles(QDir(directoryFor(object_id)), source_file, crop_file);
    }
    return result;
}

StoreResult ReferenceStore::addState(const QString& object_id, const QString& state_name) const {
    QString new_id;
    StoreResult result = modify(object_id, [&](ObjectDefinition& definition) -> QString {
        if (const QString name_error = validateObjectName(state_name); !name_error.isEmpty()) {
            return QStringLiteral("State name: %1").arg(name_error);
        }
        for (const ObjectState& existing : definition.states) {
            if (existing.name.compare(state_name, Qt::CaseInsensitive) == 0) {
                return QStringLiteral("A state named '%1' already exists for this object.").arg(existing.name);
            }
        }
        ObjectState state;
        state.id = newId();
        state.name = state_name;
        state.created_utc = nowUtc();
        new_id = state.id;
        definition.states.push_back(std::move(state));
        return {};
    });
    if (result.ok) {
        result.id = new_id;
    }
    return result;
}

StoreResult ReferenceStore::removeState(const QString& object_id, const QString& state_id) const {
    StoreResult result = modify(object_id, [&](ObjectDefinition& definition) -> QString {
        const auto found = std::find_if(definition.states.begin(), definition.states.end(),
                                        [&](const ObjectState& s) { return s.id == state_id; });
        if (found == definition.states.end()) {
            return QStringLiteral("State not found.");
        }
        definition.states.erase(found);
        if (stateExampleCount(definition) == 0) {
            definition.has_state_roi = false;
        }
        return {};
    });
    if (result.ok && isValidId(state_id)) {
        QDir(QDir(directoryFor(object_id)).filePath(QStringLiteral("states/") + state_id)).removeRecursively();
    }
    return result;
}

StoreResult ReferenceStore::addStateExample(const QString& object_id, const QString& state_id,
                                            const StateExampleDraft& draft) const {
    QString placed;
    QString new_id;
    StoreResult result = modify(object_id, [&](ObjectDefinition& definition) -> QString {
        const auto found = std::find_if(definition.states.begin(), definition.states.end(),
                                        [&](const ObjectState& s) { return s.id == state_id; });
        if (found == definition.states.end()) {
            return QStringLiteral("State not found.");
        }
        if (draft.source.empty() || draft.source.type() != CV_8UC3) {
            return QStringLiteral("The source image must be a non-empty 8-bit BGR image.");
        }
        const QRect object_roi = toQRect(draft.object_roi);
        const QRect state_roi = toQRect(draft.state_roi);
        const QRect image_rect(0, 0, draft.source.cols, draft.source.rows);
        if (!image_rect.contains(object_roi) || !image_rect.contains(state_roi) || !object_roi.intersects(state_roi)) {
            return QStringLiteral("Both ROIs must lie inside the image, and the State ROI must overlap the object ROI.");
        }
        if (const QString error = validateStateExampleGeometry(definition, object_roi, state_roi); !error.isEmpty()) {
            return error;
        }
        if (const QString error = validateDraftImages(draft.source, draft.state_roi, draft.crop, definition.recognition);
            !error.isEmpty()) {
            return error;
        }
        if (!definition.has_state_roi) {
            definition.state_roi = toCvRect(relativeToObject(state_roi, object_roi));
            definition.has_state_roi = true;
        }
        StateExample example;
        example.id = newId();
        example.label = exampleLabel(found->name, found->next_example_number++);
        example.created_utc = nowUtc();
        example.source_size = draft.source.size();
        example.object_roi = draft.object_roi;
        example.state_roi = draft.state_roi;
        example.crop = draft.crop;
        const QString relative = QStringLiteral("states/%1/%2").arg(state_id, example.id);
        example.source_file = relative + QLatin1Char('/') + kSourceName;
        example.crop_file = relative + QLatin1Char('/') + kCropName;
        if (const QString error = placeExampleFiles(QDir(directoryFor(object_id)), relative, draft.source,
                                                    draft.crop, example.source_hash, example.crop_hash);
            !error.isEmpty()) {
            return error;
        }
        placed = relative;
        new_id = example.id;
        found->examples.push_back(std::move(example));
        return {};
    });
    if (!result.ok) {
        if (!placed.isEmpty()) {
            QDir(QDir(directoryFor(object_id)).filePath(placed)).removeRecursively();
        }
        return result;
    }
    result.id = new_id;
    return result;
}

StoreResult ReferenceStore::removeStateExample(const QString& object_id, const QString& state_id,
                                               const QString& example_id) const {
    QString source_file;
    QString crop_file;
    StoreResult result = modify(object_id, [&](ObjectDefinition& definition) -> QString {
        const auto state = std::find_if(definition.states.begin(), definition.states.end(),
                                        [&](const ObjectState& s) { return s.id == state_id; });
        if (state == definition.states.end()) {
            return QStringLiteral("State not found.");
        }
        const auto found = std::find_if(state->examples.begin(), state->examples.end(),
                                        [&](const StateExample& e) { return e.id == example_id; });
        if (found == state->examples.end()) {
            return QStringLiteral("State example not found.");
        }
        source_file = found->source_file;
        crop_file = found->crop_file;
        state->examples.erase(found);
        if (stateExampleCount(definition) == 0) {
            definition.has_state_roi = false;
        }
        return {};
    });
    if (result.ok) {
        deleteExampleFiles(QDir(directoryFor(object_id)), source_file, crop_file);
    }
    return result;
}

StoreResult ReferenceStore::resetStateRoi(const QString& object_id) const {
    QStringList state_ids;
    StoreResult result = modify(object_id, [&](ObjectDefinition& definition) -> QString {
        for (ObjectState& state : definition.states) {
            state_ids.append(state.id);
            state.examples.clear();
        }
        definition.has_state_roi = false;
        return {};
    });
    if (result.ok) {
        for (const QString& state_id : state_ids) {
            QDir(QDir(directoryFor(object_id)).filePath(QStringLiteral("states/") + state_id)).removeRecursively();
        }
    }
    return result;
}

StoreResult ReferenceStore::updateConfig(const QString& object_id, const RecognitionConfig& recognition,
                                         const StateConfig& state) const {
    if (const QString error = validRecognitionError(recognition); !error.isEmpty()) {
        return failure(error);
    }
    if (const QString error = validStateConfigError(state); !error.isEmpty()) {
        return failure(error);
    }
    return modify(object_id, [&](ObjectDefinition& definition) -> QString {
        definition.recognition = recognition;
        definition.state = state;
        return {};
    });
}

StoreResult ReferenceStore::updateFixtureConfig(const QString& object_id,
                                                const FixtureConfig& fixture) const {
    if (fixture.tolerance_x < 0 || fixture.tolerance_y < 0 ||
        fixture.search_margin_x < -1 || fixture.search_margin_y < -1 ||
        fixture.expected_roi.width <= 0 || fixture.expected_roi.height <= 0) {
        return failure(QStringLiteral("Invalid fixture ROI or tolerance."));
    }
    return modify(object_id, [&](ObjectDefinition& definition) -> QString {
        if (!fixture.required_state_id.isEmpty() &&
            !findState(definition, fixture.required_state_id)) {
            return QStringLiteral("Required state no longer exists.");
        }
        definition.fixture = fixture;
        definition.fixture.enabled = true;
        return {};
    });
}

}  // namespace industrialvision::teaching
