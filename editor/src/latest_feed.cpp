#include "triforge/app_updates.hpp"
#include <algorithm>
#include <charconv>
#include <map>
#include <limits>
namespace triforge::editor {
namespace {
// Purpose-built bounded reader for the v1 update manifest schema: objects,
// strings, unsigned integers, no arrays or executable content. Duplicate
// keys, invalid UTF-8/escapes, trailing text and excessive depth are errors.
struct Node{
    enum class Type {Object,String,Number} type=Type::Object;
    std::map<std::string,Node> fields;
    std::string text;
    std::uint32_t number=0;
};
class Reader{
    std::string_view s;std::size_t i=0,fields=0;
    void space(){while(i<s.size()&&(s[i]==' '||s[i]=='\r'||s[i]=='\n'||s[i]=='\t'))++i;}
    bool take(char c){space();if(i<s.size()&&s[i]==c){++i;return true;}return false;}
    static int hex(char c){
        if(c>='0'&&c<='9')return c-'0';
        if(c>='a'&&c<='f')return c-'a'+10;
        if(c>='A'&&c<='F')return c-'A'+10;
        return -1;
    }
    bool codeUnit(unsigned& v){
        v=0;if(s.size()-i<4)return false;
        for(int n=0;n<4;++n){int d=hex(s[i++]);if(d<0)return false;v=(v<<4)|unsigned(d);}return true;
    }
    static void encode(std::string& out,unsigned c){
        if(c<0x80)out+=char(c);
        else if(c<0x800){out+=char(0xc0|(c>>6));out+=char(0x80|(c&63));}
        else if(c<0x10000){out+=char(0xe0|(c>>12));out+=char(0x80|((c>>6)&63));out+=char(0x80|(c&63));}
        else {out+=char(0xf0|(c>>18));out+=char(0x80|((c>>12)&63));out+=char(0x80|((c>>6)&63));out+=char(0x80|(c&63));}
    }
    bool rawUtf8(std::string& out,unsigned char c){
        unsigned n=0,value=0,min=0;
        if((c&0xe0)==0xc0){n=1;value=c&31;min=0x80;}
        else if((c&0xf0)==0xe0){n=2;value=c&15;min=0x800;}
        else if((c&0xf8)==0xf0){n=3;value=c&7;min=0x10000;}
        else return false;
        if(n>s.size()-i)return false;
        while(n--){unsigned char d=s[i++];if((d&0xc0)!=0x80)return false;value=(value<<6)|(d&63);}
        if(value<min||value>0x10ffff||(value>=0xd800&&value<=0xdfff))return false;
        encode(out,value);return true;
    }
    bool string(std::string& out){
        if(!take('"'))return false;
        while(i<s.size()){
            unsigned char c=s[i++];
            if(c=='"')return true;
            if(c<32)return false;
            if(c=='\\'){
                if(i==s.size())return false;
                switch(s[i++]){
                    case '"':out+='"';break;case '\\':out+='\\';break;case '/':out+='/';break;
                    case 'n':out+='\n';break;case 'r':out+='\r';break;case 't':out+='\t';break;
                    case 'b':out+='\b';break;case 'f':out+='\f';break;
                    case 'u':{
                        unsigned cp=0;if(!codeUnit(cp))return false;
                        if(cp>=0xd800&&cp<=0xdbff){
                            if(s.size()-i<2||s[i++]!='\\'||s[i++]!='u')return false;
                            unsigned low=0;if(!codeUnit(low)||low<0xdc00||low>0xdfff)return false;
                            cp=0x10000+((cp-0xd800)<<10)+(low-0xdc00);
                        }else if(cp>=0xdc00&&cp<=0xdfff)return false;
                        encode(out,cp);break;
                    }
                    default:return false;
                }
            }else if(c<128)out+=char(c);
            else if(!rawUtf8(out,c))return false;
            if(out.size()>4096)return false;
        }
        return false;
    }
    bool value(Node& node,unsigned depth){
        space();if(i==s.size()||depth>5)return false;
        if(s[i]=='{'){
            node.type=Node::Type::Object;++i;if(take('}'))return true;
            for(;;){
                if(++fields>180)return false;
                std::string key;Node child;
                if(!string(key)||key.empty()||key.size()>80||!take(':')||!value(child,depth+1))return false;
                if(!node.fields.emplace(std::move(key),std::move(child)).second)return false;
                if(take('}'))return true;
                if(!take(','))return false;
            }
        }
        if(s[i]=='"'){node.type=Node::Type::String;return string(node.text);}
        auto start=i;while(i<s.size()&&s[i]>='0'&&s[i]<='9')++i;
        if(start==i||i-start>10||(i-start>1&&s[start]=='0'))return false;
        node.type=Node::Type::Number;
        const auto result=std::from_chars(s.data()+start,s.data()+i,node.number);
        return result.ec==std::errc{}&&result.ptr==s.data()+i;
    }
public:
    explicit Reader(std::string_view input):s(input){}
    bool parse(Node& root){if(!value(root,0))return false;space();return i==s.size();}
};
const Node* field(const Node& n,const char* key,Node::Type type){
    if(n.type!=Node::Type::Object)return nullptr;
    auto it=n.fields.find(key);
    return it!=n.fields.end()&&it->second.type==type?&it->second:nullptr;
}
bool knownFields(const Node& n,std::initializer_list<std::string_view> names){
    if(n.type!=Node::Type::Object)return false;
    for(const auto& [key,v]:n.fields)if(std::find(names.begin(),names.end(),key)==names.end())return false;
    return true;
}
UpdateResult fail(const char* msg){return {UpdateState::Error,{},{},msg};}
bool validPlatform(std::string_view key){
    return key=="windows-x64"||key=="windows-arm64"||key=="android-arm64"||key=="android-x64"||
        key=="linux-x64"||key=="linux-arm64"||key=="macos-arm64"||key=="macos-x64";
}
bool validKind(std::string_view platform,std::string_view kind){
    if(platform.starts_with("windows-"))return kind=="msix"||kind=="msi"||kind=="exe";
    if(platform.starts_with("android-"))return kind=="apk";
    if(platform.starts_with("linux-"))return kind=="appimage"||kind=="tar.gz";
    if(platform.starts_with("macos-"))return kind=="pkg"||kind=="dmg";
    return false;
}
bool safeNotes(std::string_view s){
    return std::none_of(s.begin(),s.end(),[](unsigned char c){return (c<32&&c!='\n'&&c!='\t'&&c!='\r')||c==127;});
}
}
UpdateResult checkLatestJson(std::string_view input,AppVersion installed,std::string_view platform){
    if(input.size()>32768)return fail("Update manifest too large");
    Node root;if(!Reader(input).parse(root)||!knownFields(root,{"schema","product","channel","platforms"}))return fail("Invalid latest.json structure");
    const auto schema=field(root,"schema",Node::Type::Number),product=field(root,"product",Node::Type::String),
        channel=field(root,"channel",Node::Type::String),platforms=field(root,"platforms",Node::Type::Object);
    if(!schema||schema->number!=1||!product||product->text!=productId||!channel||channel->text!="stable"||!platforms||platforms->fields.empty())
        return fail("Update schema, product or channel mismatch");
    std::optional<UpdateResult> result;
    for(const auto& [key,entry]:platforms->fields){
        if(!validPlatform(key)||!knownFields(entry,{"version","package_kind","artifact_url","sha256","version_code","notes"}))return fail("Invalid platform entry in latest.json");
        auto version=field(entry,"version",Node::Type::String),kind=field(entry,"package_kind",Node::Type::String),
            url=field(entry,"artifact_url",Node::Type::String),sha=field(entry,"sha256",Node::Type::String),
            notes=field(entry,"notes",Node::Type::String),code=field(entry,"version_code",Node::Type::Number);
        const auto parsed=version?AppVersion::parse(version->text):std::nullopt;
        if(!parsed||!kind||!validKind(key,kind->text)||!url||!validHttpsFeed(url->text)||!sha||
           sha->text.size()!=64||!std::all_of(sha->text.begin(),sha->text.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');}))
            return fail("Invalid package metadata in latest.json");
        if(entry.fields.contains("notes")&&(!notes||!safeNotes(notes->text)))return fail("Invalid release notes");
        if(key.starts_with("android-")){
            if(!code||code->number==0||code->number>2100000000U)return fail("Android version_code missing or invalid");
        }else if(entry.fields.contains("version_code"))return fail("version_code is Android-only");
        if(key!=platform)continue;
        auto state=*parsed>installed?UpdateState::Available:*parsed==installed?UpdateState::Current:UpdateState::Older;
        result=UpdateResult{state,parsed->str(),notes?notes->text:"",{},UpdateArtifact{kind->text,url->text,sha->text,code?code->number:0}};
    }
    return result?*result:fail("No release for this platform");
}
}
