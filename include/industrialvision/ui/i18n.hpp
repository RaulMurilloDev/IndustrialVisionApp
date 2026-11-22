#pragma once

#include <vector>

#include <QString>

class QApplication;
class QWidget;

namespace industrialvision::i18n {

enum class Language { English, Spanish };

struct Entry {
    const char* english;
    const char* spanish;
};

// Spanish phrase table (english text -> spanish text). A phrase may contain %1..%9 placeholders;
// the same placeholders must appear in the translation.
const std::vector<Entry>& spanishEntries();

Language language();

// Switches every open widget to `language` and remembers the choice for the next start.
void setLanguage(Language language);

// Installs the widget watcher that translates text as it appears. Call once after QApplication exists;
// the saved language is applied immediately.
void install(QApplication& app);

// English source text -> text in the active language (unchanged for English or unknown phrases).
QString translate(const QString& english);

// Re-applies the active language to one widget tree (used for dialogs created later).
void retranslate(QWidget* root);

}  // namespace industrialvision::i18n
