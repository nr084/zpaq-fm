// Z-PAQ File Manager (ZPAQ-fm)
// A small Norton/FAR style front end.  The engine is deliberately selected at
// The engine is built from the vendored ZPAQ sources.
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include <chrono>
#include <iomanip>
#include <ctime>
#include <stdexcept>
#include <cctype>
#include <map>
#include <string_view>
#include <set>
#include <array>
#include <memory>
#include "../vendor/zpaq/libzpaq.h"
#include "console_gui.h"
#include "help_topics.h"
#include "archive_engine.h"
#include "file_mask.h"
#include "theme.h"
#include "panel_view.h"
#include "staging.h"
#include "copy_batch.h"
#include "hash_portable.h"
#ifdef _WIN32
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#endif
#ifdef _WIN32
#  include <conio.h>
#  include <windows.h>
#  include <shellapi.h>
#  include <bcrypt.h>
#else
#  include <termios.h>
#  include <unistd.h>
#  include <csignal>
#  include <sys/ioctl.h>
#endif

namespace fs = std::filesystem;
namespace libzpaq { void error(const char* msg) { throw std::runtime_error(msg ? msg : "ZPAQ error"); } }
static constexpr const char* PRODUCT="Z-PAQ File Manager";
static constexpr const char* SHORT_NAME="ZPAQ-fm";
static const char* VERSION = "1.1";
static const char* CLASSIC = "7.15";
static const char* FRANZ = "66.1";
struct Settings { std::string lang="ru"; std::string theme="norton"; std::string engine="classic"; std::map<std::string,std::string> plugin; };
static Settings gSettings;
#include "archive_settings.h"
#include <atomic>

static const zfm::Palette& palette(){return zfm::palettes[zfm::paletteIndex(gSettings.theme)];}
static void migrateFileColor(){
    auto& settings=gSettings.plugin;
    if(settings.count("PaletteVersion"))return;
    // Old profiles wrote built-in defaults as explicit overrides.
    auto migrate=[&](const std::string& key,const char* previous){
        auto it=settings.find("Color."+key);
        if(it!=settings.end() && it->second==previous)it->second="auto";
    };
    if(!settings.count("FileColorVersion"))migrate("FileForeground","gray");
    migrate("FileForeground","bright-cyan");
    migrate("DirectoryForeground","bright-white");
    migrate("ArchiveForeground","magenta");
    migrate("ChecksumForeground","dark-green");
    settings["PaletteVersion"]="1";
}
static std::string colorSetting(const std::string& key,const std::string& fallback){
    const auto it=gSettings.plugin.find("Color."+key);
    return it==gSettings.plugin.end() || zfm::ansiColor(it->second)<0?fallback:it->second;
}
static std::string panelStyle(const std::string& fg){
    return zfm::style(colorSetting("PanelBackground",palette().panel),fg);
}
static std::string pathText(const fs::path& p){
#if __cplusplus >= 202002L
    auto u=p.u8string(); return std::string(u.begin(),u.end());
#else
    return p.u8string();
#endif
}static bool isArchiveName(const std::string& value){
    std::string lower=value;
    for(char& c:lower)c=(char)std::tolower((unsigned char)c);
    auto suffix=[&](const char* ext){
        std::string e(ext);
        return lower.size()>e.size() && lower.compare(lower.size()-e.size(),e.size(),e)==0;
    };
    return suffix(".zpaq") || suffix(".zpaqfranz");
}
static bool isChecksumName(const std::string& value){std::string lower=value;for(char& c:lower)c=(char)std::tolower((unsigned char)c);static const char* ext[]={".sfv",".crc",".crc32",".md5",".sha",".sha1",".sha224",".sha256",".sha384",".sha512",".sha3-224",".sha3-256",".sha3-384",".sha3-512",".blake3"};for(auto e:ext){size_t n=std::strlen(e);if(lower.size()>n&&lower.compare(lower.size()-n,n,e)==0)return true;}return false;}
static bool maskMatch(const std::string& value,const std::string& mask){
    return zfm::FileMask::match(value,mask);
}
static std::string themePanel();
static size_t utf8Width(const std::string& s){size_t n=0;for(unsigned char c:s)if((c&0xC0)!=0x80)++n;return n;}
static std::string utf8Trim(const std::string& s,size_t max,bool right=false){if(utf8Width(s)<=max)return s;if(max==0)return {};size_t start=0,end=s.size(),count=0;if(right){for(size_t i=s.size();i>0;){--i;if((static_cast<unsigned char>(s[i])&0xC0)!=0x80){if(++count>max){start=i+1;while(start<s.size()&&((unsigned char)s[start]&192)==128)++start;break;}}}}else{for(size_t i=0;i<s.size();++i)if((static_cast<unsigned char>(s[i])&0xC0)!=0x80&&++count>max){end=i;break;}}return s.substr(start,end-start);}
static std::string padUtf8(const std::string& s,size_t width){size_t n=utf8Width(s);return s+std::string(n<width?width-n:0,' ');}
static std::string repeatGlyph(const char* glyph,int n){std::string r;for(int i=0;i<n;++i)r+=glyph;return r;}
static std::pair<int,int> terminalSize(){return zfm::console::terminalSize();}
static fs::path configPath() {
#ifdef _WIN32
    wchar_t b[32768]; DWORD n=GetModuleFileNameW(nullptr,b,(DWORD)(sizeof(b)/sizeof(b[0]))); if(n&&n<(sizeof(b)/sizeof(b[0]))) return fs::path(std::wstring(b,n)).parent_path()/"zfm.ini";
#else
    std::error_code ec; auto p=fs::read_symlink("/proc/self/exe",ec); if(!ec && ::access(p.parent_path().c_str(),W_OK)==0)return p.parent_path()/"zfm.ini";
    if(const auto dir=std::getenv("XDG_CONFIG_HOME");dir && *dir=='/')return fs::path(dir)/"zpaq-fm/zfm.ini";
    if(const auto home=std::getenv("HOME");home && *home)return fs::path(home)/".config/zpaq-fm/zfm.ini";
#endif
    return fs::current_path()/"zfm.ini";
}
static void readIni(const fs::path& path,bool plugin){
    std::ifstream file(path,std::ios::binary);
    if(!file || fs::file_size(path)>1024*1024)return;
    std::string bytes((std::istreambuf_iterator<char>(file)),{});
    if(bytes.compare(0,2,"\xff\xfe")==0){
        std::string converted;
        for(size_t i=2;i+1<bytes.size();i+=2){
            auto unit=[&](size_t p){return (unsigned char)bytes[p]+256u*(unsigned char)bytes[p+1];};
            unsigned c=unit(i);
            if(c>=0xd800 && c<=0xdbff){
                if(i+3>=bytes.size())return;
                i+=2;unsigned low=unit(i);
                if(low<0xdc00 || low>0xdfff)return;
                c=65536+((c-0xd800)<<10)+(low-0xdc00);
            }else if(c>=0xdc00 && c<=0xdfff)return;
            if(c<128)converted+=char(c);
            else{
                if(c>=65536){converted+=char(240|(c>>18));converted+=char(128|((c>>12)&63));}
                else if(c>=2048)converted+=char(224|(c>>12));
                if(c>=2048)converted+=char(128|((c>>6)&63));
                else converted+=char(192|(c>>6));
                converted+=char(128|(c&63));
            }
        }
        bytes.swap(converted);
    }
    std::istringstream input(bytes);
    std::string line;
    bool enabled=!plugin;
    while(std::getline(input,line)){
        if(!line.empty() && line.back()=='\r')line.pop_back();
        if(line.compare(0,3,"\xef\xbb\xbf")==0)line.erase(0,3);
        if(line.empty() || line.front()==';' || line.front()=='#')continue;
        if(line.front()=='['){enabled=line=="[ZPAQ]";continue;}
        const auto sep=line.find('=');
        if(!enabled || sep==std::string::npos || !sep)continue;
        const auto key=line.substr(0,sep),value=line.substr(sep+1);
        if(key=="SetEncoding" || key=="Background" || key=="BackgroundOpWarning")continue;
        if(!plugin && key=="language")gSettings.lang=value;
        else if(!plugin && key=="theme")gSettings.theme=value;
        else if(!plugin && key=="engine")gSettings.engine=value;
        else if(key=="Language"){
            if(value=="ru" || value=="RU" || value=="rus" || value=="Russian")gSettings.lang="ru";
            else if(value=="en" || value=="eng" || value=="English")gSettings.lang="en";
        }else if(key=="Engine")gSettings.engine=value;
        else if(key=="FranzEncoder")gSettings.engine=value=="1"?"franz":"classic";
        else if(importOption(key,value))continue;
        else if(key=="Color1" && value=="green")gSettings.theme="green";
        else if(!plugin || key=="CompressionLevel" || key=="ChecksumAlgorithm")
            gSettings.plugin[key]=value;
    }
}
struct ChecksumInfo {const char *name,*ru,*en;};
static constexpr ChecksumInfo checksumInfo[]={
    {"CRC32","Для списков SFV. Быстро обнаруживает случайные ошибки копирования.","Use for SFV lists. Quickly detects accidental copying errors."},
    {"MD5","Для старых списков MD5. Если создаёте новый список для обмена, выберите SHA256.","Use for older MD5 lists. For a new list to share, choose SHA256."},
    {"SHA1","По умолчанию в FM. Подходит для сверки со старыми списками .sha и .sha1.","The FM default. Use with existing .sha and .sha1 lists."},
    {"SHA224","Короткая сумма семейства SHA-2. Выберите для списка, где указан SHA224.","A short SHA-2 checksum. Use when the list specifies SHA224."},
    {"SHA256","Удобный выбор для обмена файлами. Можно сверить результат командой sha256sum.","A good choice for sharing files. Check the result with sha256sum."},
    {"SHA384","Для списков SHA384. Сумма длиннее SHA256 и короче SHA512.","Use for SHA384 lists. The result is longer than SHA256 but shorter than SHA512."},
    {"SHA512","Самая длинная сумма SHA-2 в FM. Выберите для сверки с sha512sum.","The longest SHA-2 checksum in FM. Choose it to compare with sha512sum."},
    {"SHA3_224","Короткая сумма SHA-3. При проверке нужен именно SHA3-224, а не SHA224.","A short SHA-3 checksum. Choose it for SHA3-224 lists, which differ from SHA224."},
    {"SHA3_256","Для списков SHA3-256. Длина совпадает с SHA256, но результат другой.","Use for SHA3-256 lists. Same length as SHA256, different result."},
    {"SHA3_384","Для сверки с SHA3-384. В списке должно быть 96 цифр и букв на одну сумму.","Use for SHA3-384 lists. Each checksum has 96 hexadecimal characters."},
    {"SHA3_512","Самая длинная сумма SHA-3 в FM. Для проверки выберите программу с поддержкой SHA3-512.","The longest SHA-3 checksum in FM. Use a tool that supports SHA3-512 to verify it."},
    {"BLAKE3","Быстрый вариант для больших файлов. Для сверки подойдёт b3sum.","A fast choice for large files. Verify the result with b3sum."},
};
static const auto checksumAlgorithms=[]{
    std::vector<std::string> names;
    for(const auto& item:checksumInfo)names.emplace_back(item.name);
    return names;
}();
static std::vector<zfm::console::DescribedItem> checksumChoices(bool ru){
    std::vector<zfm::console::DescribedItem> choices;
    for(const auto& item:checksumInfo){
        std::string label=item.name;
        std::replace(label.begin(),label.end(),'_','-');
        choices.push_back({label,ru?item.ru:item.en});
    }
    return choices;
}
static int checksumIndex(){
    auto name=gSettings.plugin["ChecksumAlgorithm"];
    while(!name.empty() && std::isspace(static_cast<unsigned char>(name.back())))name.pop_back();
    for(char& c:name)c=char(std::toupper(static_cast<unsigned char>(c)));
    if(name=="SHA-1")name="SHA1";
    auto it=std::find(checksumAlgorithms.begin(),checksumAlgorithms.end(),name);
    if(it==checksumAlgorithms.end())it=std::find(checksumAlgorithms.begin(),checksumAlgorithms.end(),"SHA1");
    return int(it-checksumAlgorithms.begin());
}
static void loadSettings(){
    const auto profile=configPath();
    // Import compatible WCX defaults only. Never copy arbitrary plugin keys.
    readIni(profile.parent_path()/"zpaq.ini",true);
    readIni(profile,false);
    gSettings.plugin["ChecksumAlgorithm"]=checksumAlgorithms[checksumIndex()];
    migrateFileColor();
    if(const char* v=std::getenv("ZPAQ_LANG"))gSettings.lang=v;
    if(const char* v=std::getenv("ZPAQ_THEME"))gSettings.theme=v;
    if(gSettings.engine!="franz")gSettings.engine="classic";
    gSettings.theme=palette().id;
    applyOptions();
}
static void saveSettings(){
    currentOptions();
    auto& settings=gSettings.plugin;
    settings["ChecksumAlgorithm"]=checksumAlgorithms[checksumIndex()];
    settings.try_emplace("CompressionLevel","3");
    settings.try_emplace("ChecksumSeparateFiles","0");
    settings.try_emplace("ChecksumSeparateDirectories","0");
    settings["ChecksumUTF8"]="1";
    settings.try_emplace("ChecksumUnix","0");
    for(auto key:{"PanelBackground","PanelForeground","BarBackground","BarForeground",
                  "HighlightBackground","HighlightForeground","DirectoryForeground",
                  "FileForeground","ArchiveForeground","ChecksumForeground","StatusForeground","SpaceForeground"})
        settings.try_emplace(std::string("Color.")+key,"auto");
    const auto target=configPath();
    fs::create_directories(target.parent_path());
    zfm::StagingDirectory stage(target);
    const auto file=stage.path()/"settings";
    std::ofstream out(file);
    out<<"language="<<gSettings.lang<<"\ntheme="<<gSettings.theme<<"\nengine="<<gSettings.engine<<"\n";
    for(const auto& [key,value]:settings)
        if(key!="language" && key!="theme" && key!="engine")out<<key<<"="<<value<<"\n";
    out.close();
    if(!out)throw std::runtime_error("Cannot save zfm.ini");
    fs::rename(file,target);
}
static bool russian() { return gSettings.lang=="ru" || gSettings.lang=="RU"; }

struct Item { std::string name; bool dir{}; bool marked{}; uintmax_t size{}; long long modified{}; };
struct Panel { fs::path cwd; bool archive{}; fs::path archivePath; std::string archivePrefix; std::vector<Item> items; size_t cursor{};
    mutable zfm::PanelView view;
    std::string side,order;
    bool reverse=false;
};
static void loadPanelSort(Panel& p,const std::string& side){
    p.side=side;
    auto setting=[&](const std::string& key){
        auto it=gSettings.plugin.find(side+key);
        return it==gSettings.plugin.end()?gSettings.plugin[key]:it->second;
    };
    p.order=setting("SortOrder");
    if(p.order!="date" && p.order!="size")p.order="name";
    p.reverse=setting("SortReverse")=="1";
}

static void sortPanel(Panel& p){
    const bool dirsFirst=p.archive || gSettings.plugin["SortDirectoriesFirst"]!="0";
    const auto first=p.items.begin()+(!p.items.empty() && p.items.front().name==".."?1:0);
    std::sort(first,p.items.end(),[&](const Item& a,const Item& b){
        if(dirsFirst && a.dir!=b.dir)return a.dir;
        const auto& l=p.reverse?b:a;
        const auto& r=p.reverse?a:b;
        if(p.order=="size" && l.size!=r.size)return l.size<r.size;
        if(p.order=="date" && l.modified!=r.modified)return l.modified<r.modified;
        for(size_t i=0;i<std::min(l.name.size(),r.name.size());++i){
            int x=std::tolower(static_cast<unsigned char>(l.name[i]));
            int y=std::tolower(static_cast<unsigned char>(r.name[i]));
            if(x!=y)return x<y;
        }
        if(l.name.size()!=r.name.size())return l.name.size()<r.name.size();
        return l.name<r.name;
    });
}

static bool builtinList(const fs::path& archive, std::vector<std::string>& names){return zfm::archive::list(archive,names);}
static bool builtinExtract(const fs::path& archive,const fs::path& dest){return zfm::archive::extract(archive,dest);}
static bool builtinExtractVersion(const fs::path& archive,const fs::path& dest,int wanted){return zfm::archive::extractVersion(archive,dest,wanted);}
static bool builtinHistory(const fs::path& archive,std::string& text){return zfm::archive::history(archive,text);}
static int configuredLevel(){auto i=gSettings.plugin.find("CompressionLevel");int v=i==gSettings.plugin.end()?3:std::atoi(i->second.c_str());int max=gSettings.engine=="franz"?6:5;return std::max(0,std::min(max,v));}
static std::vector<zfm::archive::Source> collectSources(const fs::path& target,const std::vector<fs::path>& roots){
    auto opts=currentOptions();
    std::vector<zfm::archive::Source> result;
    auto append=[&](const fs::path& path,const fs::path& base){
        if(fs::is_symlink(path))return;
        if(fs::exists(target) && fs::equivalent(path,target))throw std::runtime_error("Archive included in selection");
        auto name=opts.fullPaths?(opts.drives?path:path.relative_path()):path.lexically_relative(base);
        result.push_back({path,name.generic_u8string()});
#ifdef _WIN32
        if(opts.storeAds && fs::is_regular_file(path)){
            WIN32_FIND_STREAM_DATA stream{};
            HANDLE h=FindFirstStreamW(path.c_str(),FindStreamInfoStandard,&stream,0);
            if(h==INVALID_HANDLE_VALUE){
                if(GetLastError()!=ERROR_HANDLE_EOF && GetLastError()!=ERROR_INVALID_PARAMETER)
                    throw std::runtime_error("Cannot enumerate NTFS streams");
                return;
            }
            struct Handle{HANDLE h;~Handle(){FindClose(h);}} guard{h};
            do{
                std::wstring suffix=stream.cStreamName;
                auto end=suffix.rfind(L":$DATA");
                if(end!=std::wstring::npos && end>1){
                    suffix.resize(end);
                    result.push_back({path.wstring()+suffix,name.generic_u8string()+fs::path(suffix).u8string()});
                }
            }while(FindNextStreamW(h,&stream));
            if(GetLastError()!=ERROR_HANDLE_EOF)throw std::runtime_error("Incomplete NTFS stream list");
        }
#endif
    };
    for(auto& root:roots){
        auto path=fs::absolute(root).lexically_normal();
        if(path.filename().empty())path=path.parent_path();
        if(fs::is_symlink(path))throw std::runtime_error("Symbolic link selected");
        if(!path.filename().empty())append(path,path.parent_path());
        if(fs::is_directory(path))for(auto& file:fs::recursive_directory_iterator(path))
            if(!file.is_symlink() && (file.is_regular_file() || file.is_directory()))append(file.path(),path.parent_path());
    }
    return result;
}
static bool builtinAdd(const fs::path& archive,const fs::path& source){
    zfm::archive::Stats stats;
    auto files=collectSources(archive,{source});
    if(enabled("Encrypt") && !fs::exists(archive) && !zfm::archive::hasPassword(archive))
        throw std::runtime_error("Set ZFM_PASSWORD for encrypted creation");
    return zfm::archive::pack(archive,files,configuredLevel(),stats);
}
#include "checksum_digest.h"
static std::string checksumExt(const std::string& a){std::string x=a;for(char&c:x)c=(char)std::toupper((unsigned char)c);if(x=="CRC32")return ".sfv";for(char& c:x)c=c=='_'?'-':char(std::tolower(static_cast<unsigned char>(c)));return "."+x;}
static bool showProgress(const std::string& title,const std::string& detail,
                         size_t current,size_t total,const std::string& background,bool animated=false,
                         zfm::console::CancelPrompt prompt=zfm::console::CancelPrompt::None){
    return zfm::console::progress(title,detail,current,total,background,russian()?"Отмена":"Cancel",animated,russian(),prompt);
}
#include "checksum_manifest.h"
static std::string capabilities(){return "embedded libzpaq 7.15\nclassic compression levels 0..5; modern levels 0..6\nlist, add/update, extract, test, history, restore, logical deletion, text search, AES-CTR, volume reading\nchecksums: CRC32, MD5, SHA1, SHA224, SHA256, SHA384, SHA512, SHA3-224/256/384/512, BLAKE3\nrecursive selection, separate manifests, UTF-8 names and Unix line endings\nexternal archiver processes: disabled\n";}
static void pauseMsg(const std::string&); static std::string dialogForm(const std::string&,const std::string&,const std::string& initial={});
static int key();
static void scan(Panel&, std::string_view reveal = {});
static void errorMsg(const std::string&,const std::string&);
static bool selectPanelPath(Panel& p){
    std::string chosen;
    static std::map<std::wstring,fs::path> recentDrivePaths;
    if(!p.cwd.root_name().empty())recentDrivePaths[p.cwd.root_name().wstring()]=p.cwd;
#ifdef _WIN32
    std::vector<std::string> paths;
    DWORD mask=GetLogicalDrives();
    for(int i=0;i<26;++i) if(mask&(1u<<i)){
        wchar_t root[4]={wchar_t(L'A'+i),L':',L'\\',L'\0'};
        UINT type=GetDriveTypeW(root);
        if(type!=DRIVE_NO_ROOT_DIR){
            int n=WideCharToMultiByte(CP_UTF8,0,root,-1,nullptr,0,nullptr,nullptr);
            std::string u(static_cast<size_t>(std::max(0,n)), '\0');
            if(n>1){ WideCharToMultiByte(CP_UTF8,0,root,-1,u.data(),n,nullptr,nullptr); u.resize(static_cast<size_t>(n-1)); }
            paths.push_back(u);
        }
    }
    paths.push_back(russian()?"Ввести путь...":"Enter path...");
    int initial=0; const std::string current=pathText(p.cwd);
    for(size_t i=0;i+1<paths.size();++i) if(current==paths[i]) initial=static_cast<int>(i);
    int choice=zfm::console::select(russian()?"Выбор диска":"Select drive",paths,themePanel(),initial);
    if(choice<0) return false;
    if(static_cast<size_t>(choice)==paths.size()-1){
        auto result=zfm::console::form(russian()?"Смена пути":"Change path",russian()?"Путь панели":"Panel path",themePanel(),current,{russian()?"ОК":"OK",russian()?"Отмена":"Cancel"});
        if(!result.accepted||result.value.empty()) return false;
        chosen=result.value;
    } else chosen=paths[static_cast<size_t>(choice)];
#else
    auto result=zfm::console::form(russian()?"Смена пути":"Change path",russian()?"Путь панели":"Panel path",themePanel(),pathText(p.cwd),{russian()?"ОК":"OK",russian()?"Отмена":"Cancel"});
    if(!result.accepted||result.value.empty()) return false;
    chosen=result.value;
#endif
    fs::path target=fs::u8path(chosen);
#ifdef _WIN32
    if(target.root_name()!=p.cwd.root_name()){
        auto it=recentDrivePaths.find(target.root_name().wstring());
        if(it!=recentDrivePaths.end()&&fs::is_directory(it->second))target=it->second;
    }
#endif
    std::error_code ec;
    if(!fs::is_directory(target,ec)){
        errorMsg(russian()?"Ошибка":"Error",russian()?"Каталог недоступен":"Directory is not accessible");
        return false;
    }
    p.cwd=fs::weakly_canonical(target,ec);
    if(ec) p.cwd=target;
    p.archive=false; p.archivePath.clear(); p.archivePrefix.clear(); p.cursor=0;
    scan(p);
    return true;
}
static std::string readText(const fs::path& p){std::ifstream f(p,std::ios::binary);if(!f)return {};std::string s(200001,'\0');f.read(s.data(),s.size());s.resize(f.gcount());return s;}
static void viewFile(const fs::path& p){
    std::error_code ec;
    if(!fs::is_regular_file(p,ec)){
        errorMsg(russian()?"Просмотр недоступен":"Viewer unavailable",
                 russian()?"Для просмотра выберите обычный файл.":"Select a regular file to view.");
        return;
    }
    const auto size=fs::file_size(p,ec);if(!ec&&size>10ULL*1024ULL*1024ULL){errorMsg(russian()?"Просмотр недоступен":"Viewer refused",russian()?"Файл больше 10 МБ. Просмотр отменён.":"The file is larger than 10 MB. Viewing was cancelled.");return;}std::string s=readText(p);if(s.size()>200000)s=s.substr(0,200000)+"\n[truncated]";zfm::console::viewer((russian()?"Просмотр: ":"View: ")+pathText(p.filename()),s,themePanel());}
static std::string themeBg(){return panelStyle(colorSetting("PanelForeground",palette().text));}
static std::string themePanel(){return themeBg();}
static std::string themeStatus(){return panelStyle(colorSetting("StatusForeground",palette().status));}
static std::string themeBar(bool accent=false){
    const auto& p=palette();
    return zfm::style(colorSetting("BarBackground",p.bar),
        accent?p.accent:colorSetting("BarForeground",p.barText));
}
static std::string themeHighlight(){
    const auto& p=palette();
    auto bg=colorSetting("HighlightBackground",p.cursor);
    auto fg=colorSetting("HighlightForeground",p.cursorText);
    if(bg==colorSetting("PanelBackground",p.panel))bg=bg=="white"?"black":"white";
    return zfm::style(bg,fg);
}
static std::string ansiAt(int y,int x){return "\x1b["+std::to_string(y)+";"+std::to_string(x)+"H";}
static std::string sizeText(uintmax_t n){if(n<1024)return std::to_string(n);if(n<1024*1024)return std::to_string(n/1024)+"K";if(n<1024ull*1024*1024)return std::to_string(n/(1024*1024))+"M";return std::to_string(n/(1024ull*1024*1024))+"G";}
static void initConsole(){ zfm::console::initialize(); }
static void restoreConsole(){ zfm::console::restore(); }

static void pauseMsg(const std::string& s){ zfm::console::message(russian()?"Сообщение":"Message",s,themeBg(),false); }

static std::string dialogForm(const std::string& title,const std::string& prompt,const std::string& initial){auto r=zfm::console::form(title,prompt,themeBg(),initial,{russian()?"ОК":"OK",russian()?"Отмена":"Cancel"});return r.accepted?r.value:std::string{};}
static void errorMsg(const std::string& title,const std::string& text){zfm::console::message(title,text,themeBg(),true);}

static std::string archiveLabel(){return russian()?"Архив":"Pack";}
static void about(){
    const bool ru=russian();
    const std::string date=__DATE__;
    const std::string months="JanFebMarAprMayJunJulAugSepOctNovDec";
    const auto month=months.find(date.substr(0,3))/3+1;
    const auto day=std::stoi(date.substr(4,2));
    std::ostringstream stamp,compiler;
    stamp<<std::setfill('0');
    if(ru)stamp<<std::setw(2)<<day<<"."<<std::setw(2)<<month<<"."<<date.substr(7);
    else stamp<<date.substr(7)<<"-"<<std::setw(2)<<month<<"-"<<std::setw(2)<<day;
    stamp<<"  "<<__TIME__;
    compiler<<"Clang "<<__clang_major__<<"."<<__clang_minor__<<"."<<__clang_patchlevel__;
#if defined(_WIN32)
    std::string platform="Windows";
#elif defined(__APPLE__)
    std::string platform="macOS";
#else
    std::string platform="Linux";
#endif
#if defined(__aarch64__) || defined(_M_ARM64)
    platform+=" ARM64";
#elif defined(__x86_64__) || defined(_M_X64)
    platform+=" x64";
#else
    platform+=" x86";
#endif
    zfm::console::aboutDialog({
        ru?"О программе":"About",std::string(PRODUCT)+" ("+SHORT_NAME+") "+VERSION,"© nr084",
        ru?"Движки":"Engines",ru?"Сборка":"Build",ru?"Закрыть":"Close",
        std::string("libzpaq ")+CLASSIC,std::string("zpaqfranz ")+FRANZ,
        platform,compiler.str(),stamp.str()
    });
}
static void drawDesktop(const Panel&,const Panel&,int,int,int,int);
static void help(const Panel& left,const Panel& right,int active){
    zfm::console::showHelp(zfm::helpTopics(russian()),russian(),themeBg(),[&]{
        auto [w,h]=terminalSize();
        drawDesktop(left,right,active,std::max(40,w),std::max(16,h),-1);
    });
}
static int key(){return zfm::console::readKey();}
static void scan(Panel& p, std::string_view reveal) {
    p.view.invalidateSpace();
    p.items.clear(); p.cursor=0;
    if (p.archive) {
        p.items.push_back({"..",true,false,0});
        std::vector<zfm::archive::Entry> entries;
        if(!zfm::archive::listDirectory(p.archivePath,p.archivePrefix,entries))return;
        for(auto& entry:entries){
            const bool dir=entry.name.back()=='/';
            if(dir)entry.name.pop_back();
            p.items.push_back({std::move(entry.name),dir,false,entry.size,entry.modified});
        }
        sortPanel(p);
        return;
    }
    const fs::path parent=p.cwd.parent_path();
    const bool hasParent = parent!=p.cwd;
    if (hasParent) p.items.push_back({"..",true,false,0});
    std::error_code ec;
    const auto& filter=gSettings.plugin["PanelFilter"];
    for(fs::directory_iterator it(p.cwd,ec),end; !ec && it!=end; it.increment(ec)){
        const auto& e=*it;
        std::string name=pathText(e.path().filename());
        if(!filter.empty() && name!=reveal && name.find(filter)==std::string::npos)continue;
        // An entry can vanish, be inaccessible or be a cyclic symlink.
        std::error_code statusError;
        const auto status=e.status(statusError);
        const bool dir=!statusError && fs::is_directory(status);
        uintmax_t bytes=0;
        if(!statusError && fs::is_regular_file(status)){
            bytes=e.file_size(statusError);
            if(statusError)bytes=0;
        }
        const auto modified=e.last_write_time(statusError);
        p.items.push_back({name,dir,false,bytes,statusError?0:static_cast<long long>(modified.time_since_epoch().count())});
    }
    sortPanel(p);
}
static const char* panelBorderColor(){
    const char* color=std::getenv("COLORTERM");
    const char* term=std::getenv("TERM");
    const bool rgb=(color && (!std::strcmp(color,"truecolor") || !std::strcmp(color,"24bit"))) ||
                   (term && std::strstr(term,"-direct")) || std::getenv("WT_SESSION");
    return rgb?"\x1b[38;2;255;255;255m":"\x1b[1;97m";
}

static std::string spaceCaption(const Panel& panel, int room){
    const auto& disk=panel.view.space(panel.archive?panel.archivePath.parent_path():panel.cwd);
    const bool ru=russian();
    auto fits=[&](const std::string& value){return int(utf8Width(value))<=room;};
    if(!disk.capacity || disk.capacity==uintmax_t(-1) || disk.available==uintmax_t(-1))
        return ru?"{ Свободно: — }":"{ Free: — }";
    const auto free=zfm::spaceAmount(disk.available,ru);
    const auto total=zfm::spaceAmount(disk.capacity,ru);
    const std::string prefix=ru?"{ Свободно: ":"{ Free: ";
    auto caption=prefix+free+(ru?" из ":" of ")+total+" }";
    if(fits(caption))return caption;
    caption="{ "+zfm::spaceAmount(disk.available,ru,true)+"/"+zfm::spaceAmount(disk.capacity,ru,true)+" }";
    if(fits(caption))return caption;
    caption=prefix+free+" }";
    if(fits(caption))return caption;
    caption="{ "+free+" }";
    return fits(caption)?caption:std::string{};
}

// Draw the complete outline after the contents. Neither panel selection nor
// the last file's color can supply the attributes of any side of the frame.
static void panelFrame(const Panel& panel,int x,int width,int height,const std::string& base,const std::string& title){
    auto& out=zfm::console::paint();
    const auto frame="\x1b[0m"+base+panelBorderColor();
    const int right=x+width-1,bottom=height-1;
    const auto rule=repeatGlyph("─",width-2);
    out<<ansiAt(2,x)<<frame<<"┌"<<rule<<"┐";
    for(int y=3;y<bottom;++y)
        out<<ansiAt(y,x)<<"│"<<ansiAt(y,right)<<"│";
    const auto caption=spaceCaption(panel,width-4);
    const int left=width-3-int(utf8Width(caption));
    const auto spaceStyle=panelStyle(colorSetting("SpaceForeground",palette().space));
    out<<ansiAt(bottom,x)<<"└"<<repeatGlyph("─",left)<<spaceStyle<<caption<<frame<<"─┘";
    out<<ansiAt(2,x+2)<<"\x1b[0m"<<base<<utf8Trim(title,width-5,true)<<" "<<"\x1b[0m";
}

static size_t firstVisible(const Panel& p,int rows){
    return p.view.scroll(p.cursor,p.items.size(),size_t(std::max(rows,0)));
}
static void panel(const Panel& p, int x, int width, int height, bool active) {
    auto& out=zfm::console::paint();
    const std::string base=themePanel();
    const std::string nameHeader=russian()?"Имя":"Name", sizeHeader=russian()?"Размер":"Size";
    bool brief=gSettings.plugin["PanelFormat"]=="brief";
    const auto& scheme=palette();
    const auto markedStyle=panelStyle(scheme.marked);
    const auto directoryStyle=panelStyle(colorSetting("DirectoryForeground",scheme.directory));
    auto checksumStyle=panelStyle(colorSetting("ChecksumForeground",scheme.checksum));
    auto archiveStyle=panelStyle(colorSetting("ArchiveForeground",scheme.archive));
    if(gSettings.theme=="norton" && colorSetting("PanelBackground",scheme.panel)=="blue"
       && std::strstr(panelBorderColor(),"38;2")){
        if(colorSetting("ArchiveForeground","").empty())archiveStyle+="\x1b[38;2;255;197;244m";
        if(colorSetting("ChecksumForeground","").empty())checksumStyle+="\x1b[38;2;146;255;190m";
    }
    const auto fileStyle=panelStyle(colorSetting("FileForeground",scheme.file));
    const auto cursorStyle=themeHighlight();
    const int inner=width-2,sizeWidth=brief?0:8,nameWidth=brief?inner:inner-sizeWidth-1;
    out<<ansiAt(3,x+1)<<base<<padUtf8(nameHeader,nameWidth);
    if(!brief)out<<" "<<padUtf8(sizeHeader,sizeWidth);
    int rows=std::max(0,height-5); size_t first=firstVisible(p,rows), last=std::min(p.items.size(),first+size_t(rows));
    for(int r=0;r<rows;r++){
        size_t i=first+r;
        out<<ansiAt(4+r,x+1)<<base;
        if(i<last){
            const auto& it=p.items[i];
            const auto n=utf8Trim((it.marked?"*":" ")+it.name,nameWidth);

            if(i==p.cursor&&active)out<<cursorStyle;
            else if(it.marked)out<<markedStyle;
            else if(it.dir)out<<directoryStyle;
            else if(isChecksumName(it.name))out<<checksumStyle;
            else if(!p.archive && isArchiveName(it.name))out<<archiveStyle;
            else out<<fileStyle;
            out<<padUtf8(n,nameWidth);
            if(!brief)out<<" "<<std::setw(sizeWidth)<<sizeText(it.size);
        }
        else out<<std::string(inner,' ');
    }
    panelFrame(p,x,width,height,base,std::string(p.archive?" ZPAQ ":" ")+pathText(p.cwd)+(p.archive && !p.archivePrefix.empty()?"/"+p.archivePrefix:""));
}
static bool ensureDirectory(const fs::path& directory);
struct ConflictResult { int action=3; fs::path target; };
static ConflictResult resolveConflict(const std::string& operation,const fs::path& existing);
static std::vector<std::string> marked(const Panel& p) { std::vector<std::string> r; for(auto const& i:p.items) if(i.marked&&i.name!="..") r.push_back(i.name); if(r.empty()&&p.cursor<p.items.size()&&p.items[p.cursor].name!="..") r.push_back(p.items[p.cursor].name); return r; }
#include "archive_dialogs.h"
static void addArchive(Panel& left,Panel& right,int active){
    Panel& current=active?right:left; Panel& other=active?left:right; Panel& source=current.archive?other:current; auto names=marked(source);
    if(source.archive||names.empty()){errorMsg(russian()?"Ошибка":"Error",russian()?"Выберите файлы или каталоги на диске":"Select files or directories on disk");return;}
    try{
        // F2 writes to the opposite panel.  This keeps the source panel
        // untouched and makes the prefilled archive path match the visible
        // destination panel.
        fs::path target=other.archive?other.archivePath:(other.cwd/"archive.zpaq");
        auto answer=dialogForm(russian()?"Добавить в архив":"Add to archive",(russian()?"Добавить в архив, объектов: ":"Add to archive, objects: ")+std::to_string(names.size()),pathText(target));
        if(answer.empty())return; { fs::path entered=fs::u8path(answer); target=entered.is_absolute()?entered:(other.cwd/entered); } if(!target.has_extension())target+=".zpaq";
        auto ext=pathText(target.extension());for(char& c:ext)c=(char)std::tolower((unsigned char)c);if(ext!=".zpaq"||fs::is_symlink(target))throw std::runtime_error(russian()?"Укажите файл .zpaq":"Specify a .zpaq file");
        if(fs::exists(target) && !unlock(target))return;
        ReleasePassword release{other.archive && target==other.archivePath?fs::path{}:target};
        if(fs::exists(target)){std::vector<std::string> existing;if(!fs::is_regular_file(target)||!builtinList(target,existing))throw std::runtime_error(russian()?"Неверный архив":"Invalid archive");
            std::vector<std::string> choices=russian()?std::vector<std::string>{"Добавить в существующий","Выбрать другой файл","Отмена"}:std::vector<std::string>{"Add to existing","Choose another file","Cancel"};
            int action=zfm::console::select(russian()?"Архив уже существует":"Archive already exists",choices,themePanel(),0);if(action<0||action==2)return;
            if(action==1){std::string replacement=dialogForm(russian()?"Добавить в архив":"Add to archive",russian()?"Имя нового архива":"New archive name",pathText(target));if(replacement.empty())return;target=source.cwd/fs::u8path(replacement);if(!target.has_extension())target+=".zpaq";if(fs::exists(target)){errorMsg(russian()?"Ошибка":"Error",russian()?"Архив с таким именем уже существует":"An archive with this name already exists");return;}}
        }
        if(fs::exists(target) && enabled("Encrypt") && !zfm::archive::encrypted(target) &&
           !confirmDialog(russian()?"Без шифрования":"No encryption",
                russian()?"Архив не зашифрован. Добавить файлы без пароля?":
                          "This archive is unencrypted. Add files without a password?"))return;
        if(!fs::exists(target)){
            if(!release.path.empty() && release.path!=target)zfm::archive::forget(release.path);
            release.path=target;
            if(!unlock(target,true))return;
        }
        const int level=configuredLevel();
        auto estimate=estimateMiB();
        if(enabled("MemoryWarning") && estimate>=1024 &&
           !confirmDialog(russian()?"Память":"Memory",std::to_string(estimate)+(russian()?" МиБ или больше. Продолжить?":" MiB or more. Continue?")))return;
        int rollback=0;
        if(fs::exists(target) && enabled("RollbackSupport")){
            auto v=dialogForm(russian()?"Откат":"Rollback",russian()?"Базовая версия (0 — последняя)":"Base version (0 for latest)","0");
            if(v.empty())return;
            if(v.size()>8 || v.find_first_not_of("0123456789")!=std::string::npos)throw std::runtime_error("Invalid version");
            rollback=std::stoi(v);
            if(rollback && !confirmDialog(russian()?"Базовая версия":"Base version",
                russian()?"В новом снимке будут отменены более поздние изменения. Продолжить?":
                          "The new snapshot will undo later changes. Continue?"))return;
        }
        if(fs::exists(fs::path(target)+=".zfm-lock"))
            throw std::runtime_error(russian()?"Другая запись ещё не завершена":"Another writer is active");
        std::vector<fs::path> paths;
        for(auto& name:names)paths.push_back(source.cwd/fs::u8path(name));
        auto files=collectSources(target,paths);
        if(files.empty())throw std::runtime_error("No input files");
        if(!showProgress(russian()?"Упаковка":"Packing",pathText(target.filename()),0,1,themePanel(),true))return;
        zfm::archive::Stats stats;
        bool cancelled=false;
        bool ok=zfm::console::withActivity([&](auto stop){
            return zfm::archive::pack(target,files,level,stats,stop,rollback);
        },cancelled);
        if(!ok && !cancelled)throw std::runtime_error(russian()?"Ошибка записи архива":"Archive update failed");
        if(enabled("CompressionBlockStats") && ok)
            zfm::console::viewer(russian()?"Статистика":"Statistics",
                std::string(russian()?"Прочитано, байт: ":"Input bytes: ")+std::to_string(stats.bytes)+
                (russian()?"\nЗаписано: ":"\nWritten: ")+std::to_string(stats.stored)+
                (russian()?"\nПовторно использовано: ":"\nReused: ")+std::to_string(stats.reused)+
                (russian()?"\nБлоков: ":"\nBlocks: ")+std::to_string(stats.blocks),themePanel());
        scan(left);scan(right);
        if(cancelled)return;
        Panel& destination=other;
        destination.archive=false;destination.archivePath.clear();destination.archivePrefix.clear();destination.cwd=target.parent_path();scan(destination);
        for(size_t i=0;i<destination.items.size();++i)if(destination.items[i].name==pathText(target.filename())){destination.cursor=i;break;}
    }catch(const std::exception& e){errorMsg(russian()?"Ошибка":"Error",e.what());}
}static bool confirmDialog(const std::string&,const std::string&);
template<class Extract>
static bool runExtraction(Extract extract,const std::string& error){
    bool cancelled=false;
    bool ok=zfm::console::withActivity(extract,cancelled);
    if(!ok && !cancelled)errorMsg(russian()?"Ошибка распаковки":"Extraction error",error);
    return ok;
}

static zfm::console::FormResult extractionForm(const Panel& source,const Panel& other,
        const std::string& prompt,const std::string& initial,const std::string& mask={}){
    auto answer=zfm::console::form(russian()?"Распаковка":"Extract",prompt,themePanel(),initial,
        {russian()?"ОК":"OK",russian()?"Отмена":"Cancel"},
        russian()?"Только файлы типа (маска)":"Only files of type (mask)",mask);
    if(answer.accepted){
        const auto [width,height]=terminalSize();
        const bool right=source.side=="Right";
        drawDesktop(right?other:source,right?source:other,right,width,height,-1);
    }
    return answer;
}

static void noMaskMatches(){
    pauseMsg(russian()?"Нет файлов, соответствующих маске.":"No files match the mask.");
}

static void extractPanel(const Panel& q,Panel& other,bool copy){
    const auto names=marked(q);
    const bool all=!copy || names.empty();
    const std::string prefix=copy || enabled("ShowAllVersions")?q.archivePrefix:std::string{};
    const auto title=russian()?"Распаковка":"Extract";
    const auto base=other.archive?other.archivePath.parent_path():other.cwd;
    std::string label=all?(russian()?"Все файлы":"All files"):
        (names.size()==1?names.front():std::to_string(names.size())+(russian()?" объектов":" items"));
    const auto files=zfm::archive::selectNames(q.archivePath,prefix,all?std::vector<std::string>{}:names);
    if(files.empty()){errorMsg(title,russian()?"Нет файлов для извлечения":"Nothing to extract");return;}
    std::string initial=pathText(base),pattern;
    for(;;){
        auto answer=extractionForm(q,other,(russian()?"Куда извлечь: ":"Destination for: ")+label,initial,pattern);
        if(!answer.accepted || answer.value.empty())return;
        pattern=answer.secondValue;
        const zfm::FileMask mask(pattern);
        auto dest=fs::u8path(answer.value);
        if(dest.is_relative())dest=base/dest;
        std::vector<std::string> selected;
        int choice=-1;
        for(const auto& name:files){
            if(!mask.includes(name))continue;
            auto relative=name.substr(prefix.size());
            std::replace(relative.begin(),relative.end(),'\\','/');
            if(relative.back()!='/' && fs::exists(dest/fs::u8path(relative))){
                if(choice<0)choice=zfm::console::select(russian()?"Файлы уже существуют":"Files already exist",
                    russian()?std::vector<std::string>{"Перезаписать всё","Пропустить существующие","Другой каталог","Отмена"}:
                    std::vector<std::string>{"Overwrite all","Skip existing","Another directory","Cancel"},themePanel());
                if(choice<0 || choice==3)return;
                if(choice==2)break;
                if(choice==1)continue;
            }
            selected.push_back(name);
        }
        if(choice==2){initial=pathText(dest);continue;}
        if(selected.empty()){
            if(choice<0 && !mask.all())noMaskMatches();
            return;
        }
        if(!ensureDirectory(dest))return;
        bool browsing=!prefix.empty() || (copy && !names.empty());
        const auto count=std::count_if(selected.begin(),selected.end(),[](const auto& path){
            return !path.empty() && path.back()!='/' && path.back()!='\\';
        });
        const auto detail=selected.size()==1?selected.front():
            (count?std::string(russian()?"Файлов: ":"Files: ")+std::to_string(count):label);
        if(!showProgress(title,detail,0,1,themePanel(),true,zfm::console::CancelPrompt::Extract))return;
        runExtraction([&](auto stop){
            return zfm::archive::extractSelected(q.archivePath,dest,selected,prefix,stop,!prefix.empty() || (copy && !names.empty()));
        },russian()?"Не удалось извлечь выбранные файлы":"Could not extract selected files");
        if(!other.archive)scan(other);
        return;
    }
}

static void unpackSelection(Panel& q, Panel& other){
    if(q.archive){extractPanel(q,other,false);return;}
    auto names=marked(q);
    if(names.empty()) return;
    const auto base=other.archive?other.archivePath.parent_path():other.cwd;
    const auto answer=extractionForm(q,other,russian()?"Каталог назначения":"Destination directory",pathText(base));
    if(!answer.accepted || answer.value.empty())return;
    const zfm::FileMask mask(answer.secondValue);
    fs::path dest=fs::u8path(answer.value);
    if(dest.is_relative())dest=base/dest;
    bool matched=false;
    names.erase(std::remove_if(names.begin(),names.end(),[](const auto& name){return !isArchiveName(name);}),names.end());
    if(names.empty())return;
    size_t done=0; for(const auto& name:names){
        const auto detail=names.size()>1?std::to_string(done+1)+"/"+std::to_string(names.size())+"  "+name:name;
        if(!showProgress(russian()?"Распаковка":"Extracting",detail,done,names.size(),themePanel(),true,zfm::console::CancelPrompt::Extract))return;
        fs::path archive=q.cwd/fs::u8path(name);
        if(!unlock(archive))return;
        ReleasePassword release{archive};
        if(!runExtraction([&](auto stop){
            if(mask.all())return zfm::archive::extract(archive,dest,stop);
            auto files=zfm::archive::selectNames(archive,{},{});
            files.erase(std::remove_if(files.begin(),files.end(),
                [&](const auto& path){return !mask.includes(path);}),files.end());
            if(files.empty())return true;
            matched=true;
            return zfm::archive::extractSelected(archive,dest,files,{},stop);
        },name)){
            if(!other.archive)scan(other);
            return;
        }
        ++done;
    } showProgress(russian()?"Распаковка":"Extracting",russian()?"Готово":"Done",names.size(),names.size(),themePanel());
    if(!mask.all() && !matched)noMaskMatches();
    if(!other.archive)scan(other);
}

// Use the original display order, even after deleting a non-contiguous selection.
static void refreshAfterDelete(Panel& panel){
    const auto cursor=panel.cursor;
    const auto previous=std::move(panel.items);
    scan(panel);
    std::map<std::string_view,size_t> positions;
    for(size_t i=0;i<panel.items.size();++i)
        positions.emplace(panel.items[i].name,i);

    size_t before=0;
    bool found=false;
    for(size_t i=0;i<previous.size();++i){
        auto it=positions.find(previous[i].name);
        if(it==positions.end())continue;
        panel.items[it->second].marked=previous[i].marked;
        if(i<cursor)before=it->second;
        else if(!found){
            panel.cursor=it->second;
            found=true;
        }
    }
    if(!found)panel.cursor=before;
}

static void refreshLocalPanel(Panel& p, std::string_view focus = {}){
    // Preserve marks and cursor by name across resorting and insertion.
    if(p.archive) return;
    const auto current = p.cursor < p.items.size() ? p.items[p.cursor].name : std::string{};
    std::set<std::string> selected;
    for(const auto& item : p.items)
        if(item.marked) selected.insert(item.name);
    scan(p,focus);
    for(size_t i=0; i<p.items.size(); ++i){
        auto& item = p.items[i];
        if(item.name == current) p.cursor = i;
        item.marked = selected.count(item.name) != 0;
    }
    if(!focus.empty()){
        for(size_t i=0;i<p.items.size();++i)
            if(p.items[i].dir && p.items[i].name==focus){p.cursor=i;break;}
    }
}

static void checksumDialog(Panel& left,Panel& right,int active,bool verify,bool prompt=false){
    Panel& q=active==0?left:right;
    if(q.archive){
        errorMsg(russian()?"Контрольные суммы":"Checksums",
                 russian()?"Сначала извлеките файлы на диск клавишей F5.":"Extract the files to disk with F5 first.");
        return;
    }
    if(verify){
        std::vector<fs::path> requests;
        const bool current=q.cursor<q.items.size()&&!q.items[q.cursor].dir&&isChecksumName(q.items[q.cursor].name);
        if(!prompt && current)requests.push_back(q.cwd/fs::u8path(q.items[q.cursor].name));
        else{
            if(!prompt)for(auto& item:q.items)if(item.marked && !item.dir)requests.push_back(q.cwd/fs::u8path(item.name));
            if(requests.empty()){
                auto mask=dialogForm(russian()?"Проверка контрольных сумм":"Verify checksums",
                    russian()?"Файл или маска (*.sha;*.sfv)":"File or mask (*.sha;*.sfv)",
                    prompt ? "*.sha" : "");
                if(mask.empty())return;
                requests.push_back(q.cwd/fs::u8path(mask));
            }
        }
        zfm::console::checksumMonitor(requests.size() == 1 ? pathText(requests.front().filename()) : std::string{},russian(),
            [&](const auto& sink){checkRequest(requests,sink);});
        return;
    }

    auto& settings=gSettings.plugin;
    auto redraw=[&]{
        const auto [width,height]=terminalSize();
        drawDesktop(left,right,active,width,height,-1);
    };
    const auto choice=zfm::console::checksumDialog(checksumChoices(russian()),
        {checksumIndex(),settings["ChecksumSeparateFiles"]=="1",
         settings["ChecksumSeparateDirectories"]=="1",settings["ChecksumUnix"]=="1"},russian(),redraw);
    if(choice.algorithm<0)return;
    redraw();
    const auto& alg=checksumAlgorithms[choice.algorithm];
    fs::path output;
    if(!choice.perFile && !choice.perDirectory){
        const auto path=dialogForm(russian()?"Создание контрольных сумм":"Create checksums",
            russian()?"Сохранить файл контрольных сумм как":"Save checksums file as",
            pathText(q.cwd/("Checksums"+checksumExt(alg))));
        if(path.empty())return;
        output=q.cwd/fs::u8path(path);
        redraw();
    }
    std::vector<fs::path> roots;
    for(const auto& name:marked(q))roots.push_back(q.cwd/fs::u8path(name));
    if(roots.empty())roots.push_back(q.cwd);
    bool cancelled=false;
    const bool ok=createChecksums(roots,output,alg,true,choice.perFile,choice.unixFormat,choice.perDirectory,&cancelled);
    settings["ChecksumAlgorithm"]=alg;
    settings["ChecksumSeparateFiles"]=choice.perFile?"1":"0";
    settings["ChecksumSeparateDirectories"]=choice.perDirectory?"1":"0";
    settings["ChecksumUnix"]=choice.unixFormat?"1":"0";
    saveSettings();

    // Cancellation can leave completed per-file manifests on disk.
    refreshLocalPanel(left);
    refreshLocalPanel(right);
    if(!ok && !cancelled)errorMsg(russian()?"Ошибка":"Error",russian()?"Не удалось создать контрольные суммы":"Unable to create checksums");
}

static bool confirmDialog(const std::string& title,const std::string& text){
    return zfm::console::confirm(title,text,russian()?"Да":"Yes",russian()?"Нет":"No");
}
// 0 overwrite, 1 skip, 2 rename, 3 cancel
static ConflictResult resolveConflict(const std::string& operation,const fs::path& existing){
    std::vector<std::string> options=russian()?std::vector<std::string>{"Перезаписать","Пропустить","Переименовать...","Отмена"}:std::vector<std::string>{"Overwrite","Skip","Rename...","Cancel"};
    int choice=zfm::console::select(operation+" — "+pathText(existing),options,themePanel(),0);
    if(choice<0)return {3,existing};
    if(choice!=2)return {choice,existing};
    fs::path suggested=existing.filename(); suggested+=" (1)";
    std::string name=dialogForm(russian()?"Переименование":"Rename",russian()?"Новое имя":"New name",pathText(suggested));
    if(name.empty())return {3,existing};
    return {2,existing.parent_path()/fs::u8path(name)};
}
static bool ensureDirectory(const fs::path& directory){std::error_code ec;fs::create_directories(directory,ec);if(ec){errorMsg(russian()?"Ошибка":"Error",ec.message());return false;}return true;}
// Compare existing ancestors as filesystem objects, including aliases and
// case-insensitive paths. Check before creating any destination directory.
static bool nestedTarget(const fs::path& source,const fs::path& target){
    if(!fs::is_directory(source))return false;
    auto ancestor=fs::weakly_canonical(fs::absolute(target));
    for(;;){
        if(fs::exists(ancestor) && fs::equivalent(source,ancestor))return true;
        const auto parent=ancestor.parent_path();
        if(parent.empty() || parent==ancestor)return false;
        ancestor=parent;
    }
}

static bool transferItems(Panel& q,Panel& other,const std::vector<std::string>& names,bool move){
    const auto title=move?(russian()?"Перенос":"Move"):(russian()?"Копирование":"Copy");
    const auto base=other.archive?other.archivePath.parent_path():other.cwd;
    const auto destination=dialogForm(title,russian()?"Каталог назначения":"Destination directory",pathText(base));
    if(destination.empty())return false;
    const auto target=base/fs::u8path(destination);
    auto safe=[&](const fs::path& source,const fs::path& dest){
        if(!nestedTarget(source,dest))return true;
        errorMsg(title,russian()?"Нельзя поместить каталог внутрь себя.":"Cannot place a directory inside itself.");
        return false;
    };
    for(const auto& name:names)if(!safe(q.cwd/fs::u8path(name),target))return false;
    if(!ensureDirectory(target))return false;
    std::vector<std::pair<fs::path,fs::path>> copies;
    std::set<fs::path> targets;
    for(const auto& name:names){
        const auto source=q.cwd/fs::u8path(name);
        auto dst=target/fs::u8path(name);

        if(fs::exists(dst)){
            auto conflict=resolveConflict(title,dst);
            if(conflict.action==1)continue;
            if(conflict.action==3)return false;
            dst=conflict.target;
            if(conflict.action==2 && fs::exists(dst)){
                errorMsg(title,russian()?"Имя уже существует":"The new name already exists");
                return false;
            }
        }
        if(!safe(source,dst))return false;
        if(move){
            std::error_code ec;
            fs::rename(source,dst,ec);
            if(ec){errorMsg(title,ec.message());return false;}
        }else{
            if(!targets.insert(dst.lexically_normal()).second){
                errorMsg(title,russian()?"Совпадают имена назначения":"Duplicate target names");
                return false;
            }
            copies.emplace_back(source,dst);
        }
    }
    if(copies.empty())return true;
    const auto detail=copies.size()==1?pathText(copies.front().first.filename()):
        std::string(russian()?"Объектов: ":"Items: ")+std::to_string(copies.size());
    if(!showProgress(title,detail,0,1,themePanel(),true,zfm::console::CancelPrompt::Copy))return false;
    bool cancelled=false;
    try{
        return zfm::console::withActivity([&](const auto& stop){
            zfm::CopyBatch batch;
            for(const auto& pair:copies){
                if(stop(0,0))return false;
                batch.add(pair.first,pair.second,stop);
                if(cancelled)return false;
            }
            return batch.run(stop);
        },cancelled);
    }catch(const std::exception& e){errorMsg(title,e.what());return false;}
}
static void transfer(Panel& q,Panel& other,const std::vector<std::string>& names,bool move){
    if(names.empty() || q.archive)return;
    const bool completed=transferItems(q,other,names,move);
    if(move || q.cwd==other.cwd)refreshLocalPanel(q);
    refreshLocalPanel(other);
    if(completed && move)for(auto& item:q.items)item.marked=false;
}

static void viewEntry(Panel& q){
    if(q.cursor>=q.items.size())return;
    const auto& item=q.items[q.cursor];
    if(!q.archive){if(!item.dir)viewFile(q.cwd/fs::u8path(item.name));return;}
    if(item.dir){
        zfm::console::viewer(russian()?"Информация об архиве":"Archive information",zfm::archive::describe(q.archivePath),themePanel());
        return;
    }
    if(item.size>10*1024*1024)throw std::runtime_error(russian()?"Файл больше 10 МиБ":"File exceeds 10 MiB");
    zfm::StagingDirectory tmp(fs::temp_directory_path()/"preview");
    if(!zfm::archive::extractSelected(q.archivePath,tmp.path(),{q.archivePrefix+item.name},q.archivePrefix,{},true))
        throw std::runtime_error(russian()?"Ошибка просмотра":"Preview failed");
    viewFile(tmp.path()/fs::u8path(item.name));
}
static void menuFileAction(Panel& left,Panel& right,int active,size_t item,bool& leave){
    Panel& q=active==0?left:right; Panel& o=active==0?right:left; auto names=marked(q);
    if(item==0){viewEntry(q);return;}
    if(item==2){
        if(q.archive){extractPanel(q,o,true);return;}
        if(names.empty())return; transfer(q,o,names,false); return;
    }
    if(item==3){
        if(q.archive||names.empty()||names.front()==".."){errorMsg(russian()?"Ошибка операции":"Operation error",russian()?"Переименование внутри архива недоступно":"Rename inside an archive is unavailable");return;}
        std::string n=dialogForm(russian()?"Переименование":"Rename",russian()?"Новое имя":"New name",names.front()); if(n.empty())return; fs::path target=q.cwd/fs::u8path(n);if(fs::exists(target)){auto r=resolveConflict(russian()?"Переименование":"Rename",target);if(r.action==1 || r.action==3)return;target=r.target;if(r.action==2 && fs::exists(target)){errorMsg(russian()?"Ошибка переименования":"Rename error",russian()?"Имя уже существует":"The new name already exists");return;}} std::error_code ec; fs::rename(q.cwd/fs::u8path(names.front()),target,ec); if(ec)errorMsg(russian()?"Ошибка переименования":"Rename error",ec.message()); else scan(q); return;
    }
    if(item==4){
        if(q.archive){errorMsg(russian()?"Ошибка операции":"Operation error",russian()?"Каталоги внутри архива создаются при добавлении файлов":"Directories inside an archive are created while adding files");return;}
        const auto title=russian()?"Создание каталога":"Create directory";
        const auto name=dialogForm(title,russian()?"Имя каталога":"Directory name");
        if(name.empty())return;
        auto target=q.cwd/fs::u8path(name);
        if(fs::exists(target)){
            const auto conflict=resolveConflict(title,target);
            if(conflict.action==2)target=conflict.target;
            else if(conflict.action!=0 || !fs::is_directory(target))return;
        }
        if(!ensureDirectory(target))return;

        // A nested path selects its visible ancestor without changing the working directory.
        const auto relative=target.lexically_normal().lexically_relative(q.cwd.lexically_normal());
        const auto first=relative.begin();
        const auto focus=first!=relative.end() && *first!=".." && *first!="."
            ? pathText(*first) : std::string{};
        refreshLocalPanel(q,focus);
        if(!o.archive && o.cwd==q.cwd)refreshLocalPanel(o);
        return;
    }
    if(item==5){
        if(names.empty())return;
        if(q.archive){
            if(enabled("ShowAllVersions"))throw std::runtime_error(russian()?"Для удаления отключите показ версий":"Turn off history view before deleting");
            auto entries=zfm::archive::selectNames(q.archivePath,q.archivePrefix,names);
            if(!entries.empty() && confirmDialog(russian()?"Удаление":"Delete",russian()?"Пометить удалёнными в новом снимке?":"Mark deleted in a new snapshot?")){
                if(!zfm::archive::removeEntries(q.archivePath,entries))throw std::runtime_error("ZPAQ update failed");
                refreshAfterDelete(q);
                if(o.archive && o.archivePath==q.archivePath)refreshAfterDelete(o);
            }
            return;
        }
        std::string prompt=(russian()?"Удалить элементов: ":"Delete items: ")+std::to_string(names.size()); if(gSettings.plugin["ConfirmDelete"]!="0" && !confirmDialog(russian()?"Удаление":"Delete",prompt))return;
        for(const auto& n:names){std::error_code ec;fs::remove_all(q.cwd/fs::u8path(n),ec);if(ec){errorMsg(russian()?"Ошибка удаления":"Delete error",ec.message());break;}}
        refreshAfterDelete(q);
        if(!o.archive && o.cwd==q.cwd)refreshAfterDelete(o);
        else refreshLocalPanel(o);
        return;
    }
    if(item==7){unpackSelection(q,o);return;}
    if(item==9){leave=true;return;}
}

enum class SettingAction { Engine,Theme,Language,Level,Checksum,Delete,About,Save,
                           Pack,History,Extract,Encryption,Rule };
struct SettingCommand {SettingAction action;const char *ru,*en,*hintRu="",*hintEn="";};
static const SettingCommand settingsMenu[]={
    {SettingAction::Engine,"Движок упаковки...","Packing engine...",
        "Выберите движок для записи архива. Оба читают формат ZPAQ.","Choose the packing engine. Both use the ZPAQ format."},
    {SettingAction::Level,"Уровень сжатия...","Compression level...",
        "Выберите баланс между скоростью и размером архива.","Choose a balance between speed and archive size."},
    {SettingAction::Pack,"ZPAQ · Упаковка...","ZPAQ · Packing...",
        "Настройте размер блока, хранение путей и сравнение файлов.","Set block size, stored paths and file comparison."},
    {SettingAction::Encryption,"ZPAQ · Шифрование","ZPAQ · Encryption",
        "Задайте пароль для новых архивов или отключите шифрование.","Set a password for new archives or turn encryption off."},
    {SettingAction::History,"ZPAQ · История...","ZPAQ · History...",
        "Выберите, как показывать версии и удалённые файлы.","Choose how to display versions and deleted files."},
    {SettingAction::Extract,"ZPAQ · Распаковка...","ZPAQ · Extraction...",
        "Настройте проверку записи, даты папок и чтение томов.","Set write checks, folder dates and volume numbering."},
    {SettingAction::Rule,"──","──"},
    {SettingAction::Checksum,"Алгоритм контрольных сумм...","Checksum algorithm...",
        "Выберите алгоритм по умолчанию для создания сумм по Alt+H.","Choose the default algorithm for creating checksums with Alt+H."},
    {SettingAction::Delete,"Подтверждение удаления...","Delete confirmation...",
        "Нужно ли спрашивать разрешение перед удалением с диска по F8?","Choose whether F8 asks before deleting files from disk."},
    {SettingAction::Theme,"Цветовая схема...","Color scheme...",
        "Выберите цвета панелей, меню и курсора.","Choose colours for the panels, menu and cursor."},
    {SettingAction::Language,"Язык интерфейса...","Interface language...",
        "Выберите язык меню, подсказок и справки.","Choose the language of menus, tips and help."},
    {SettingAction::Rule,"──","──"},
    {SettingAction::Save,"Сохранить настройки","Save settings",
        "Запишите текущие настройки в файл zfm.ini.","Save the current settings to zfm.ini."},
    {SettingAction::About,"О программе...","About...",
        "Посмотрите версии программы и движков, дату сборки и автора.","View app and engine versions, build date and credits."}
};
static std::vector<std::string> settingsLabels(){
    std::vector<std::string> labels;
    for(const auto& item:settingsMenu){
        std::string name=russian()?item.ru:item.en;
        if(item.action==SettingAction::Encryption){
            if(!enabled("Encrypt"))name+=russian()?" · выкл.":" · off";
            else if(zfm::archive::newArchivePasswordSet())name+=russian()?" · сеанс":" · session";
            else name+=russian()?" · запрос":" · ask";
        }
        labels.push_back(name);
    }
    return labels;
}
static void configurationDialog(Panel& left,Panel& right,int active,SettingAction choice){
    const auto redraw=[&]{
        const auto [width,height]=terminalSize();
        drawDesktop(left,right,active,width,height,-1);
    };
    const bool ru=russian();
    using A=SettingAction;
    switch(choice){
        case A::Rule:return;
        case A::Pack:return archiveSettingsDialog(left,right,active,0);
        case A::History:return archiveSettingsDialog(left,right,active,1);
        case A::Extract:return archiveSettingsDialog(left,right,active,2);
        case A::Encryption:return encryptionDialog(redraw);
        case A::About:return about();
        case A::Save:return saveSettings();
        default:break;
    }
    if(choice==A::Engine){
        int n=zfm::console::describedSelect(russian()?"Движок упаковки":"Packing engine",settingHelpTitle(),{
            {"ZPAQ 7.15",russian()?"Классический движок с уровнями от 0 до 5. Оставьте его, если не уверены в выборе.":"The classic engine offers levels 0 to 5. Choose this if you are unsure."},
            {"zpaqfranz 66.1",russian()?"Добавляет уровень 6 для сжатия структурированных данных. Выбор движка не влияет на распаковку.":"Adds level 6 for structured data. The choice of packing engine does not affect extraction."}
        },gSettings.engine=="franz"?1:0,redraw,true);
        if(n>=0)gSettings.engine=n==0?"classic":"franz";
    }
    else if(choice==A::Theme){
        const int n=zfm::console::describedSelect(ru?"Цветовая схема":"Color scheme",settingHelpTitle(),{
            {"Norton",ru?"Синие панели и голубой курсор в стиле классических файловых менеджеров.":"Classic blue panels with a cyan cursor."},
            {"Green",ru?"Чёрный фон с зелёной строкой меню и ярко-зелёным курсором.":"Black panels with a green menu bar and a bright green cursor."},
            {"Amber",ru?"Жёлтый курсор на чёрном фоне. Архивы выделены белым.":"Yellow cursor on black. Archive names appear in white."},
            {"Mono",ru?"Чёрный, белый и оттенки серого. Подходит для терминалов с ограниченной палитрой.":"Black, white and grey. Useful on terminals with limited colour support."}
        },zfm::paletteIndex(gSettings.theme),redraw);
        if(n>=0)gSettings.theme=zfm::palettes[n].id;
    }
    else if(choice==A::Language){
        int n=zfm::console::describedSelect("Language / Язык",settingHelpTitle(),{
            {"Русский",ru?"Меню, подсказки и справка будут на русском языке.":"Use Russian for menus, tips and help."},
            {"English",ru?"Меню, подсказки и справка будут на английском языке.":"Use English for menus, tips and help."}
        },ru?0:1,redraw);
        if(n>=0)gSettings.lang=n==0?"ru":"en";
    }
    else if(choice==A::Level){
        // Adapted from the WCX language resources 5001 and 5016.
        using Items=std::vector<zfm::console::DescribedItem>;
        Items levels=russian()?Items{
            {"0 (только дедупликация)","Новые данные сохраняются без сжатия. Повторяющиеся фрагменты записываются только один раз."},
            {"1 (быстро)","LZ77 ищет повторы в данных. Распаковка очень быстрая."},
            {"2 (быстро)","LZ77 тщательнее ищет повторяющиеся фрагменты. Распаковка остаётся очень быстрой."},
            {"3 (медленно)","LZ77 с контекстной моделью или преобразование BWT. Распаковка немного быстрее сжатия."},
            {"4 (медленно)","Применяется LZ77 с контекстной моделью, BWT или сама контекстная модель. Скорости сжатия и распаковки близки."},
            {"5 (очень медленно)","Контекстная модель пытается сжать даже плохо сжимаемые данные. Сжатие и распаковка занимают примерно одинаковое время."}
        }:Items{
            {"0 (deduplication only)","Stores new data without compression. Duplicate fragments are stored only once."},
            {"1 (fast)","LZ77 finds repeated data and offers very fast decompression."},
            {"2 (fast)","LZ77 searches more thoroughly for repeated data. Decompression remains very fast."},
            {"3 (slow)","Uses LZ77 with context modeling or the Burrows-Wheeler transform (BWT). Decompression is slightly faster than compression."},
            {"4 (slow)","Uses LZ77 with context modeling, BWT or context modeling alone. Compression and decompression speeds are similar."},
            {"5 (very slow)","Context modeling tries to compress even data that appears incompressible. Compression and decompression take similar time."}
        };
        if(gSettings.engine=="franz")levels.push_back({"6 (zpaqfranz m4.5)",russian()?
            "К методу 4 добавлены контексты для структурированных данных. Архив может получиться меньше, но сжатие займёт больше времени.":
            "Extends method 4 with extra contexts for structured data. It can produce smaller archives at the cost of slower compression."});
        const int n=zfm::console::describedSelect(russian()?"Уровень сжатия":"Compression level",
            russian()?"Описание метода":"Method description",levels,configuredLevel(),redraw);
        if(n>=0)gSettings.plugin["CompressionLevel"]=std::to_string(n);
    }
    else if(choice==A::Checksum){
        int n=zfm::console::describedSelect(ru?"Алгоритм контрольных сумм":"Checksum algorithm",
            ru?"Описание алгоритма":"Algorithm description",checksumChoices(ru),checksumIndex(),redraw);
        if(n>=0)gSettings.plugin["ChecksumAlgorithm"]=checksumAlgorithms[n];
    }
    else if(choice==A::Delete){
        int n=zfm::console::describedSelect(ru?"Подтверждение удаления":"Delete confirmation",settingHelpTitle(),{
            {ru?"Да":"Yes",ru?"Перед удалением с диска F8 попросит подтверждение. Это поможет избежать случайного удаления.":"F8 asks before deleting files from disk to help prevent accidental deletion."},
            {ru?"Нет":"No",ru?"F8 сразу удалит выбранные файлы с диска без корзины. В архиве подтверждение останется.":"F8 deletes files from disk immediately, bypassing the recycle bin. Archive deletion still asks first."}
        },gSettings.plugin["ConfirmDelete"]=="0"?1:0,redraw,true);
        if(n>=0)gSettings.plugin["ConfirmDelete"]=n==0?"1":"0";
    }
    if(!zfm::console::lastDialogCancelled()){applyOptions();saveSettings();}
}
static void drawFunctionBar(int W,int H);
static std::string selectionInfo(const Panel&,size_t);

struct MenuHeading { int x; std::string label; };
static std::vector<MenuHeading> menuHeadings(int width){
    std::vector<std::string> labels=russian()?
        std::vector<std::string>{"Левая панель","Файл","Команда","Настройки","Правая панель"}:
        std::vector<std::string>{"Left panel","File","Command","Settings","Right panel"};
    int needed=18;
    for(const auto& label:labels)needed+=int(utf8Width(label));
    if(width<needed)labels=russian()?
        std::vector<std::string>{"Левая","Файл","Ком.","Настр.","Правая"}:
        std::vector<std::string>{"Left","File","Cmd","Setup","Right"};
    std::vector<MenuHeading> result;
    int x=1;
    for(const auto& label:labels){
        result.push_back({x,label});
        x+=int(utf8Width(label))+(width<needed?2:4);
    }
    return result;
}
static int menuCategoryAt(int x,int width){
    auto headings=menuHeadings(width);
    for(size_t i=0;i<headings.size();++i){
        const auto& h=headings[i];
        if(x>=h.x && x<h.x+int(utf8Width(h.label))+2)return int(i);
    }
    return -1;
}
static void drawMenuBar(int width,int active){
    auto headings=menuHeadings(width);
    zfm::console::paint()<<ansiAt(1,1)<<themeBar()<<std::string(width,' ');
    for(size_t i=0;i<headings.size();++i){
        const auto& h=headings[i];
        auto first=utf8Trim(h.label,1);
        const bool current=int(i)==active;
        zfm::console::paint()<<ansiAt(1,h.x)<<(current?"\x1b[0;44;97m":themeBar(true))
                 <<" "<<first<<(current?"\x1b[0;44;97m":themeBar())<<h.label.substr(first.size())<<" ";
    }
    zfm::console::paint()<<"\x1b[0m";
}
static int leftWidth(int width){return (width-1)/2;}
static void drawDesktop(const Panel& left,const Panel& right,int active,int W,int H,int category=-1){
    const int split=leftWidth(W);
    drawMenuBar(W,category);
    panel(left,1,split,H-1,active==0);
    panel(right,split+1,W-split,H-1,active==1);
    const Panel& current=active?right:left;
    zfm::console::paint()<<ansiAt(H-1,1)<<themeStatus();
    zfm::console::paint()<<selectionInfo(current,W)<<"\x1b[0m";
    drawFunctionBar(W,H);
}
static void choosePanelSort(Panel& p){
    const auto orders=russian()?std::vector<std::string>{"Имя","Размер","Дата"}:
                                std::vector<std::string>{"Name","Size","Date"};
    const int initial=p.order=="size"?1:p.order=="date"?2:0;
    const auto choice=zfm::console::sortDialog(russian()?"Порядок сортировки":"Sort order",orders,
        russian()?"Обратный":"Reverse",russian()?"Отмена":"Cancel",{initial,p.reverse});
    if(choice.index<0)return;
    const auto cursor=p.cursor<p.items.size()?p.items[p.cursor].name:std::string{};
    p.order=choice.index==0?"name":choice.index==1?"size":"date";
    p.reverse=choice.reverse;
    gSettings.plugin[p.side+"SortOrder"]=p.order;
    gSettings.plugin[p.side+"SortReverse"]=p.reverse?"1":"0";
    saveSettings();
    sortPanel(p);
    for(size_t i=0;i<p.items.size();++i)if(p.items[i].name==cursor){p.cursor=i;break;}
}

static int topMenu(Panel& left,Panel& right,int active,int requestedCategory=-1){
    const auto cats=menuHeadings(terminalSize().first);
    int cat=(requestedCategory>=0&&requestedCategory<(int)cats.size())?requestedCategory:(active==0?0:4); size_t cur=0;
    auto itemsFor=[&](int c){
        if(c==0||c==4)return russian()?std::vector<std::string>{"Выбор диска...","Формат списка...","Порядок сортировки...","Фильтр...","────────────────────────","Перечитать панель"}:std::vector<std::string>{"Select drive...","Listing format...","Sort order...","Filter...","────────────────────────","Reread panel"};
        if(c==1)return russian()?std::vector<std::string>{"Просмотр","────────────────────────","Копирование","Переименование","Создание каталога","Удалить","────────────────────────","Распаковать из архива","────────────────────────","Выход"}:std::vector<std::string>{"View","────────────────────────","Copy","Rename","Create directory","Delete","────────────────────────","Unpack archive","────────────────────────","Exit"};
        if(c==2)return russian()?std::vector<std::string>{"Добавить в архив...","Извлечь из архива...","────────────────────────","Выделить по маске...","Снять выделение по маске...","Инвертировать выбор","Выделить все","Снять выделение со всех","────────────────────────","Создать контрольные суммы...","Проверить контрольные суммы...","История архива...","Проверить архив","Найти текст в архиве..."}:std::vector<std::string>{"Add to archive...","Extract archive...","────────────────────────","Select by mask...","Unselect by mask...","Invert selection","Select all","Unselect all","────────────────────────","Create checksums...","Verify checksums...","Archive history...","Test archive","Find text in archive..."};
        return settingsLabels();
    };
    auto items=itemsFor(cat);
    size_t menuTop=0;
    auto menuHotkey=[&](int c,size_t i)->std::string{if(c==1){static const char* k[]={"F3","","F5","F6","F7","F8","","F4","","F10"};return i<10?k[i]:"";}if(c==2){static const char* k[]={"F2","F4","","","","","","","","Alt+H","Alt+V"};return i<11?k[i]:"";}if(c==3){static const char* k[]={"","","","","","","","","","",""};return i<11?k[i]:"";}return "";};
    auto isSeparator=[&](size_t i){return i<items.size()&&!items[i].empty()&&items[i].find("──")!=std::string::npos;};
    bool redrawSurface=true;
    for(;;){
        auto ts=terminalSize();
        const int W=std::max(40,ts.first),H=std::max(16,ts.second);
        int labelWidth=0,shortcutWidth=0;
        for(size_t i=0;i<items.size();++i){
            if(isSeparator(i))continue;
            labelWidth=std::max(labelWidth,int(utf8Width(items[i])));
            shortcutWidth=std::max(shortcutWidth,int(utf8Width(menuHotkey(cat,i))));
        }
        const int hintHeight=cat==3?5:0;
        const size_t visible=std::min(items.size(),size_t(H-3-hintHeight));
        menuTop=std::min(menuTop,items.size()-visible);
        if(cur<menuTop)menuTop=cur;
        if(cur>=menuTop+visible)menuTop=cur-visible+1;
        const int shortcuts=shortcutWidth?shortcutWidth+2:0;
        const int boxW=std::min(W,std::max(cat==3?42:24,labelWidth+shortcuts+4));
        const int x=std::min(menuHeadings(W)[cat].x,W-boxW+1);
        const int textWidth=boxW-4-shortcuts;
        const char* base="\x1b[30;47m";
        auto paintMenuRow=[&](size_t i){
            zfm::console::paint()<<ansiAt(3+int(i-menuTop),x)<<base<<"│";
            if(isSeparator(i))zfm::console::paint()<<repeatGlyph("─",boxW-2);
            else{
                auto hk=menuHotkey(cat,i);
                if(i==cur)zfm::console::paint()<<"\x1b[44;93m";
                zfm::console::paint()<<" "<<padUtf8(utf8Trim(items[i],textWidth),textWidth)
                         <<std::string(shortcuts-utf8Width(hk),' ')<<hk<<" ";
            }
            zfm::console::paint()<<base<<"│";
        };
        auto paintHint=[&]{
            if(cat!=3)return;
            const auto& item=settingsMenu[cur];
            zfm::console::descriptionBox(x,4+int(visible),boxW,hintHeight-2,
                settingHelpTitle(),russian()?item.hintRu:item.hintEn);
        };
        if(redrawSurface){
            // Restore the actual panel contents, then overlay only the popup bounds.

            drawDesktop(left,right,active,W,H,cat);
            auto rule=repeatGlyph("─",boxW-2);
            zfm::console::paint()<<ansiAt(2,x)<<base<<"┌"<<rule<<"┐";
            for(size_t i=menuTop;i<menuTop+visible;++i)paintMenuRow(i);
            zfm::console::paint()<<ansiAt(3+int(visible),x)<<base<<"└"<<rule<<"┘\x1b[0m";
            paintHint();
            zfm::console::paint()<<std::flush;
            redrawSurface=false;
        }
        const size_t oldCur=cur;
        auto updateSelection=[&]{
            if(cur==oldCur)return;
            if(cur<menuTop || cur>=menuTop+visible){redrawSurface=true;return;}
            paintMenuRow(oldCur);
            paintMenuRow(cur);
            paintHint();
            zfm::console::paint()<<"\x1b[0m"<<std::flush;
        };
        int c=key();
        if(c==27||c==1000+67)return 0;
        if(c>=zfm::console::keyF1&&c<=zfm::console::keyF10)return c;
        if(c==zfm::console::keyResize){redrawSurface=true;continue;}
        if(c>=zfm::console::unicodeBase)continue;
        if(c>=2000000){
            int v=c-2000000,mx=v&4095,my=v>>12;
            if(my==1){
                int hit=menuCategoryAt(mx,W);
                if(hit>=0){cat=hit;items=itemsFor(cat);cur=0;redrawSurface=true;}
                continue;
            }
            if(mx<=x||mx>=x+boxW-1||my<3||my>=3+int(visible))continue;
            size_t hit=menuTop+size_t(my-3);
            if(isSeparator(hit))continue;
            cur=hit;
            // A modal command opens before the next menu iteration.
            updateSelection();
            c=13;
        }
        if(c==zfm::console::keyHome||c==zfm::console::keyPageUp)cur=0;
        else if(c==zfm::console::keyEnd||c==zfm::console::keyPageDown)cur=items.size()-1;
        else if(c==zfm::console::keyLeft || c==zfm::console::keyRight){
            cat=zfm::console::menuStep(cat,int(cats.size()),c==zfm::console::keyLeft?-1:1);
            items=itemsFor(cat);
            cur=0;
            redrawSurface=true;
            continue;
        }
        else if(c==zfm::console::keyUp || c==zfm::console::keyDown){
            const int direction=c==zfm::console::keyUp?-1:1;
            const int next=zfm::console::menuStep(int(cur),int(items.size()),direction,isSeparator);
            if(next>=0)cur=size_t(next);
        }
        else if(c==13){
            if(isSeparator(cur))continue;
            bool leave=false;
            if(cat==1){menuFileAction(left,right,active,cur,leave);}
            else if(cat==0||cat==4){
                Panel& q=cat==0?left:right;
                if(cur==0){selectPanelPath(q);}
                else if(cur==1){std::vector<std::string> formats=russian()?std::vector<std::string>{"Полный","Краткий"}:std::vector<std::string>{"Full","Brief"};int selected=gSettings.plugin["PanelFormat"]=="brief"?1:0;int fmt=zfm::console::select(russian()?"Формат списка":"Panel format",formats,themePanel(),selected);if(fmt>=0){gSettings.plugin["PanelFormat"]=fmt==0?"full":"brief";saveSettings();scan(q);}}
                else if(cur==2)choosePanelSort(q);
                else if(cur==3){std::string filter=dialogForm(russian()?"Фильтр файлов":"File filter",russian()?"Часть имени, пусто — без фильтра":"Part of name, empty disables filter",gSettings.plugin["PanelFilter"]);if(!zfm::console::lastDialogCancelled()){gSettings.plugin["PanelFilter"]=filter;saveSettings();scan(q);}}
                else if(cur==5){scan(q);}
            }
            else if(cat==2){
                Panel& q=active==0?left:right; Panel& o=active==0?right:left;
                if(cur==0)addArchive(left,right,active);
                else if(cur==1)unpackSelection(q,o);
                else if(cur==3||cur==4){std::string mask=dialogForm(russian()?"Маска файлов":"File mask",russian()?"Маска (* и ? поддерживаются)":"Mask (* and ? supported)","*");if(!mask.empty())for(auto& it:q.items)if(it.name!=".."&&maskMatch(it.name,mask))it.marked=cur==3;}
                else if(cur==5){for(auto& it:q.items)if(it.name!="..")it.marked=!it.marked;}
                else if(cur==6){for(auto& it:q.items)if(it.name!="..")it.marked=true;}
                else if(cur==7){for(auto& it:q.items)it.marked=false;}
                else if(cur==9)checksumDialog(left,right,active,false);
                else if(cur==10)checksumDialog(left,right,active,true,true);
                else if(cur>=11)archiveCommand(q,int(cur));
            }
            else if(cat==3){
                configurationDialog(left,right,active,settingsMenu[cur].action);
                items=itemsFor(cat);
            }
            if(leave)return zfm::console::keyF10;
            if(!zfm::console::lastDialogCancelled())return 0;
            redrawSurface=true;
            continue;
        }
        updateSelection();
    }
}

struct FunctionBar {
    int width;
    int cells(int index)const{return (width-9)/10+(index<(width-9)%10);}
    int hit(int column)const{
        for(int i=0;i<10;++i){
            if(column>=1 && column<=cells(i))return i;
            column-=cells(i)+1;
        }
        return -1;
    }
};
static void drawFunctionBar(int W,int H){
    const std::string ru[]={"Помощь",archiveLabel(),"Просмотр","Распак","Копия","Перенос","Каталог","Удалить","Меню","Выход"};
    const std::string en[]={"Help",archiveLabel(),"View","Unpack","Copy","Move","Mkdir","Delete","Menu","Quit"};
    const auto bar=themeBar(),number=themeBar(true);
    const FunctionBar layout{W};
    auto& out=zfm::console::paint();
    out<<ansiAt(H,1);
    for(int i=0;i<10;++i){
        const int room=layout.cells(i)-1;
        static const char* shortRu[]={"Пом","Арх","Вид","Изв","Коп","Пер","Кат","Уд","Меню","Вых"};
        static const char* shortEn[]={"Help","Add","View","Ext","Copy","Move","Dir","Del","Menu","Quit"};
        auto label=russian()?ru[i]:en[i];
        if(utf8Width(label)>size_t(room-1))label=russian()?shortRu[i]:shortEn[i];
        if(utf8Width(label)<size_t(room))label=" "+label;
        out<<number<<(i+1)%10<<bar<<padUtf8(utf8Trim(label,room),room);
        if(i!=9)out<<"\x1b[0;40;37m ";
    }
    out<<"\x1b[0m";
}
static std::string statusSize(uintmax_t bytes,size_t available){
    auto exact=std::to_string(bytes);
    for(size_t pos=exact.size();pos>3;pos-=3)exact.insert(pos-3," ");
    if(russian()){
        const auto digit=bytes%10, lastTwo=bytes%100;
        exact+=(digit>=2 && digit<=4 && (lastTwo<12 || lastTwo>14))?" байта":" байт";
    }else exact+=bytes==1?" byte":" bytes";
    if(bytes<1024)return exact;

    static const char* const ru[]={"","КБ","МБ","ГБ","ТБ","ПБ","ЭБ"};
    static const char* const en[]={"","KB","MB","GB","TB","PB","EB"};
    uintmax_t scale=1;
    size_t unit=0;
    while(unit<6 && bytes/scale>=1024){scale*=1024; ++unit;}
    // Round only the remainder so even UINT64_MAX fits.
    const auto tenths=bytes/scale*10+((bytes%scale)*10+scale/2)/scale;
    auto compact=std::to_string(tenths/10);
    if(tenths%10)compact+="."+std::to_string(tenths%10);
    compact+=" ";
    compact+=russian()?ru[unit]:en[unit];
    const auto both=exact+" ("+compact+")";
    return utf8Width(both)<=available?both:exact;
}

static std::string selectionInfo(const Panel& p,size_t width){
    std::string label,detail;
    size_t files=0,dirs=0;
    uintmax_t bytes=0;
    for(const auto& item:p.items){
        if(!item.marked || item.name=="..")continue;
        if(item.dir)++dirs;
        else{++files; bytes+=item.size;}
    }
    const size_t available=width>2?width-2:0;
    if(files || dirs){
        label=(russian()?"Выбрано файлов: ":"Selected files: ")+std::to_string(files)
              +(russian()?"  каталогов: ":"  directories: ")+std::to_string(dirs);
        detail=statusSize(bytes,available);
    }else if(p.cursor<p.items.size()){
        const auto& item=p.items[p.cursor];
        if(item.name!="..")label=item.name;
        if(!item.dir)detail=statusSize(item.size,available);
    }
    const auto right=utf8Width(detail);
    if(right>=width)return utf8Trim(detail,width,true);
    const auto room=width-right-(right?1:0);
    if(utf8Width(label)>room){
        const auto tail=room/3;
        label=room?utf8Trim(label,room-tail-1)+"…"+utf8Trim(label,tail,true):"";
    }
    return padUtf8(label,width-right)+detail;
}
int main(int argc, char** argv) try {
#ifdef _WIN32
    int count=0;
    auto wide=CommandLineToArgvW(GetCommandLineW(),&count);
    if(!wide)return 2;
    std::vector<std::string> strings;
    std::vector<char*> args;
    for(int i=0;i<count;++i)strings.push_back(fs::path(wide[i]).u8string());
    LocalFree(wide);
    for(auto& text:strings)args.push_back(text.data());
    args.push_back(nullptr);
    argv=args.data();argc=count;
#endif
#ifdef SIGXFSZ
    // Report EFBIG as a write failure so staged files can be discarded.
    std::signal(SIGXFSZ,SIG_IGN);
#endif
    if(argc==2 && std::string(argv[1])=="--key-test"){
        initConsole();
        zfm::console::testKeys();
        restoreConsole();
        return 0;
    }
    loadSettings();
    if(argc>2 && std::string(argv[1])!="--set")if(auto key=std::getenv("ZFM_PASSWORD"))zfm::archive::password(fs::u8path(argv[2]),key);
    if ((argc > 1 && std::string(argv[1]) == "--version") || std::getenv("ZPAQ_FM_VERSION") || std::getenv("ZPAQ_FM_SHOW_VERSION")) { std::cout << PRODUCT << " (" << SHORT_NAME << ") " << VERSION << "\n"; return 0; }
    try {
        if (argc > 1 && std::string(argv[1]) == "--list" && argc > 2) { std::vector<std::string> n; if(!builtinList(fs::u8path(argv[2]),n)) return 2; for(auto& x:n) std::cout<<x<<"\n"; return 0; }
        if (argc > 1 && std::string(argv[1]) == "--test" && argc > 2) { bool ok=zfm::archive::verify(fs::u8path(argv[2])); std::cout<<(ok?"OK":"FAILED")<<"\n"; return ok?0:2; }
        if (argc > 1 && std::string(argv[1]) == "--history" && argc > 2) { std::string h; bool ok=builtinHistory(fs::u8path(argv[2]),h); std::cout<<h; return ok?0:2; }
        if (argc > 1 && std::string(argv[1]) == "--rollback" && argc > 4) return builtinExtractVersion(fs::u8path(argv[2]),fs::u8path(argv[4]),std::atoi(argv[3]))?0:2;
        if (argc > 1 && std::string(argv[1]) == "--repair" && argc > 2) { std::vector<std::string> n; return builtinList(fs::u8path(argv[2]),n)?0:2; }
        if (argc > 1 && std::string(argv[1]) == "--hash" && argc > 2) { std::cout<<"SHA1 "<<checksumFile(fs::u8path(argv[2]),"SHA1")<<"\nSHA256 "<<checksumFile(fs::u8path(argv[2]),"SHA256")<<"\n"; return 0; }
        if (argc > 1 && std::string(argv[1]) == "--checksum-create" && argc > 4) { std::vector<fs::path> roots;for(int i=4;i<argc;++i)roots.emplace_back(fs::u8path(argv[i]));return createChecksums(roots,fs::u8path(argv[3]),argv[2],true,false,false)?0:2; }
        if (argc > 1 && std::string(argv[1]) == "--checksum-verify" && argc > 2) { bool passed=false;std::cout<<verifyChecksums(fs::u8path(argv[2]),&passed);return passed?0:2; }
        if (argc > 1 && std::string(argv[1]) == "--capabilities") { std::cout<<capabilities(); return 0; }
        if (argc > 1 && std::string(argv[1]) == "--extract" && argc > 3) return builtinExtract(fs::u8path(argv[2]),fs::u8path(argv[3]))?0:2;
        if(argc>3 && std::string(argv[1])=="--add"){
            auto archive=fs::u8path(argv[2]);
            if(argc==4)return builtinAdd(archive,fs::u8path(argv[3]))?0:2;
            if(enabled("Encrypt") && !fs::exists(archive) && !zfm::archive::hasPassword(archive))return 2;
            std::vector<fs::path> paths;
            for(int i=3;i<argc;++i)paths.push_back(fs::u8path(argv[i]));
            zfm::archive::Stats stats;
            return zfm::archive::pack(archive,collectSources(archive,paths),configuredLevel(),stats)?0:2;
        }
        if(argc==3 && std::string(argv[1])=="--import-wcx"){
            auto profile=fs::u8path(argv[2]);
            if(!fs::is_regular_file(profile))return 2;
            readIni(profile,true);applyOptions();saveSettings();return 0;
        }
        if(argc>2 && std::string(argv[1])=="--set"){
            for(int i=2;i<argc;++i){
                std::string arg=argv[i];auto p=arg.find('=');
                if(p==std::string::npos)return 2;
                auto key=arg.substr(0,p),v=arg.substr(p+1);
                if(key=="language" && (v=="ru"||v=="en"))gSettings.lang=v;
                else if(key=="theme")gSettings.theme=v;
                else if(key=="engine" && (v=="classic" || v=="franz"))gSettings.engine=v;
                else if(key=="CompressionLevel" && v.size()==1 && v[0]>='0' && v[0]<='6')gSettings.plugin[key]=v;
                else if(!importOption(key,v))return 2;
            }
            applyOptions();saveSettings();return 0;
        }
        if(argc==4 && std::string(argv[1])=="--search"){
            if(!enabled("SupportTextSearch"))return 2;
            for(auto& n:zfm::archive::search(fs::u8path(argv[2]),argv[3]))std::cout<<n<<'\n';
            return 0;
        }
        if(argc>=4 && std::string(argv[1])=="--delete")
            return zfm::archive::removeEntries(fs::u8path(argv[2]),std::vector<std::string>(argv+3,argv+argc))?0:2;
        if(argc==4 && std::string(argv[1])=="--restore"){
            int v=std::stoi(argv[3]);zfm::archive::Stats stats;
            return v>0 && zfm::archive::pack(fs::u8path(argv[2]),{},configuredLevel(),stats,{},v)?0:2;
        }
    } catch (const std::exception& e) { std::cerr<<"ZPAQ-fm: "<<e.what()<<"\n"; return 2; }
    panelMode=true;
    applyOptions();
    Panel p[2];
    p[0].cwd=p[1].cwd=fs::current_path();
    int a=0;
    loadPanelSort(p[0],"Left");loadPanelSort(p[1],"Right");
    scan(p[0]); scan(p[1]);
    initConsole();
    zfm::console::setProgressDesktop([&](int w,int h){drawDesktop(p[0],p[1],a,w,h,-1);});
    int pendingAction=0;
    std::string lastTitle;
    for(;;){
        auto title=pathText(p[a].cwd);
        for(auto& c:title)if(static_cast<unsigned char>(c)<32 || c==127)c='?';
        if(title!=lastTitle){
            std::cout<<"\x1b]0;"<<PRODUCT<<" ("<<SHORT_NAME<<") {"<<title<<"}\a";
            lastTitle=title;
        }
        auto ts=terminalSize();
        const int W=std::max(40,ts.first),H=std::max(16,ts.second),PW=leftWidth(W);
        // ScreenBuffer already compares visible cells. Building a signature
        // from every name in both panels made F5 scale with the file count.
        drawDesktop(p[0],p[1],a,W,H);
        zfm::console::paint()<<std::flush;
        try {
        int c=pendingAction?std::exchange(pendingAction,0):zfm::console::idleKey(3000);
        if(zfm::console::WheelEvent::isWheel(c)){
            const auto wheel=zfm::console::WheelEvent::decode(c);
            if(wheel.x<=W && wheel.y>=2 && wheel.y<=H-2){
                auto& hovered=p[wheel.x<=PW?0:1];
                hovered.view.wheel(hovered.cursor,hovered.items.size(),size_t(H-6),wheel.steps);
            }
            continue;
        }
        if(c==27 || c>=zfm::console::keyResize)continue;
        if(c>='1' && c<='9')c=zfm::console::keyF1+c-'1';
        else if(c=='0')c=zfm::console::keyF10;
        if(c>=zfm::console::keyMouse){
            const int v=c-zfm::console::keyMouse,x=v&4095,y=v>>12;
            if(y==1){
                const int category=menuCategoryAt(x,W);
                if(category>=0)pendingAction=topMenu(p[0],p[1],a,category);
                continue;
            }
            if(y==H){
                const int index=FunctionBar{W}.hit(x);
                if(index<0)continue;
                c=zfm::console::keyF1+index;
            }else{
                if(y<2 || y>=H-1)continue;
                a=x<=PW?0:1;
                auto& clicked=p[a];
                if(y>=4 && y<H-2){
                    const auto row=clicked.view.top+size_t(y-4);
                    if(row<clicked.items.size()){
                        clicked.cursor=row;
                        const auto& item=clicked.items[row];
                        if(!clicked.archive && !item.dir && isChecksumName(item.name))
                            checksumDialog(p[0],p[1],a,true);
                    }
                }
                continue;
            }
        }
        Panel& q=p[a],&o=p[1-a];
        if(c==zfm::console::keyAltH || c==zfm::console::keyAltV){
            checksumDialog(p[0],p[1],a,c==zfm::console::keyAltV);
            continue;
        }
        if(c==zfm::console::keyAltF1){a=0;selectPanelPath(p[0]);continue;}
        if(c==zfm::console::keyAltF2){a=1;selectPanelPath(p[1]);continue;}
        if(c==zfm::console::keyInsert){if(q.cursor<q.items.size()&&q.items[q.cursor].name!="..")q.items[q.cursor].marked=!q.items[q.cursor].marked;if(q.cursor+1<q.items.size())++q.cursor;continue;}
        if(c==zfm::console::keyShiftUp){if(q.cursor<q.items.size()&&q.items[q.cursor].name!="..")q.items[q.cursor].marked=true;if(q.cursor) --q.cursor;continue;}
        if(c==zfm::console::keyShiftDown){if(q.cursor<q.items.size()&&q.items[q.cursor].name!="..")q.items[q.cursor].marked=true;if(q.cursor+1<q.items.size())++q.cursor;continue;}
        if(c==1000+72||c==1000+'H') { if(q.cursor)q.cursor--; }
        else if(c==1000+80||c==1000+'P') { if(q.cursor+1<q.items.size())q.cursor++; }
        else if(c==zfm::console::keyPageUp){
            size_t page=static_cast<size_t>(H-6);
            q.cursor=q.cursor>page?q.cursor-page:0;
        }
        else if(c==zfm::console::keyPageDown&&!q.items.empty())
            q.cursor=std::min(q.items.size()-1,q.cursor+static_cast<size_t>(H-6));
        else if(c==1000+'G') q.cursor=0;
        else if(c==1000+'O' && !q.items.empty()) q.cursor=q.items.size()-1;
        else if(c=='\t') a=1-a;
        else if(c==8 && q.archive) { if(!q.archivePrefix.empty()){auto pos=q.archivePrefix.find_last_of('/',q.archivePrefix.size()-2);q.archivePrefix=pos==std::string::npos?std::string{}:q.archivePrefix.substr(0,pos+1);scan(q);}else{fs::path oldArchive=q.archivePath.filename();if(!o.archive || o.archivePath!=q.archivePath)zfm::archive::forget(q.archivePath);q.archive=false;q.cwd=q.archivePath.parent_path();q.archivePath.clear();scan(q);for(size_t i=0;i<q.items.size();++i)if(q.items[i].name==pathText(oldArchive)){q.cursor=i;break;}} }
        else if(c==' ') { if(q.cursor<q.items.size() && q.items[q.cursor].name!="..")q.items[q.cursor].marked=!q.items[q.cursor].marked; }
        else if(c==13 && q.cursor<q.items.size()) { auto n=q.items[q.cursor]; if(!q.archive&&!n.dir&&isChecksumName(n.name)){checksumDialog(p[0],p[1],a,true);} else if(q.archive&&n.name==".."){if(!q.archivePrefix.empty()){auto pos=q.archivePrefix.find_last_of('/',q.archivePrefix.size()-2);q.archivePrefix=pos==std::string::npos?std::string{}:q.archivePrefix.substr(0,pos+1);scan(q);}else{fs::path oldArchive=q.archivePath.filename();if(!o.archive || o.archivePath!=q.archivePath)zfm::archive::forget(q.archivePath);q.archive=false;q.cwd=q.archivePath.parent_path();q.archivePath.clear();scan(q);for(size_t i=0;i<q.items.size();++i)if(q.items[i].name==pathText(oldArchive)){q.cursor=i;break;}}} else if(q.archive&&n.dir){auto child=q;child.archivePrefix+=n.name+"/";scan(child);q=std::move(child);} else if(!q.archive&&n.dir){if(n.name==".."){fs::path oldDir=q.cwd.filename();q.cwd=q.cwd.parent_path();scan(q);for(size_t i=0;i<q.items.size();++i)if(q.items[i].name==pathText(oldDir)){q.cursor=i;break;}}else{q.cwd/=fs::u8path(n.name);scan(q);}} else if(!q.archive&&isArchiveName(n.name)){openArchive(q,n.name);} }
        else if(c==zfm::console::keyF1) help(p[0],p[1],a); else if(c=='a'||c=='A') about(); else if(c==1000+60) addArchive(p[0],p[1],a);
        else if(c==1000+61)viewEntry(q);
        else if(c==1000+62) { unpackSelection(q,o); }
        else if(c==1000+63) { auto m=marked(q); if(q.archive)extractPanel(q,o,true);else if(!m.empty())transfer(q,o,m,false); }
        else if(c==1000+64) { auto m=marked(q); if(!q.archive&&!m.empty())transfer(q,o,m,true); }
        else if(c==1000+65 || c==1000+66){
            bool leave=false;
            menuFileAction(p[0],p[1],a,c==1000+65?4:5,leave);
        }
        else if(c==1000+67) {pendingAction=topMenu(p[0],p[1],a);} else if(c==1000+68) {
            restoreConsole();break;
        }
        } catch(const std::exception& e) {

            errorMsg(russian()?"Ошибка операции":"Operation error",e.what());
        }
    }
    return 0;
} catch(const std::exception& e) {
    restoreConsole();
    std::cerr << "ZPAQ-fm: " << e.what() << '\n';
    return 2;
}
