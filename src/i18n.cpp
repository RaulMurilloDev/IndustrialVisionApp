#include "industrialvision/ui/i18n.hpp"

#include <algorithm>

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QApplication>
#include <QComboBox>
#include <QEvent>
#include <QGroupBox>
#include <QHash>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QObject>
#include <QRegularExpression>
#include <QSettings>
#include <QTabBar>
#include <QTabWidget>
#include <QTableWidget>
#include <QTimer>
#include <QWidget>

namespace industrialvision::i18n {

namespace {

constexpr int kItemEnglishRole = Qt::UserRole + 900;
constexpr int kItemTranslatedRole = Qt::UserRole + 901;
constexpr int kMaxCacheEntries = 20000;

struct Template {
    QRegularExpression pattern;
    QString spanish;
};

struct Dictionary {
    QHash<QString, QString> exact;
    std::vector<Template> templates;
};

bool hasPlaceholder(const QString& text) {
    for (int i = 0; i + 1 < text.size(); ++i) {
        if (text[i] == '%' && text[i + 1].isDigit()) {
            return true;
        }
    }
    return false;
}

const Dictionary& dictionary() {
    static const Dictionary built = [] {
        Dictionary result;
        for (const Entry& entry : spanishEntries()) {
            const QString english = QString::fromUtf8(entry.english);
            const QString spanish = QString::fromUtf8(entry.spanish);
            if (!hasPlaceholder(english)) {
                result.exact.insert(english, spanish);
                continue;
            }
            QString expression = QRegularExpression::escape(english);
            for (int n = 1; n <= 9; ++n) {
                expression.replace(QString("%%1").arg(n), QStringLiteral("(.*?)"));
            }
            Template item;
            item.pattern = QRegularExpression("^" + expression + "$",
                                              QRegularExpression::DotMatchesEverythingOption);
            item.spanish = spanish;
            if (item.pattern.isValid()) {
                result.templates.push_back(std::move(item));
            }
        }
        // Longest (most specific) templates first so that short generic ones never shadow them.
        std::stable_sort(result.templates.begin(), result.templates.end(),
                         [](const Template& a, const Template& b) {
                             return a.pattern.pattern().size() > b.pattern.pattern().size();
                         });
        return result;
    }();
    return built;
}

QString fillTemplate(const QString& spanish, const QRegularExpressionMatch& match) {
    QString out;
    for (int i = 0; i < spanish.size(); ++i) {
        if (spanish[i] == '%' && i + 1 < spanish.size() && spanish[i + 1].isDigit()) {
            out += match.captured(spanish[i + 1].digitValue());
            ++i;
        } else {
            out += spanish[i];
        }
    }
    return out;
}

bool hasLetters(const QString& text) {
    return std::any_of(text.begin(), text.end(), [](QChar c) { return c.isLetter(); });
}

QString translateCore(const QString& text, int depth);

QString translateParts(const QString& text, const QString& separator, int depth) {
    if (!text.contains(separator)) {
        return text;
    }
    QStringList parts = text.split(separator);
    for (QString& part : parts) {
        part = translateCore(part, depth + 1);
    }
    return parts.join(separator);
}

QString translateCore(const QString& text, int depth) {
    if (text.isEmpty() || !hasLetters(text) || depth > 4) {
        return text;
    }
    const Dictionary& dict = dictionary();
    const auto exact = dict.exact.constFind(text);
    if (exact != dict.exact.constEnd()) {
        return exact.value();
    }
    for (const Template& item : dict.templates) {
        const QRegularExpressionMatch match = item.pattern.match(text);
        if (match.hasMatch()) {
            return fillTemplate(item.spanish, match);
        }
    }
    // Composite messages are assembled from separate phrases; translate each piece.
    for (const QString separator : {QStringLiteral("\n"), QStringLiteral("  •  "), QStringLiteral(" — "),
                                    QStringLiteral(". "), QStringLiteral(": ")}) {
        if (text.contains(separator)) {
            const QString joined = translateParts(text, separator, depth);
            if (joined != text) {
                return joined;
            }
        }
    }
    return text;
}

Language g_language = Language::English;
QHash<QString, QString> g_cache;

QString translateUncached(const QString& text) {
    // Keep surrounding whitespace (labels often end with a space or colon spacing).
    int start = 0;
    int end = text.size();
    while (start < end && text[start].isSpace()) ++start;
    while (end > start && text[end - 1].isSpace()) --end;
    if (start == 0 && end == text.size()) {
        return translateCore(text, 0);
    }
    return text.left(start) + translateCore(text.mid(start, end - start), 0) + text.mid(end);
}

// Each translated property remembers the English text it came from, so the language can be switched
// back and any text that code rewrites later is treated as new English source text.
template <typename Getter, typename Setter>
void syncProperty(QObject* object, const char* key, const QString& current, Setter set) {
    const QByteArray english_key = QByteArray("_i18n_en_") + key;
    const QByteArray translated_key = QByteArray("_i18n_tr_") + key;
    const QVariant stored_english = object->property(english_key.constData());
    const QVariant stored_translated = object->property(translated_key.constData());
    if (stored_english.isValid() && current == stored_translated.toString()) {
        const QString desired = g_language == Language::Spanish ? translate(stored_english.toString())
                                                               : stored_english.toString();
        if (g_language == Language::English) {
            object->setProperty(english_key.constData(), QVariant());
            object->setProperty(translated_key.constData(), QVariant());
        } else {
            object->setProperty(translated_key.constData(), desired);
        }
        if (desired != current) {
            set(desired);
        }
        return;
    }
    if (stored_english.isValid()) {
        object->setProperty(english_key.constData(), QVariant());
        object->setProperty(translated_key.constData(), QVariant());
    }
    if (g_language != Language::Spanish) {
        return;
    }
    const QString translated = translate(current);
    if (translated != current) {
        object->setProperty(english_key.constData(), current);
        object->setProperty(translated_key.constData(), translated);
        set(translated);
    }
}

void syncItem(QTableWidgetItem* item) {
    if (!item) {
        return;
    }
    const QString current = item->text();
    const QVariant stored_english = item->data(kItemEnglishRole);
    const QVariant stored_translated = item->data(kItemTranslatedRole);
    if (stored_english.isValid() && current == stored_translated.toString()) {
        if (g_language == Language::English) {
            item->setText(stored_english.toString());
            item->setData(kItemEnglishRole, QVariant());
            item->setData(kItemTranslatedRole, QVariant());
        } else {
            const QString desired = translate(stored_english.toString());
            if (desired != current) {
                item->setText(desired);
                item->setData(kItemTranslatedRole, desired);
            }
        }
        return;
    }
    if (stored_english.isValid()) {
        item->setData(kItemEnglishRole, QVariant());
        item->setData(kItemTranslatedRole, QVariant());
    }
    if (g_language != Language::Spanish) {
        return;
    }
    const QString translated = translate(current);
    if (translated != current) {
        item->setData(kItemEnglishRole, current);
        item->setData(kItemTranslatedRole, translated);
        item->setText(translated);
    }
}

void syncListItem(QListWidgetItem* item) {
    if (!item) {
        return;
    }
    const QString current = item->text();
    const QVariant stored_english = item->data(kItemEnglishRole);
    const QVariant stored_translated = item->data(kItemTranslatedRole);
    if (stored_english.isValid() && current == stored_translated.toString()) {
        if (g_language == Language::English) {
            item->setText(stored_english.toString());
            item->setData(kItemEnglishRole, QVariant());
            item->setData(kItemTranslatedRole, QVariant());
        } else {
            const QString desired = translate(stored_english.toString());
            if (desired != current) {
                item->setText(desired);
                item->setData(kItemTranslatedRole, desired);
            }
        }
        return;
    }
    if (stored_english.isValid()) {
        item->setData(kItemEnglishRole, QVariant());
        item->setData(kItemTranslatedRole, QVariant());
    }
    if (g_language != Language::Spanish) {
        return;
    }
    const QString translated = translate(current);
    if (translated != current) {
        item->setData(kItemEnglishRole, current);
        item->setData(kItemTranslatedRole, translated);
        item->setText(translated);
    }
}

void syncWidget(QWidget* widget) {
    if (!widget) {
        return;
    }
    if (widget->isWindow()) {
        syncProperty<void>(widget, "windowTitle", widget->windowTitle(),
                           [widget](const QString& text) { widget->setWindowTitle(text); });
    }
    if (!widget->toolTip().isEmpty()) {
        syncProperty<void>(widget, "toolTip", widget->toolTip(),
                           [widget](const QString& text) { widget->setToolTip(text); });
    }
    if (auto* label = qobject_cast<QLabel*>(widget)) {
        if (!label->text().isEmpty()) {
            syncProperty<void>(label, "text", label->text(),
                               [label](const QString& text) { label->setText(text); });
        }
    } else if (auto* button = qobject_cast<QAbstractButton*>(widget)) {
        if (!button->text().isEmpty()) {
            syncProperty<void>(button, "text", button->text(),
                               [button](const QString& text) { button->setText(text); });
        }
    } else if (auto* group = qobject_cast<QGroupBox*>(widget)) {
        syncProperty<void>(group, "title", group->title(),
                           [group](const QString& text) { group->setTitle(text); });
    } else if (auto* edit = qobject_cast<QLineEdit*>(widget)) {
        if (!edit->placeholderText().isEmpty()) {
            syncProperty<void>(edit, "placeholder", edit->placeholderText(),
                               [edit](const QString& text) { edit->setPlaceholderText(text); });
        }
    } else if (auto* combo = qobject_cast<QComboBox*>(widget)) {
        for (int i = 0; i < combo->count(); ++i) {
            const QString key = QString("combo%1").arg(i);
            syncProperty<void>(combo, key.toLatin1().constData(), combo->itemText(i),
                               [combo, i](const QString& text) { combo->setItemText(i, text); });
        }
    } else if (auto* tabs = qobject_cast<QTabWidget*>(widget)) {
        for (int i = 0; i < tabs->count(); ++i) {
            const QString key = QString("tab%1").arg(i);
            syncProperty<void>(tabs, key.toLatin1().constData(), tabs->tabText(i),
                               [tabs, i](const QString& text) { tabs->setTabText(i, text); });
        }
    } else if (auto* table = qobject_cast<QTableWidget*>(widget)) {
        for (int column = 0; column < table->columnCount(); ++column) {
            syncItem(table->horizontalHeaderItem(column));
        }
        for (int row = 0; row < table->rowCount(); ++row) {
            syncItem(table->verticalHeaderItem(row));
            for (int column = 0; column < table->columnCount(); ++column) {
                syncItem(table->item(row, column));
            }
        }
    } else if (auto* list = qobject_cast<QListWidget*>(widget)) {
        for (int row = 0; row < list->count(); ++row) {
            syncListItem(list->item(row));
        }
    }
}

void syncTree(QWidget* root) {
    if (!root) {
        return;
    }
    syncWidget(root);
    const auto children = root->findChildren<QWidget*>();
    for (QWidget* child : children) {
        syncWidget(child);
    }
}

class Watcher : public QObject {
public:
    explicit Watcher(QObject* parent) : QObject(parent) {
        timer_.setInterval(400);
        QObject::connect(&timer_, &QTimer::timeout, this, [] {
            for (QWidget* top : QApplication::topLevelWidgets()) {
                syncTree(top);
            }
        });
    }

    void sweepNow() {
        for (QWidget* top : QApplication::topLevelWidgets()) {
            syncTree(top);
        }
    }

    void update() {
        // Spanish needs the periodic pass for text that code rewrites; English only needs one restore pass.
        if (g_language == Language::Spanish) {
            timer_.start();
        } else {
            timer_.stop();
        }
        sweepNow();
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (g_language != Language::Spanish) {
            return false;
        }
        const QEvent::Type type = event->type();
        if (type != QEvent::Show && type != QEvent::Paint) {
            return false;
        }
        auto* widget = qobject_cast<QWidget*>(watched);
        if (!widget) {
            return false;
        }
        if (type == QEvent::Show) {
            syncTree(widget);
            // Qt positions and sizes transient popups, including combo box lists.
            if (widget->isWindow() && widget->windowType() != Qt::Popup && widget->layout()) {
                QTimer::singleShot(0, widget, [widget] { widget->adjustSize(); });
            }
        } else if (qobject_cast<QLabel*>(widget) || qobject_cast<QAbstractButton*>(widget)) {
            syncWidget(widget);
        }
        return false;
    }

private:
    QTimer timer_;
};

Watcher* g_watcher = nullptr;

}  // namespace

Language language() {
    return g_language;
}

QString translate(const QString& english) {
    if (g_language != Language::Spanish || english.isEmpty()) {
        return english;
    }
    const auto cached = g_cache.constFind(english);
    if (cached != g_cache.constEnd()) {
        return cached.value();
    }
    const QString translated = translateUncached(english);
    if (g_cache.size() >= kMaxCacheEntries) {
        g_cache.clear();
    }
    g_cache.insert(english, translated);
    return translated;
}

void retranslate(QWidget* root) {
    syncTree(root);
}

void setLanguage(Language language) {
    g_language = language;
    QSettings().setValue("ui/language", language == Language::Spanish ? "es" : "en");
    g_cache.clear();
    if (g_watcher) {
        g_watcher->update();
    }
}

void install(QApplication& app) {
    g_watcher = new Watcher(&app);
    app.installEventFilter(g_watcher);
    g_language = QSettings().value("ui/language", "en").toString() == "es" ? Language::Spanish
                                                                           : Language::English;
    g_watcher->update();
}

}  // namespace industrialvision::i18n
