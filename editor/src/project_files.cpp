#include "triforge/project_files.hpp"
#include <chrono>
#include <fstream>
#include <system_error>
namespace triforge::editor {
namespace fs=std::filesystem;
bool writeProjectFile(const fs::path& target,const std::function<bool(std::ostream&)>& writer,std::string& error){
    error.clear();
    if(target.empty()||target.filename().empty()){error="Enter a file path";return false;}
    std::error_code ec;
    auto status=fs::symlink_status(target,ec);
    if(ec&&ec!=std::errc::no_such_file_or_directory){error="Cannot inspect destination: "+ec.message();return false;}
    if(fs::exists(status)&&!fs::is_regular_file(status)){error="Destination must be a regular file";return false;}
    auto parent=target.parent_path();if(parent.empty())parent=".";
    const auto nonce=std::chrono::steady_clock::now().time_since_epoch().count();
    struct Stage {fs::path dir;~Stage(){if(!dir.empty()){std::error_code e;fs::remove(dir/"content",e);fs::remove(dir,e);}}} stage;
    for(int i=0;i<32;++i){
        auto path=parent/(".triforge-save-"+std::to_string(nonce)+"-"+std::to_string(i));
        ec.clear();
        if(fs::create_directory(path,ec)){stage.dir=std::move(path);break;}
        if(ec&&ec!=std::errc::file_exists){error="Cannot stage save: "+ec.message();return false;}
    }
    if(stage.dir.empty()){error="Cannot reserve a temporary save directory";return false;}
    try{
        std::ofstream out(stage.dir/"content",std::ios::binary);
        if(!out||!writer(out)){if(error.empty())error="Serialization failed; existing file preserved";return false;}
        out.flush();out.close();
        if(!out){error="Write failed; existing file preserved";return false;}
        fs::rename(stage.dir/"content",target,ec);
        if(ec){error="Cannot replace destination: "+ec.message();return false;}
        return true;
    }catch(const std::exception& e){error=std::string("Save failed: ")+e.what();return false;}
}
bool ProjectFiles::save(const Document& d,const fs::path& path,std::string& error){
    if(!writeProjectFile(path,[&](std::ostream& out){return d.save(out);},error))return false;
    markBaseline(d);return true;
}
bool ProjectFiles::load(Document& d,const fs::path& path,std::string& error){
    error.clear();
    std::error_code ec;
    if(!fs::is_regular_file(path,ec)){error="Project file is not a regular file";return false;}
    std::ifstream in(path,std::ios::binary);
    if(!in){error="Unable to open project";return false;}
    Document candidate;
    if(!candidate.load(in,error))return false;
    d=std::move(candidate);markBaseline(d);return true;
}
}
