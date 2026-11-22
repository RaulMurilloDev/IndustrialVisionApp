#include "industrialvision/ui/i18n.hpp"

namespace industrialvision::i18n {

// The phrase table lives in plain "english", "spanish" pairs split over several files so that each
// part of the application can be reviewed on its own. Later entries win over earlier duplicates.
const std::vector<Entry>& spanishEntries() {
    static const std::vector<Entry> entries = {
#if __has_include("i18n/es_shell.inc")
#include "i18n/es_shell.inc"
#endif
#if __has_include("i18n/es_main_a.inc")
#include "i18n/es_main_a.inc"
#endif
#if __has_include("i18n/es_main_b.inc")
#include "i18n/es_main_b.inc"
#endif
#if __has_include("i18n/es_main_c.inc")
#include "i18n/es_main_c.inc"
#endif
#if __has_include("i18n/es_main_d.inc")
#include "i18n/es_main_d.inc"
#endif
#if __has_include("i18n/es_teaching.inc")
#include "i18n/es_teaching.inc"
#endif
#if __has_include("i18n/es_backend.inc")
#include "i18n/es_backend.inc"
#endif
    };
    return entries;
}

}  // namespace industrialvision::i18n
