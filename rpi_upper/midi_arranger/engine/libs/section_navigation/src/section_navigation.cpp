#include "section_navigation/section_navigation.hpp"

#include <algorithm>
#include <cctype>

namespace arranger::section_navigation {

namespace {
std::string to_lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
    return s;
}
}  // namespace

const cadenza::arranger::Section* find_section_by_prefix(
    const cadenza::arranger::Style& style, const std::string& prefix) {
    const std::string lower_prefix = to_lower(prefix);
    for (const auto& section : style.sections) {
        if (to_lower(section.name).rfind(lower_prefix, 0) == 0) return &section;
    }
    return nullptr;
}

const cadenza::arranger::Section* find_fill_section(
    const cadenza::arranger::Style& style, const std::string& current_section_name) {
    if (!current_section_name.empty()) {
        const std::string preferred = "fill" + std::string(1, current_section_name.back());
        if (const auto* sec = find_section_by_prefix(style, preferred)) return sec;
    }
    return find_section_by_prefix(style, "fill");
}

const cadenza::arranger::Section* find_section_by_letter(
    const cadenza::arranger::Style& style, const std::string& prefix, char letter) {
    const char upper = static_cast<char>(std::toupper(static_cast<unsigned char>(letter)));
    const std::string exact = prefix + std::string(1, upper);
    for (const auto& section : style.sections) {
        if (section.name == exact) return &section;
    }
    if (upper == 'A') {
        for (const auto& section : style.sections) {
            if (section.name == prefix) return &section;
        }
    }
    return nullptr;
}

const cadenza::arranger::Section* find_transition_fill(
    const cadenza::arranger::Style& style, char from_letter, char to_letter) {
    const char from_upper = static_cast<char>(std::toupper(static_cast<unsigned char>(from_letter)));
    const char to_upper = static_cast<char>(std::toupper(static_cast<unsigned char>(to_letter)));
    const std::string exact = "fill" + std::string(1, from_upper) + std::string(1, to_upper);
    for (const auto& section : style.sections) {
        if (section.name == exact) return &section;
    }
    const std::string same = "fill" + std::string(1, from_upper) + std::string(1, from_upper);
    for (const auto& section : style.sections) {
        if (section.name == same) return &section;
    }
    return nullptr;
}

}  // namespace arranger::section_navigation
