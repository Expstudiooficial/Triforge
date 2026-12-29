#include "triforge/providers.hpp"
#include <curl/curl.h>
#include <limits>
#include <memory>
#include <cstring>

namespace triforge::providers {
namespace {
constexpr std::size_t MaxBody=4*1024*1024;
void erase(char* p,std::size_t n) noexcept {
    volatile char* v=p;
    for(std::size_t i=0;i<n;++i) v[i]=0;
}
struct HeaderList {
    curl_slist* list=nullptr;
    ~HeaderList(){
        // libcurl allocates header copies; overwrite ours before freeing.
        for(auto* h=list;h;h=h->next) if(h->data) erase(h->data,std::strlen(h->data));
        curl_slist_free_all(list);
    }
    bool add(const std::string& value) {
        auto* next=curl_slist_append(list,value.c_str());
        if(!next) return false;
        list=next;return true;
    }
};
struct SecretHeader {
    std::string value;
    ~SecretHeader(){erase(value.data(),value.size());}
};
std::size_t writeBody(char* p,std::size_t size,std::size_t count,void* context) {
    auto& out=*static_cast<std::string*>(context);
    if(count && size>std::numeric_limits<std::size_t>::max()/count) return 0;
    const auto n=size*count;
    if(n>MaxBody || out.size()>MaxBody-n) return 0;
    try{out.append(p,n);return n;}catch(...){return 0;}
}
}
Response curlTransport(const Request& r,std::string_view key) {
    if(!r.url.starts_with("https://") || key.empty() || key.size()>8192) return {};
    for(unsigned char c:key) if(c<=0x20||c>=0x7f) return {};
    // Call once before running any concurrent app-level curl operations.
    static const auto init=curl_global_init(CURL_GLOBAL_DEFAULT);
    if(init!=CURLE_OK) return {};
    HeaderList headers;
    SecretHeader authHeader;
    Response out;
    std::unique_ptr<CURL,decltype(&curl_easy_cleanup)> c(curl_easy_init(),curl_easy_cleanup);
    if(!c) return {};
    switch(r.auth) {
        case Auth::Bearer: authHeader.value="Authorization: Bearer ";break;
        case Auth::GoogleKey: authHeader.value="x-goog-api-key: ";break;
        case Auth::AnthropicKey: authHeader.value="x-api-key: ";break;
        default: return {};
    }
    authHeader.value+=key;
    if(!headers.add(authHeader.value) || !headers.add("Accept: application/json") ||
       !headers.add("Content-Type: application/json")) return {};
    if(r.auth==Auth::AnthropicKey&&!headers.add("anthropic-version: 2026-10-21")) return {};
    if(r.auth==Auth::GoogleKey&&r.dialect==Dialect::Interactions&&!headers.add("Api-Revision: 2026-05-20")) return {};
    auto opt=[&](CURLoption option,auto value){return curl_easy_setopt(c.get(),option,value)==CURLE_OK;};
    if(!opt(CURLOPT_URL,r.url.c_str())||
       !opt(CURLOPT_PROTOCOLS_STR,"https")||
       !opt(CURLOPT_REDIR_PROTOCOLS_STR,"https")||
       !opt(CURLOPT_FOLLOWLOCATION,0L)||
       !opt(CURLOPT_SSL_VERIFYPEER,1L)||
       !opt(CURLOPT_SSL_VERIFYHOST,2L)||
       !opt(CURLOPT_PROXY,"")||
       !opt(CURLOPT_VERBOSE,0L)||
       !opt(CURLOPT_NOSIGNAL,1L)||
       !opt(CURLOPT_CONNECTTIMEOUT_MS,10000L)||
       !opt(CURLOPT_TIMEOUT_MS,90000L)||
       !opt(CURLOPT_WRITEFUNCTION,&writeBody)||
       !opt(CURLOPT_WRITEDATA,&out.body)||
       !opt(CURLOPT_HTTPHEADER,headers.list)) return {};
    if(!r.body.empty()) {
        if(!opt(CURLOPT_POST,1L)||!opt(CURLOPT_POSTFIELDS,r.body.data())||
           !opt(CURLOPT_POSTFIELDSIZE_LARGE,static_cast<curl_off_t>(r.body.size()))) return {};
    }
    if(curl_easy_perform(c.get())!=CURLE_OK) return {};
    long status=0;
    if(curl_easy_getinfo(c.get(),CURLINFO_RESPONSE_CODE,&status)!=CURLE_OK) return {};
    out.status=static_cast<int>(status);
    // Drop server-generated error text; it could echo sensitive data.
    if(out.status<200||out.status>=300) {erase(out.body.data(),out.body.size());out.body.clear();}
    // Destroy easy handle while header list is still valid.
    c.reset();
    return out;
}
} // namespace triforge::providers
