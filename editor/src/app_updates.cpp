#include "triforge/app_updates.hpp"
#include <charconv>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <algorithm>
#ifdef TRIFORGE_HAS_CURL
#include <curl/curl.h>
#endif
namespace triforge::editor {
namespace fs=std::filesystem;
namespace {
UpdateResult fail(std::string e){return {UpdateState::Error,{},{},std::move(e)};}
bool printable(std::string_view s){return std::none_of(s.begin(),s.end(),[](unsigned char c){return c<32||c==127;});}
constexpr std::size_t manifestLimit=32768;
}
std::string AppVersion::str() const{return std::to_string(major)+"."+std::to_string(minor)+"."+std::to_string(patch);}
std::optional<AppVersion> AppVersion::parse(std::string_view s){
    AppVersion v;unsigned* fields[]={&v.major,&v.minor,&v.patch};
    for(int i=0;i<3;++i){
        auto dot=s.find('.');if((i<2&&dot==s.npos)||(i==2&&dot!=s.npos))return {};
        auto part=s.substr(0,dot);if(part.empty()||part.size()>6||(part.size()>1&&part[0]=='0'))return {};
        if(!std::all_of(part.begin(),part.end(),[](char c){return c>='0'&&c<='9';}))return {};
        auto parsed=std::from_chars(part.data(),part.data()+part.size(),*fields[i]);
        if(parsed.ec!=std::errc{}||parsed.ptr!=part.data()+part.size())return {};
        if(i<2)s.remove_prefix(dot+1);
    }
    return v;
}
std::string currentPlatform(){
#if defined(__ANDROID__)
    std::string os="android";
#elif defined(_WIN32)
    std::string os="windows";
#elif defined(__linux__)
    std::string os="linux";
#elif defined(__APPLE__)
    std::string os="macos";
#else
    std::string os="unsupported";
#endif
#if defined(__aarch64__)||defined(_M_ARM64)
    return os+"-arm64";
#elif defined(__x86_64__)||defined(_M_X64)
    return os+"-x64";
#else
    return os+"-unsupported";
#endif
}
fs::path defaultDataRoot(){
#ifdef __ANDROID__
    // Android host must pass its app-private filesDir via --data-dir.
    return {};
#elif defined(_WIN32)
    if(auto p=std::getenv("LOCALAPPDATA");p&&*p){fs::path base(p);if(base.is_absolute())return base/"TriForge"/"Editor";}
#else
    if(auto p=std::getenv("XDG_DATA_HOME");p&&*p){fs::path base(p);if(base.is_absolute())return base/"triforge-editor";}
    if(auto p=std::getenv("HOME");p&&*p){fs::path base(p);if(base.is_absolute())return base/".local"/"share"/"triforge-editor";}
#endif
    return {};
}
std::optional<AppDataPaths> prepareDataPaths(const fs::path& root,std::string& error){
    error.clear();
    if(root.empty()||!root.is_absolute()){error="An absolute user data directory is required";return {};}
    AppDataPaths p{root,root/"projects",root/"exports",root/"settings",root/"updates"};
    for(const auto& dir:{p.root,p.projects,p.exports,p.settings,p.updates}){
        std::error_code ec;
        fs::create_directories(dir,ec);
        if(ec||!fs::is_directory(dir,ec)||ec){error="Cannot prepare user data directory: "+dir.string();return {};}
    }
    return p;
}
UpdateResult checkManifest(std::istream& source,AppVersion installed,std::string_view platform){
    std::string text;char ch;
    while(source.get(ch)){if(text.size()>=manifestLimit)return fail("Update manifest too large");text+=ch;}
    if(source.bad())return fail("Cannot read update manifest");
    const auto first=text.find_first_not_of(" \t\r\n");
    if(first!=std::string::npos&&text[first]=='{')return checkLatestJson(text,installed,platform);
    std::istringstream lines(text);std::string line;
    auto read=[&](){if(!std::getline(lines,line))return false;if(!line.empty()&&line.back()=='\r')line.pop_back();return true;};
    if(!read()||line!="TFUPDATE 1")return fail("Unsupported update manifest");
    std::unordered_map<std::string,std::string> values;
    while(read()){
        if(line.empty()||line[0]=='#')continue;
        auto at=line.find('=');if(at==line.npos)return fail("Malformed update field");
        auto key=line.substr(0,at),val=line.substr(at+1);
        if(key!="product"&&key!="platform"&&key!="version"&&key!="channel"&&key!="notes")return fail("Unknown update field");
        if(val.empty()||val.size()>4096||!printable(val)||!values.emplace(key,val).second)return fail("Invalid or duplicate update field");
    }
    if(values["product"]!=productId||values["channel"]!="stable"||values["platform"]!=platform)return fail("Update product, channel or platform mismatch");
    auto version=AppVersion::parse(values["version"]);if(!version)return fail("Invalid update version");
    UpdateResult result;result.version=version->str();result.notes=values["notes"];
    result.state=*version>installed?UpdateState::Available:*version==installed?UpdateState::Current:UpdateState::Older;
    return result;
}
UpdateResult checkManifestFile(const fs::path& path,AppVersion installed,std::string_view platform){
    std::error_code ec;if(!fs::is_regular_file(path,ec)||ec)return fail("Update manifest is not a regular file");
    std::ifstream input(path,std::ios::binary);if(!input)return fail("Cannot open update manifest");
    return checkManifest(input,installed,platform);
}
bool validHttpsFeed(std::string_view s){
    if(!s.starts_with("https://")||s.size()>2048||!printable(s)||s.find(' ')!=s.npos||s.find('\\')!=s.npos||s.find('#')!=s.npos)return false;
    auto host=s.substr(8);auto slash=host.find_first_of("/?");host=host.substr(0,slash);
    return !host.empty()&&host.find('@')==host.npos&&host.find('%')==host.npos;
}
UpdateResult checkManifestHttps(const std::string& url,AppVersion installed,std::string_view platform){
    if(!validHttpsFeed(url))return fail("Only HTTPS update feeds without credentials are supported");
#ifdef TRIFORGE_HAS_CURL
    static const bool initialized=curl_global_init(CURL_GLOBAL_DEFAULT)==CURLE_OK;
    if(!initialized)return fail("Cannot initialize HTTPS update transport");
    CURL* handle=curl_easy_init();if(!handle)return fail("Cannot create HTTPS update request");
    std::string body;
    auto write=[](char* data,std::size_t size,std::size_t count,void* context)->std::size_t{
        auto& body=*static_cast<std::string*>(context);
        if(size&&count>(manifestLimit-body.size())/size)return 0;
        auto bytes=size*count;try{body.append(data,bytes);return bytes;}catch(...){return 0;}
    };
    curl_easy_setopt(handle,CURLOPT_URL,url.c_str());
#if LIBCURL_VERSION_NUM >= 0x075500
    curl_easy_setopt(handle,CURLOPT_PROTOCOLS_STR,"https");
#else
    curl_easy_setopt(handle,CURLOPT_PROTOCOLS,CURLPROTO_HTTPS);
#endif
    curl_easy_setopt(handle,CURLOPT_FOLLOWLOCATION,0L);
    curl_easy_setopt(handle,CURLOPT_SSL_VERIFYPEER,1L);
    curl_easy_setopt(handle,CURLOPT_SSL_VERIFYHOST,2L);
    curl_easy_setopt(handle,CURLOPT_CONNECTTIMEOUT_MS,3000L);
    curl_easy_setopt(handle,CURLOPT_TIMEOUT_MS,8000L);
    curl_easy_setopt(handle,CURLOPT_NOSIGNAL,1L);
    curl_easy_setopt(handle,CURLOPT_USERAGENT,"TriForge-Editor-Update");
    curl_easy_setopt(handle,CURLOPT_WRITEFUNCTION,+write);
    curl_easy_setopt(handle,CURLOPT_WRITEDATA,&body);
    auto code=curl_easy_perform(handle);long http=0;curl_easy_getinfo(handle,CURLINFO_RESPONSE_CODE,&http);
    curl_easy_cleanup(handle);
    if(code!=CURLE_OK||http!=200)return fail("HTTPS update manifest unavailable");
    std::istringstream stream(body);return checkManifest(stream,installed,platform);
#else
    (void)installed;(void)platform;return fail("HTTPS updates are not enabled in this build");
#endif
}
bool UpdateChecker::start(UpdateSource source){
    if(pending_.valid())return false;
    if(source.https.empty()&&source.local.empty()){result_={UpdateState::NotConfigured,{},{},{}};return false;}
    if(!source.https.empty()&&!source.local.empty()){result_=fail("Choose exactly one update source");return false;}
    const auto installed=AppVersion::parse(editorVersion).value();const auto platform=currentPlatform();
    result_={UpdateState::Checking,{},{},{}};
    pending_=std::async(std::launch::async,[source=std::move(source),installed,platform](){
        return source.https.empty()?checkManifestFile(source.local,installed,platform):checkManifestHttps(source.https,installed,platform);
    });
    return true;
}
bool UpdateChecker::poll(){
    if(!pending_.valid()||pending_.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return false;
    try{result_=pending_.get();}catch(const std::exception&){result_=fail("Update check failed");}
    return true;
}
}
