#include "triforge/localization.hpp"
#include <algorithm>
#include <istream>
#include <sstream>
#include <utility>
namespace triforge::editor {
namespace {
using Entries=std::unordered_map<std::string,std::string>;
const Entries& slovak(){
    static const Entries values={
        {"New project","Nový projekt"}, {"Create project?","Vytvoriť projekt?"}, {"Create project","Vytvoriť projekt"}, {"Create a new project and replace the unsaved working scene?","Vytvoriť nový projekt a nahradiť neuloženú pracovnú scénu?"}, {"Create a separate project file?","Vytvoriť samostatný súbor projektu?"}, {"Choose a new, unused .tfedit path","Vyber novú, nepoužitú cestu .tfedit"}, {"New project saved","Nový projekt uložený"}, {"New working scene","Nová pracovná scéna"},{"Ready","Pripravené"},{"Editor","Editor"},{"AI / MCP","AI / MCP"},{"objects","objektov"},
        {"Unsaved changes","Neuložené zmeny"},{"Language","Jazyk"},{"+ Cube","+ Kocka"},
        {"+ Empty","+ Prázdny"},{"Undo","Späť"},{"Redo","Znova"},{"Duplicate","Duplikovať"},
        {"Delete","Odstrániť"},{"Play","Spustiť"},{"Gizmos","Ovládače"},{"Move","Posun"},
        {"Rotate","Otočenie"},{"Scale","Mierka"},{"Snap","Krokovanie"},
        {"Move: 0.25 m | Rotate: 15 deg | Scale: 0.1x","Posun: 0,25 m | Otočenie: 15° | Mierka: 0,1×"},
        {"SCENE HIERARCHY","HIERARCHIA SCÉNY"},{"Filter objects...","Filtrovať objekty..."},
        {"Drop here to make root","Presuňte sem pre koreň"},{"Camera","Kamera"},{"Light","Svetlo"},
        {"Mesh","Geometria"},{"Empty","Prázdny"},{"INSPECTOR","INŠPEKTOR"},
        {"Select an object to inspect.","Vyberte objekt."},{"Entity","Entita"},{"TRANSFORM","TRANSFORMÁCIA"},
        {"Local position / Euler XYZ / scale","Lokálna poloha / Euler XYZ / mierka"},
        {"Position","Poloha"},{"Rotation (deg)","Otočenie (°)"},{"COMPONENTS","KOMPONENTY"},
        {"FOV","Zorné pole"},{"Near","Blízko"},{"Far","Ďaleko"},{"Light type","Typ svetla"},
        {"Directional","Smerové"},{"Point","Bodové"},{"Intensity","Intenzita"},{"Light RGB","RGB svetla"},
        {"Range","Dosah"},{"Mesh kind","Typ geometrie"},{"Cube","Kocka"},{"Plane","Rovina"},
        {"Sphere","Guľa"},{"glTF (asset path)","glTF (cesta k súboru)"},{"Asset","Súbor"},
        {"glTF rendering pending","Vykreslenie glTF zatiaľ nie je dostupné"},{"Material","Materiál"},
        {"Albedo RGB","Albedo RGB"},{"Roughness","Drsnosť"},{"Metallic","Kovovosť"},
        {"Apply changes","Použiť zmeny"},{"Reset draft","Zrušiť úpravy"},{"Unapplied changes","Nepoužité zmeny"},
        {"SCENE VIEWPORT","NÁHĽAD SCÉNY"},{"Scene frame","Snímka scény"},
        {"Renderer connection pending","Čaká sa na vykresľovač"},{"Editor layout / no GPU frame","Rozloženie editora / bez GPU snímky"},
        {"PROJECT / ASSETS","PROJEKT / ZDROJE"},{"Point light","Bodové svetlo"},
        {"Material Studio","Štúdio materiálov"},{"Load Material Studio?","Načítať štúdio materiálov?"},
        {"Discard unsaved changes and load Material Studio?","Zahodiť neuložené zmeny a načítať štúdio materiálov?"},
        {"Replace the current document with Material Studio?","Nahradiť aktuálny dokument štúdiom materiálov?"},
        {"Load scene","Načítať scénu"},{"Cancel","Zrušiť"},{"Save","Uložiť"},{"Load","Načítať"},
        {"Discard unsaved changes?","Zahodiť neuložené zmeny?"},
        {"Loading a project will replace unsaved changes.","Načítanie projektu nahradí neuložené zmeny."},
        {"Discard and load","Zahodiť a načítať"},{"Export scene","Exportovať scénu"},{"CONSOLE","KONZOLA"},
        {"Unable to create entity","Nepodarilo sa vytvoriť entitu"},{"Created Cube","Kocka vytvorená"},
        {"Created Empty","Prázdny objekt vytvorený"},{"Created Plane","Rovina vytvorená"},
        {"Created Sphere","Guľa vytvorená"},{"Created Camera","Kamera vytvorená"},{"Created Point Light","Bodové svetlo vytvorené"},
        {"Project loaded","Projekt načítaný"},{"Project saved","Projekt uložený"},
        {"Apply or reset inspector draft before saving","Pred uložením použite alebo zrušte úpravy v inšpektore"},
        {"Runtime v1 scene exported","Scéna runtime v1 exportovaná"},{"Hierarchy updated","Hierarchia aktualizovaná"},
        {"Invalid parent (cycle prevented)","Neplatný rodič (cyklus zablokovaný)"},
        {"Inspector changes applied (one undo step)","Zmeny inšpektora použité (jeden krok späť)"},
        {"Invalid name, transform or component values","Neplatný názov, transformácia alebo hodnoty komponentov"},
        {"Gizmo drag cancelled","Ťahanie ovládača zrušené"},{"Apply or reset inspector draft before transforming","Pred transformáciou použite alebo zrušte úpravy"},
        {"Dragging transform axis","Ťahanie osi transformácie"},{"No transform change","Transformácia nezmenená"},
        {"Transform applied (one undo step)","Transformácia použitá (jeden krok späť)"},{"Invalid transform","Neplatná transformácia"},
        {"Preview not current; selection unchanged","Náhľad nie je aktuálny; výber nezmenený"},
        {"Selected visible object","Viditeľný objekt vybraný"},{"Selection cleared","Výber zrušený"},
        {"Preview entity no longer exists","Entita náhľadu už neexistuje"},
        {"Sample project loaded","Ukážkový projekt načítaný"},{"Undone","Vrátené späť"},{"Redone","Zopakované"},
        {"Duplicated subtree","Podstrom duplikovaný"},{"Duplicate failed","Duplikovanie zlyhalo"},
        {"Deleted (undo available)","Odstránené (možno vrátiť späť)"},{"Delete failed","Odstraňovanie zlyhalo"},
        {"Material Studio loaded (unsaved)","Štúdio materiálov načítané (neuložené)"},
        {"CPU scene preview","CPU náhľad scény"},
        {"Editor view","Pohľad editora"},{"Game camera","Herná kamera"},
        {"Focus selection","Zamerať výber"},{"Reset view","Obnoviť pohľad"},
        {"Right drag: orbit | Middle drag: pan | Wheel: zoom","Pravé tlačidlo: otáčanie | Stredné: posun | Koliesko: priblíženie"},
        {"Pause","Pozastaviť"},{"Resume","Pokračovať"},{"Step","Krok"},{"Stop","Zastaviť"},{"Steps","Kroky"},
        {"Physics preview","Náhľad fyziky"},
        {"Physics preview: authored bodies, or primitive fallback","Náhľad fyziky: nastavené telesá alebo náhradné primitíva"},
        {"Apply or reset inspector draft before starting preview","Pred náhľadom použite alebo zrušte úpravy v inšpektore"},
        {"Physics preview started (edit scene locked)","Náhľad fyziky spustený (úpravy uzamknuté)"},
        {"Physics preview paused","Náhľad fyziky pozastavený"},{"Physics preview resumed","Náhľad fyziky pokračuje"},
        {"Physics preview stopped; project unchanged","Náhľad fyziky zastavený; projekt nezmenený"},
        {"Draft","Koncept"},{"Balanced","Vyvážená"},{"High","Vysoká"},{"Preview quality","Kvalita náhľadu"},
        {"Exposure","Expozícia"},{"Last CPU render","Posledný CPU render"},{"triangles","trojuholníkov"},
        {"Cached","Z vyrovnávacej pamäte"},{"Rendered","Vykreslené"},{"Drawn entities","Vykreslené entity"},
        {"Shadows","Tiene"},{"Yes","Áno"},{"No","Nie"},
        {"Updates","Aktualizácie"},{"Editor updates","Aktualizácie editora"},
        {"Installed version","Nainštalovaná verzia"},{"Feed version","Verzia na serveri"},
        {"Update feed not configured","Zdroj aktualizácií nie je nastavený"},
        {"Checking for updates...","Kontrolujú sa aktualizácie..."},
        {"You have the latest version","Máte najnovšiu verziu"},{"Update available","Dostupná aktualizácia"},
        {"Installed version is newer; downgrade ignored","Nainštalovaná verzia je novšia; staršia verzia ignorovaná"},
        {"Update check failed","Kontrola aktualizácií zlyhala"},{"Check for updates","Skontrolovať aktualizácie"},
        {"Installation requires a verified signed release package.","Inštalácia vyžaduje overený podpísaný balík."},
        {"Install update","Nainštalovať aktualizáciu"},{"Not now","Teraz nie"},
        {"Package listed (not verified)","Balík uvedený (neoverený)"},
        {"Plugins","Doplnky"},{"Plugin manager","Správca doplnkov"},{"Native plugins have full application permissions.","Natívne doplnky majú plné oprávnenia aplikácie."},
        {"Local plugin.tfplugin manifest","Lokálny manifest plugin.tfplugin"},{"Inspect plugin","Skontrolovať doplnok"},
        {"Only trust a plugin if you trust its author. Loading runs native code.","Dôverujte doplnku iba ak dôverujete autorovi. Načítanie spustí natívny kód."},
        {"Load trusted plugin","Načítať dôveryhodný doplnok"},{"Loaded plugins","Načítané doplnky"},
        {"Unload last plugin","Odpojiť posledný doplnok"},{"Plugin commands","Príkazy doplnkov"},{"Close","Zavrieť"},
        {"Preview renderer","Vykresľovač náhľadu"},{"Built-in renderer","Vstavaný vykresľovač"},
        {"Plugin preview active; built-in picking and gizmos unavailable.","Náhľad doplnku je aktívny; vstavaný výber a ovládače nie sú dostupné."},
        {"Runtime v2 scene exported","Scéna runtime v2 exportovaná"},{"Physics body","Fyzikálne teleso"},
        {"Physics requires a root entity","Fyzika vyžaduje koreňovú entitu"},{"Static","Statické"},{"Dynamic","Dynamické"},{"Box","Kváder"},{"Capsule","Kapsula"},
        {"Body type","Typ telesa"},{"Mass","Hmotnosť"},{"Restitution","Pružnosť"},{"Friction","Trenie"},
        {"Gravity scale","Mierka gravitácie"},{"Use gravity","Použiť gravitáciu"},{"Collider type","Typ kolízneho telesa"},
        {"Half extents (m)","Polovičné rozmery (m)"},{"Radius (m)","Polomer (m)"},{"Half height (m)","Polovičná výška (m)"},
        {"Collider offset","Posun kolízneho telesa"},{"Trigger","Spúšťač"},
        {"World-unit collider; rotation/scale not inherited","Kolízne teleso vo svetových jednotkách; bez zdedeného otočenia či mierky"},
        {"Emissive RGB","Emisné RGB"},{"Emissive intensity","Intenzita emisie"},{"HDR emission uses linear values above 1","HDR emisia používa lineárne hodnoty nad 1"},
        {"Post effects","Efekty obrazu"},{"Preview post-processing","Spracovanie náhľadu"},{"Bloom","Žiara"},{"FXAA","FXAA"},
        {"Bloom threshold","Prah žiary"},{"Bloom intensity","Intenzita žiary"},{"Vignette","Vineta"},{"Saturation","Sýtosť"},{"Contrast","Kontrast"},
        {"Reset effects","Obnoviť efekty"},{"HDR post","HDR efekty"},{"Post without HDR","Efekty bez HDR"},
        {"Neon Studio","Neónové štúdio"},{"Load Neon Studio?","Načítať neónové štúdio?"},
        {"Discard unsaved changes and load Neon Studio?","Zahodiť neuložené zmeny a načítať neónové štúdio?"},
        {"Replace the current document with Neon Studio?","Nahradiť aktuálny dokument neónovým štúdiom?"},
        {"Neon Studio loaded (unsaved)","Neónové štúdio načítané (neuložené)"},
        {"Direct OpenGL","Priame OpenGL"},{"Direct OpenGL preview","Priamy OpenGL náhľad"},{"Last OpenGL render","Posledný OpenGL render"},
        {"Auto","Auto"},{"Auto tier","Automatická úroveň"},{"Auto paused for plugin renderer","Automatika pozastavená pre vykresľovač doplnku"},{"Economy","Úsporná"},{"Low","Nízka"},{"Ultra","Ultra"},
        {"Target","Cieľ"},{"Average","Priemer"},{"Real rendered frame-loop samples only; idle and cached frames ignored.","Merajú sa iba skutočne vykreslené snímky; nečinné a uložené snímky sa ignorujú."},
        {"Home / Projects","Domov / Projekty"},
        {"Scene","Scéna"},
        {"Assets","Zdroje"},
        {"Settings","Nastavenia"},
        {"AI panel unavailable in this host.","Panel AI nie je v tomto hostiteľovi dostupný."},
        {"Project path","Cesta projektu"},
        {"Runtime export path","Cesta exportu runtime"},
        {"Projects","Projekty"},
        {"Save, reopen or export the active working scene.","Uložte, znovu otvorte alebo exportujte aktívnu scénu."},
        {"Active project","Aktívny projekt"},
        {"Untitled scene","Nepomenovaná scéna"},
        {"No unsaved edits","Žiadne neuložené úpravy"},
        {"Open scene editor","Otvoriť editor scény"},
        {"Project files","Súbory projektu"},
        {"Recent projects","Nedávne projekty"},
        {"Saved and opened projects will appear here.","Tu sa zobrazia uložené a otvorené projekty."},
        {"Create primitives or open an included studio scene.","Vytvorte primitíva alebo otvorte dostupnú štúdiovú scénu."},
        {"Create scene objects","Vytvoriť objekty scény"},
        {"Scene asset references","Odkazy na zdroje scény"},
        {"No meshes in the active scene.","V aktívnej scéne nie je geometria."},
        {"References","Odkazy"},
        {"External glTF rendering is unavailable in this preview.","Vykreslenie externého glTF nie je dostupné v tomto náhľade."},
        {"Editor controls and renderer preferences.","Ovládanie editora a nastavenia vykresľovača."},
        {"Appearance","Vzhľad"},
        {"Graphite","Grafit"},
        {"Rounded dark theme","Zaoblený tmavý motív"},
        {"Language selector is available in the header.","Výber jazyka sa nachádza v hlavičke."},
        {"Viewport preferences","Nastavenia náhľadu"},
        {"Reset viewport settings","Obnoviť nastavenia náhľadu"},
        {"About TriForge","O TriForge"},
        {"Updates are available from the header when a feed is configured.","Ak je nastavený zdroj aktualizácií, sú dostupné v hlavičke."},
        {"STATUS","STAV"},
        {"Current scene preview","Náhľad aktuálnej scény"}
    };
    return values;
}
bool validUtf8(std::string_view s){
    for(std::size_t i=0;i<s.size();){
        unsigned char c=s[i++];if(c<128){if(c<32||c==127)return false;continue;}
        unsigned n=0,value=0,min=0;
        if((c&0xe0)==0xc0){n=1;value=c&31;min=0x80;}
        else if((c&0xf0)==0xe0){n=2;value=c&15;min=0x800;}
        else if((c&0xf8)==0xf0){n=3;value=c&7;min=0x10000;}
        else return false;
        if(n>s.size()-i)return false;
        while(n--){unsigned char d=s[i++];if((d&0xc0)!=0x80)return false;value=(value<<6)|(d&63);}
        if(value<min||value>0x10ffff||(value>=0xd800&&value<=0xdfff))return false;
    }
    return true;
}
bool validValue(std::string_view s){return !s.empty()&&s.size()<=500&&s.find("##")==s.npos&&validUtf8(s);}
bool validId(std::string_view s){
    if(s.size()<2||s.size()>32||s.front()<'a'||s.front()>'z'||s.back()=='-')return false;
    return std::all_of(s.begin(),s.end(),[](char c){return (c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-';})&&s.find("--")==s.npos;
}
}
Localization::Localization(){packs_.push_back({"en","English",{}});packs_.push_back({"sk","Slovenčina",slovak()});}
std::size_t Localization::keyCount() const{return slovak().size();}
std::string Localization::glyphText() const{
    std::string out;
    for(const auto& p:packs_){out+=p.name;for(const auto& entry:p.values)out+=entry.second;}
    return out;
}
bool Localization::select(std::string_view id){
    auto it=std::find_if(packs_.begin(),packs_.end(),[&](const auto& p){return p.id==id;});
    if(it==packs_.end())return false;
    current_=it->id;return true;
}
std::vector<LanguageInfo> Localization::languages() const{
    std::vector<LanguageInfo> out;out.reserve(packs_.size());
    for(const auto& p:packs_)out.push_back({p.id,p.name,p.id=="en"?keyCount():p.values.size()});
    return out;
}
const char* Localization::text(const char* english) const{
    for(const auto& p:packs_)if(p.id==current_){auto it=p.values.find(english);if(it!=p.values.end())return it->second.c_str();break;}
    return english;
}
std::string Localization::label(const char* english) const{return std::string(text(english))+"###"+english;}
bool Localization::addPack(std::istream& source,std::string& error){
    error.clear();auto fail=[&](const char* reason){error=reason;return false;};
    if(packs_.size()>=256)return fail("Language catalog limit reached");
    std::string content;char c;
    while(source.get(c)){if(content.size()>=128*1024)return fail("Language catalog too large");content+=c;}
    if(source.bad())return fail("Cannot read language catalog");
    std::istringstream lines(content);std::string line;
    auto read=[&](){if(!std::getline(lines,line))return false;if(!line.empty()&&line.back()=='\r')line.pop_back();return true;};
    if(!read()||line!="TFLANG 1")return fail("Unsupported language catalog");
    Pack p;
    if(!read()||!line.starts_with("id="))return fail("Missing language id");
    p.id=line.substr(3);if(!validId(p.id))return fail("Invalid language id");
    if(std::any_of(packs_.begin(),packs_.end(),[&](const auto& pack){return pack.id==p.id;}))return fail("Duplicate language id");
    if(!read()||!line.starts_with("name="))return fail("Missing language name");
    p.name=line.substr(5);if(!validValue(p.name)||p.name.size()>100)return fail("Invalid language name");
    while(read()){
        if(line.empty()||line[0]=='#')continue;
        auto at=line.find('=');if(at==line.npos)return fail("Invalid translation row");
        auto key=line.substr(0,at),value=line.substr(at+1);
        if(!slovak().contains(key)||!validValue(value))return fail("Invalid translation key or value");
        if(!p.values.emplace(key,value).second)return fail("Duplicate translation key");
    }
    if(p.values.empty())return fail("Empty language catalog");
    packs_.push_back(std::move(p));return true;
}
}
