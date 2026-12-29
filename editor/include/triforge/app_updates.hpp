#pragma once
#include <compare>
#include <cstdint>
#include <utility>
#include <filesystem>
#include <future>
#include <iosfwd>
#include <optional>
#include <string>
#include <string_view>
namespace triforge::editor {
inline constexpr char editorVersion[]="0.1.0";
inline constexpr char productId[]="triforge-editor";
struct AppVersion {
    unsigned major=0,minor=0,patch=0;
    auto operator<=>(const AppVersion&) const=default;
    std::string str() const;
    static std::optional<AppVersion> parse(std::string_view);
};
std::string currentPlatform();
struct AppDataPaths {std::filesystem::path root,projects,exports,settings,updates;};
std::filesystem::path defaultDataRoot();
std::optional<AppDataPaths> prepareDataPaths(const std::filesystem::path&,std::string& error);
enum class UpdateState { NotConfigured, Checking, Current, Available, Older, Error };
struct UpdateArtifact {
    std::string kind,url,sha256;
    std::uint32_t versionCode=0; // Android metadata; installer must compare installed code independently.
};
struct UpdateResult {
    UpdateState state=UpdateState::NotConfigured;
    std::string version,notes,error;
    std::optional<UpdateArtifact> artifact;
    UpdateResult()=default;
    UpdateResult(UpdateState s,std::string v,std::string n,std::string e,std::optional<UpdateArtifact> a={})
        :state(s),version(std::move(v)),notes(std::move(n)),error(std::move(e)),artifact(std::move(a)){}
};
UpdateResult checkLatestJson(std::string_view,AppVersion installed,std::string_view platform);
UpdateResult checkManifest(std::istream&,AppVersion installed,std::string_view platform);
UpdateResult checkManifestFile(const std::filesystem::path&,AppVersion installed,std::string_view platform);
bool validHttpsFeed(std::string_view);
UpdateResult checkManifestHttps(const std::string&,AppVersion installed,std::string_view platform);
struct UpdateSource {std::string https;std::filesystem::path local;};
class UpdateChecker {
public:
    bool start(UpdateSource);
    bool poll();
    const UpdateResult& result() const{return result_;}
private:
    UpdateResult result_;
    std::future<UpdateResult> pending_;
};
}
