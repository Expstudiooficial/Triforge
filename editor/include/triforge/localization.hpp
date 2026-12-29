#pragma once
#include <iosfwd>
#include <string>
#include <string_view>
#include <vector>
#include <unordered_map>
namespace triforge::editor {
struct LanguageInfo {std::string id,name;std::size_t translated=0;};
class Localization {
public:
    Localization();
    const std::string& current() const noexcept {return current_;}
    bool select(std::string_view id);
    std::vector<LanguageInfo> languages() const;
    const char* text(const char* english) const;
    // Keep ImGui interaction identity independent of language.
    std::string label(const char* english) const;
    // Versioned, bounded UTF-8 data-only catalog. English fallback for missing keys.
    bool addPack(std::istream&,std::string& error);
    std::size_t keyCount() const;
    std::string glyphText() const;
private:
    struct Pack {std::string id,name;std::unordered_map<std::string,std::string> values;};
    std::vector<Pack> packs_;
    std::string current_="en";
};
}
