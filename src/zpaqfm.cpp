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
#include <set>
#include <array>
#include <memory>
#include "../vendor/zpaq/libzpaq.h"
#include "console_gui.h"
#include "archive_engine.h"
#include "file_mask.h"
#include "theme.h"
#include "staging.h"
#include "hash_portable.h"
#ifdef _WIN32
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#endif
#ifdef _WIN32
#  include <conio.h>
#  include <windows.h>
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
static const char* VERSION = "1.0";
static const char* CLASSIC = "7.15";
static const char* FRANZ = "66.1";
struct Settings { std::string lang="ru"; std::string theme="norton"; std::string engine="classic"; std::map<std::string,std::string> plugin; };
static Settings gSettings;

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
static bool isChecksumName(const std::string& value){std::string lower=value;for(char& c:lower)c=(char)std::tolower((unsigned char)c);static const char* ext[]={".sfv",".md5",".sha",".sha1",".sha224",".sha256",".sha384",".sha512",".sha3-224",".sha3-256",".sha3-384",".sha3-512",".blake3"};for(auto e:ext){size_t n=std::strlen(e);if(lower.size()>n&&lower.compare(lower.size()-n,n,e)==0)return true;}return false;}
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
    std::ifstream input(path);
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
        if(!plugin && key=="language")gSettings.lang=value;
        else if(!plugin && key=="theme")gSettings.theme=value;
        else if(!plugin && key=="engine")gSettings.engine=value;
        else if(key=="Language"){
            if(value=="ru" || value=="RU" || value=="rus")gSettings.lang="ru";
            else if(value=="en" || value=="eng")gSettings.lang="en";
        }else if(key=="Engine")gSettings.engine=value;
        else if(key=="Color1" && value=="green")gSettings.theme="green";
        else if(!plugin || key=="CompressionLevel" || key=="ChecksumAlgorithm")
            gSettings.plugin[key]=value;
    }
}
static const std::vector<std::string> checksumAlgorithms={
    "CRC32","MD5","SHA1","SHA224","SHA256","SHA384","SHA512",
    "SHA3_224","SHA3_256","SHA3_384","SHA3_512","BLAKE3"
};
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
    for(const auto& dir:{profile.parent_path(),profile.parent_path().parent_path(),fs::current_path()})
        readIni(dir/"zpaq.ini",true);
    readIni(profile,false);
    gSettings.plugin["ChecksumAlgorithm"]=checksumAlgorithms[checksumIndex()];
    migrateFileColor();
    if(const char* v=std::getenv("ZPAQ_LANG"))gSettings.lang=v;
    if(const char* v=std::getenv("ZPAQ_THEME"))gSettings.theme=v;
    if(gSettings.engine!="franz")gSettings.engine="classic";
    gSettings.theme=palette().id;
}
static void saveSettings(){
    auto& settings=gSettings.plugin;
    settings["ChecksumAlgorithm"]=checksumAlgorithms[checksumIndex()];
    settings.try_emplace("CompressionLevel","3");
    settings.try_emplace("ChecksumSeparateFiles","0");
    settings.try_emplace("ChecksumSeparateDirectories","0");
    settings["ChecksumUTF8"]="1";
    settings.try_emplace("ChecksumUnix","0");
    for(auto key:{"PanelBackground","PanelForeground","BarBackground","BarForeground",
                  "HighlightBackground","HighlightForeground","DirectoryForeground",
                  "FileForeground","ArchiveForeground","ChecksumForeground","StatusForeground"})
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
static bool builtinAdd(const fs::path& archive,const fs::path& source){
    zfm::archive::setEngine(gSettings.engine);
    if(fs::is_regular_file(source)) return zfm::archive::add(archive,source,configuredLevel());
    if(!fs::is_directory(source)) return false;
    bool any=false;
    std::error_code ec;
    for(auto it=fs::recursive_directory_iterator(source,fs::directory_options::skip_permission_denied,ec);it!=fs::recursive_directory_iterator();it.increment(ec)){
        if(ec){ec.clear();continue;}
        if(!it->is_regular_file(ec)) continue;
        auto rel=fs::relative(it->path(),source.parent_path(),ec);
        if(ec) rel=it->path().filename();
        auto relText=rel.u8string();
        if(!zfm::archive::add(archive,it->path(),configuredLevel(),std::string(relText.begin(),relText.end()))) return false;
        any=true;
    }
    return any;
}
static bool builtinAddAs(const fs::path& archive,const fs::path& source,const std::string& name){zfm::archive::setEngine(gSettings.engine);return zfm::archive::add(archive,source,configuredLevel(),name);}
static std::string hashFile(const fs::path& p,bool sha256){std::ifstream f(p,std::ios::binary);if(!f)return {};f.exceptions(std::ios::badbit);char b[65536];libzpaq::SHA1 h1;libzpaq::SHA256 h2;while(f){f.read(b,sizeof b);std::streamsize n=f.gcount();if(n>0){if(sha256){for(std::streamsize i=0;i<n;++i)h2.put((unsigned char)b[i]);}else h1.write(b,n);}}const char* r=sha256?h2.result():h1.result();int count=sha256?32:20;static const char* hex="0123456789abcdef";std::string out;for(int i=0;i<count;++i){unsigned char c=(unsigned char)r[i];out+=hex[c>>4];out+=hex[c&15];}return out;}
static uint32_t crc32File(const fs::path& p){std::ifstream f(p,std::ios::binary);if(!f)throw std::runtime_error("Cannot read input file");f.exceptions(std::ios::badbit);uint32_t table[256];for(uint32_t i=0;i<256;++i){uint32_t c=i;for(int j=0;j<8;++j)c=(c&1)?0xEDB88320u^(c>>1):c>>1;table[i]=c;}uint32_t c=0xFFFFFFFFu;char b[65536];while(f){f.read(b,sizeof b);for(std::streamsize i=0;i<f.gcount();++i)c=table[(c^(unsigned char)b[i])&255]^(c>>8);}return c^0xFFFFFFFFu;}
struct Sha224Ctx{uint32_t h[8]={0xc1059ed8,0x367cd507,0x3070dd17,0xf70e5939,0xffc00b31,0x68581511,0x64f98fa7,0xbefa4fa4};uint64_t bits=0;std::vector<unsigned char>b;static uint32_t R(uint32_t x,int n){return(x>>n)|(x<<(32-n));}void block(const unsigned char*p){static const uint32_t k[64]={0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};uint32_t w[64];for(int i=0;i<16;++i)w[i]=(uint32_t(p[i*4])<<24)|(uint32_t(p[i*4+1])<<16)|(uint32_t(p[i*4+2])<<8)|p[i*4+3];for(int i=16;i<64;++i){uint32_t s0=R(w[i-15],7)^R(w[i-15],18)^(w[i-15]>>3),s1=R(w[i-2],17)^R(w[i-2],19)^(w[i-2]>>10);w[i]=w[i-16]+s0+w[i-7]+s1;}uint32_t a=h[0],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],hh=h[7],bb=h[1];for(int i=0;i<64;++i){uint32_t S1=R(e,6)^R(e,11)^R(e,25),ch=(e&f)^(~e&g),t1=hh+S1+ch+k[i]+w[i],S0=R(a,2)^R(a,13)^R(a,22),maj=(a&bb)^(a&c)^(bb&c),t2=S0+maj;hh=g;g=f;f=e;e=d+t1;d=c;c=bb;bb=a;a=t1+t2;}h[0]+=a;h[1]+=bb;h[2]+=c;h[3]+=d;h[4]+=e;h[5]+=f;h[6]+=g;h[7]+=hh;}void update(const unsigned char*p,size_t n){bits+=n*8;while(n){size_t take=std::min(n,64-b.size());b.insert(b.end(),p,p+take);p+=take;n-=take;if(b.size()==64){block(b.data());b.clear();}}}std::string finish(){b.push_back(0x80);while(b.size()!=56){if(b.size()==64){block(b.data());b.clear();}b.push_back(0);}for(int i=7;i>=0;--i)b.push_back((unsigned char)(bits>>(i*8)));block(b.data());static const char*x="0123456789abcdef";std::string o;for(int i=0;i<7;++i)for(int j=3;j>=0;--j){unsigned char c=(h[i]>>(j*8));o+=x[c>>4];o+=x[c&15];}return o;}};
struct Sha3_224Ctx{uint64_t a[25]{};size_t pos=0;static uint64_t R(uint64_t x,int n){return(x<<n)|(x>>(64-n));}void perm(){static const uint64_t rc[24]={1,0x8082,0x800000000000808aULL,0x8000000080008000ULL,0x808b,0x80000001ULL,0x8000000080008081ULL,0x8000000000008009ULL,0x8a,0x88,0x80008009ULL,0x8000000aULL,0x8000808bULL,0x800000000000008bULL,0x8000000000008089ULL,0x8000000000008003ULL,0x8000000000008002ULL,0x8000000000000080ULL,0x800a,0x800000008000000aULL,0x8000000080008081ULL,0x8000000000008080ULL,0x80000001ULL,0x8000000080008008ULL};static const int rot[25]={0,1,62,28,27,36,44,6,55,20,3,10,43,25,39,41,45,15,21,8,18,2,61,56,14};for(int r=0;r<24;++r){uint64_t c[5],d[5],b[25];for(int x=0;x<5;++x)c[x]=a[x]^a[x+5]^a[x+10]^a[x+15]^a[x+20];for(int x=0;x<5;++x)d[x]=c[(x+4)%5]^R(c[(x+1)%5],1);for(int y=0;y<5;++y)for(int x=0;x<5;++x)a[x+5*y]^=d[x];for(int y=0;y<5;++y)for(int x=0;x<5;++x)b[y+5*((2*x+3*y)%5)]=R(a[x+5*y],rot[x+5*y]);for(int y=0;y<5;++y)for(int x=0;x<5;++x)a[x+5*y]=b[x+5*y]^((~b[(x+1)%5+5*y])&b[(x+2)%5+5*y]);a[0]^=rc[r];}}void update(const unsigned char*p,size_t n){const size_t rate=144;while(n){size_t take=std::min(n,rate-pos);for(size_t i=0;i<take;++i)a[(pos+i)/8]^=uint64_t(p[i])<<((pos+i)%8*8);pos+=take;p+=take;n-=take;if(pos==rate){perm();pos=0;}}}std::string finish(){const size_t rate=144;a[pos/8]^=uint64_t(0x06)<<((pos%8)*8);a[(rate-1)/8]^=uint64_t(0x80)<<(((rate-1)%8)*8);perm();static const char*x="0123456789abcdef";std::string o;for(int i=0;i<28;++i){unsigned char c=(unsigned char)(a[i/8]>>((i%8)*8));o+=x[c>>4];o+=x[c&15];}return o;}};
static inline uint32_t b3rotr(uint32_t x,int n){return(x>>n)|(x<<(32-n));}
static void b3g(uint32_t*v,int a,int b,int c,int d,uint32_t x,uint32_t y){v[a]=v[a]+v[b]+x;v[d]=b3rotr(v[d]^v[a],16);v[c]+=v[d];v[b]=b3rotr(v[b]^v[c],12);v[a]=v[a]+v[b]+y;v[d]=b3rotr(v[d]^v[a],8);v[c]+=v[d];v[b]=b3rotr(v[b]^v[c],7);}
static std::array<uint32_t,16> b3compress(const std::array<uint32_t,8>&cv,const std::array<uint32_t,16>&m,uint64_t counter,uint32_t len,uint32_t flags){static const uint32_t iv[8]={0x6A09E667,0xBB67AE85,0x3C6EF372,0xA54FF53A,0x510E527F,0x9B05688C,0x1F83D9AB,0x5BE0CD19};static const int p[7][16]={{0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15},{2,6,3,10,7,0,4,13,1,11,12,5,9,14,15,8},{3,4,10,12,13,2,7,14,6,5,9,0,11,15,8,1},{10,7,12,9,14,3,13,15,4,0,11,2,5,8,1,6},{12,13,9,11,15,10,14,8,7,2,5,3,0,1,6,4},{9,14,11,5,8,12,15,1,13,3,0,10,2,6,4,7},{11,15,5,0,1,9,8,6,14,10,2,12,3,4,7,13}};std::array<uint32_t,16>v;for(int i=0;i<8;++i)v[i]=cv[i];for(int i=0;i<4;++i)v[i+8]=iv[i];v[12]=(uint32_t)counter;v[13]=(uint32_t)(counter>>32);v[14]=len;v[15]=flags;for(int r=0;r<7;++r){auto&s=p[r];b3g(v.data(),0,4,8,12,m[s[0]],m[s[1]]);b3g(v.data(),1,5,9,13,m[s[2]],m[s[3]]);b3g(v.data(),2,6,10,14,m[s[4]],m[s[5]]);b3g(v.data(),3,7,11,15,m[s[6]],m[s[7]]);b3g(v.data(),0,5,10,15,m[s[8]],m[s[9]]);b3g(v.data(),1,6,11,12,m[s[10]],m[s[11]]);b3g(v.data(),2,7,8,13,m[s[12]],m[s[13]]);b3g(v.data(),3,4,9,14,m[s[14]],m[s[15]]);}for(int i=0;i<8;++i){v[i]^=v[i+8];v[i+8]^=cv[i];}return v;}
struct B3Output{std::array<uint32_t,8> cv;std::array<uint32_t,16> block;uint64_t counter;uint32_t len,flags;};
static std::array<uint32_t,8> b3chunk(const std::vector<unsigned char>&d,size_t off,size_t n,uint64_t no,B3Output*last){std::array<uint32_t,8>cv={0x6A09E667,0xBB67AE85,0x3C6EF372,0xA54FF53A,0x510E527F,0x9B05688C,0x1F83D9AB,0x5BE0CD19};size_t blocks=(n+63)/64;if(!blocks)blocks=1;for(size_t bi=0;bi<blocks;++bi){size_t take=std::min<size_t>(64,n-bi*64);std::array<uint32_t,16>m{};for(size_t j=0;j<take;++j)m[j/4]|=uint32_t(d[off+bi*64+j])<<((j%4)*8);uint32_t fl=(bi==0?1:0)|(bi+1==blocks?2:0);if(bi+1==blocks&&last)*last={cv,m,no,(uint32_t)take,fl};auto out=b3compress(cv,m,no,(uint32_t)take,fl);for(int i=0;i<8;++i)cv[i]=out[i];}return cv;}
static std::string blake3File(const fs::path&p){std::ifstream f(p,std::ios::binary);if(!f)return {};std::vector<unsigned char>d((std::istreambuf_iterator<char>(f)),{});size_t chunks=(d.size()+1023)/1024;if(!chunks)chunks=1;std::vector<std::array<uint32_t,8>>cvs;B3Output single{};for(size_t i=0;i<chunks;++i)cvs.push_back(b3chunk(d,i*1024,std::min<size_t>(1024,d.size()>i*1024?d.size()-i*1024:0),i,chunks==1?&single:nullptr));B3Output root{};while(cvs.size()>1){std::vector<std::array<uint32_t,8>>next;for(size_t i=0;i<cvs.size();i+=2){if(i+1==cvs.size()){next.push_back(cvs[i]);continue;}std::array<uint32_t,16>m{};for(int j=0;j<8;++j){m[j]=cvs[i][j];m[j+8]=cvs[i+1][j];}B3Output po{{0x6A09E667,0xBB67AE85,0x3C6EF372,0xA54FF53A,0x510E527F,0x9B05688C,0x1F83D9AB,0x5BE0CD19},m,0,64,4};if(cvs.size()==2)root=po;auto o=b3compress(po.cv,po.block,0,64,4);std::array<uint32_t,8>cv{};for(int j=0;j<8;++j)cv[j]=o[j];next.push_back(cv);}cvs.swap(next);}if(chunks==1)root=single;auto o=b3compress(root.cv,root.block,root.counter,root.len,root.flags|8);static const char*x="0123456789abcdef";std::string s;for(int i=0;i<8;++i)for(int j=0;j<4;++j){unsigned char c=o[i]>>(j*8);s+=x[c>>4];s+=x[c&15];}return s;}
static std::string checksumFile(const fs::path& p,std::string alg){for(char& c:alg)c=(char)std::toupper((unsigned char)c);if(alg=="CRC32") {std::ostringstream o;o<<std::hex<<std::setfill('0')<<std::setw(8)<<crc32File(p);return o.str();}
    if(alg=="SHA224"){Sha224Ctx h;std::ifstream f(p,std::ios::binary);if(!f)throw std::runtime_error("Cannot read input file");f.exceptions(std::ios::badbit);char b[65536];while(f){f.read(b,sizeof b);if(f.gcount()>0)h.update((unsigned char*)b,(size_t)f.gcount());}return h.finish();}
    if(alg=="SHA3_224"){Sha3_224Ctx h;std::ifstream f(p,std::ios::binary);if(!f)throw std::runtime_error("Cannot read input file");f.exceptions(std::ios::badbit);char b[65536];while(f){f.read(b,sizeof b);if(f.gcount()>0)h.update((unsigned char*)b,(size_t)f.gcount());}return h.finish();}
    if(alg=="BLAKE3")return blake3File(p);
#ifdef _WIN32
    std::wstring name;if(alg=="MD5")name=L"MD5";else if(alg=="SHA1")name=L"SHA1";else if(alg=="SHA224")name=L"SHA224";else if(alg=="SHA256")name=L"SHA256";else if(alg=="SHA384")name=L"SHA384";else if(alg=="SHA512")name=L"SHA512";else if(alg=="SHA3_224")name=L"SHA3-224";else if(alg=="SHA3_256")name=L"SHA3-256";else if(alg=="SHA3_384")name=L"SHA3-384";else if(alg=="SHA3_512")name=L"SHA3-512";else return {};
    BCRYPT_ALG_HANDLE h=nullptr; if(BCryptOpenAlgorithmProvider(&h,name.c_str(),nullptr,0)!=0)return {};BCRYPT_HASH_HANDLE hh=nullptr;DWORD obj=0,got=0;BCryptGetProperty(h,BCRYPT_OBJECT_LENGTH,(PUCHAR)&obj,sizeof obj,&got,0);std::vector<UCHAR> mem(obj);if(BCryptCreateHash(h,&hh,mem.data(),obj,nullptr,0,0)!=0){BCryptCloseAlgorithmProvider(h,0);return {};}std::ifstream f(p,std::ios::binary);if(!f){BCryptDestroyHash(hh);BCryptCloseAlgorithmProvider(h,0);return {};}char b[65536];while(f){f.read(b,sizeof b);if(f.gcount()>0&&BCryptHashData(hh,(PUCHAR)b,(ULONG)f.gcount(),0)!=0){BCryptDestroyHash(hh);BCryptCloseAlgorithmProvider(h,0);return {};}}if(f.bad()){BCryptDestroyHash(hh);BCryptCloseAlgorithmProvider(h,0);return {};}DWORD len=0;BCryptGetProperty(h,BCRYPT_HASH_LENGTH,(PUCHAR)&len,sizeof len,&got,0);std::vector<UCHAR> out(len);if(BCryptFinishHash(hh,out.data(),len,0)!=0)out.clear();BCryptDestroyHash(hh);BCryptCloseAlgorithmProvider(h,0);static const char* hex="0123456789abcdef";std::string s;for(auto c:out){s+=hex[c>>4];s+=hex[c&15];}return s;
#else
    if(alg=="SHA1")return hashFile(p,false);if(alg=="SHA256")return hashFile(p,true);return zfm::hash::portable(p,alg);
#endif
}
static std::vector<fs::path> checksumFiles(const std::vector<fs::path>& roots,bool recursive,const fs::path& excluded={}){
    std::vector<fs::path> out; std::error_code ec;
    fs::path excludedAbs=excluded.empty()?fs::path():fs::absolute(excluded,ec);
    auto add=[&](const fs::path& p){
        std::error_code x; if(!fs::is_regular_file(p,x))return;
        if(!excludedAbs.empty() && fs::equivalent(fs::absolute(p,x),excludedAbs,x))return;
        out.push_back(p);
    };
    for(auto& r:roots){
        if(fs::is_regular_file(r,ec)) add(r);
        else if(fs::is_directory(r,ec)){
            if(recursive){for(auto it=fs::recursive_directory_iterator(r,fs::directory_options::skip_permission_denied,ec);it!=fs::recursive_directory_iterator();it.increment(ec)){if(ec){ec.clear();continue;}add(it->path());}}
            else for(auto it=fs::directory_iterator(r,fs::directory_options::skip_permission_denied,ec);it!=fs::directory_iterator();it.increment(ec)){if(ec){ec.clear();continue;}add(it->path());}
        }
    }
    return out;
}
static std::string checksumExt(const std::string& a){std::string x=a;for(char&c:x)c=(char)std::toupper((unsigned char)c);if(x=="CRC32")return ".sfv";for(char& c:x)c=c=='_'?'-':char(std::tolower(static_cast<unsigned char>(c)));return "."+x;}
static bool showProgress(const std::string& title,const std::string& detail,
                         size_t current,size_t total,const std::string& background,bool animated=false){
    return zfm::console::progress(title,detail,current,total,background,russian()?"Отмена":"Cancel",animated);
}
static bool createChecksums(const std::vector<fs::path>& roots,const fs::path& output,
                            const std::string& alg,bool recursive,bool separate,bool unixFormat,
                            bool perDirectory=false,bool* cancelled=nullptr){
    const auto files=checksumFiles(roots,recursive,separate||perDirectory?fs::path():output);
    if(!separate && !perDirectory && fs::is_symlink(output))return false;
    const auto ext=checksumExt(alg);
    std::map<fs::path,std::vector<const fs::path*>> groups;
    size_t total=0,done=0;
    for(const auto& file:files){
        auto target=output;
        if(separate){target=file;target+=ext;}
        else if(perDirectory){
            target=file.parent_path()/("Checksums"+ext);
            std::error_code ec;
            if(file==target || fs::equivalent(file,target,ec))continue;
        }
        groups[target].push_back(&file);
        ++total;
    }
    if(!total)return false;
    if(separate || perDirectory || cancelled){
        size_t existing=0;
        for(const auto& group:groups){
            std::error_code ec;
            const auto status=fs::symlink_status(group.first,ec);
            if(ec && ec!=std::errc::no_such_file_or_directory)return false;
            if(!fs::exists(status))continue;
            if(!fs::is_regular_file(status))return false;
            ++existing;
        }
        if(existing && !zfm::console::confirm(russian()?"Контрольные суммы":"Checksums",
            (russian()?"Заменить существующие файлы: ":"Replace existing files: ")+std::to_string(existing)+"?",
            russian()?"Да":"Yes",russian()?"Нет":"No")){
            if(cancelled)*cancelled=true;
            return false;
        }
    }
    const auto title=russian()?"Создание контрольных сумм":"Creating checksums";
    const auto nl=unixFormat?"\n":"\r\n";
    for(const auto& group:groups){
        const auto& target=group.first;
        auto base=target.parent_path();
        if(base.empty())base=fs::current_path();
        zfm::StagingDirectory stage(target);
        auto temporary=stage.path()/"manifest";
        std::ofstream out;
        for(const auto* file:group.second){
            if(!showProgress(title,pathText(file->filename()),done,total,themePanel())){
                if(cancelled)*cancelled=true;
                return false;
            }
            std::error_code ec;
            auto rel=separate||perDirectory?file->filename():fs::relative(*file,base,ec);
            if(ec)rel=file->filename();
            const auto sum=checksumFile(*file,alg);
            if(sum.empty())return false;
            if(!out.is_open())out.open(temporary,std::ios::binary);
            if(!(out<<sum<<"  *"<<(unixFormat?rel.generic_u8string():pathText(rel))<<nl))return false;
            ++done;
        }
        out.close();
        if(!out)return false;
        fs::rename(temporary,target);
    }
    showProgress(title,russian()?"Готово":"Done",total,total,themePanel());
    return true;
}

static std::string verifyChecksums(const fs::path& manifest,bool* passed=nullptr){
    if(passed)*passed=false;
    std::ifstream f(manifest);if(!f)return "MISSING manifest\n";
    std::string ext=manifest.extension().string();std::transform(ext.begin(),ext.end(),ext.begin(),[](unsigned char c){return (char)std::tolower(c);});
    std::string alg="SHA256";if(ext==".sfv")alg="CRC32";else if(ext==".md5")alg="MD5";else if(ext==".sha1")alg="SHA1";else if(ext==".sha224")alg="SHA224";else if(ext==".sha256")alg="SHA256";else if(ext==".sha384")alg="SHA384";else if(ext==".sha512")alg="SHA512";else if(ext==".sha3-224")alg="SHA3_224";else if(ext==".sha3-256")alg="SHA3_256";else if(ext==".sha3-384")alg="SHA3_384";else if(ext==".sha3-512")alg="SHA3_512";else if(ext==".blake3")alg="BLAKE3";
    std::string line,out;int ok=0,bad=0,missing=0;
    size_t number=0;
    while(std::getline(f,line)){
        ++number;
        if(!line.empty() && line.back()=='\r')line.pop_back();
        if(number==1 && line.compare(0,3,"\xef\xbb\xbf")==0)line.erase(0,3);
        auto invalid=[&]{++bad;out+="ERROR   "+std::to_string(number)+"\n";};

        size_t begin=line.find_first_not_of(" \t"); if(begin==std::string::npos)continue; line.erase(0,begin);
        if(line.empty()||line[0]=='#'||line[0]==';')continue;
        std::string sum,path;
        // BSD format: SHA1 (file name) = digest
        size_t open=line.find(" ("); size_t close=(open==std::string::npos)?std::string::npos:line.find(") =",open+2);
        if(open!=std::string::npos&&close!=std::string::npos){
            path=line.substr(open+2,close-(open+2)); size_t eq=line.find_first_not_of(" \t",close+3); if(eq==std::string::npos){invalid();continue;} sum=line.substr(eq);
            std::string prefix=line.substr(0,open); std::transform(prefix.begin(),prefix.end(),prefix.begin(),[](unsigned char c){return (char)std::toupper(c);});
            prefix.erase(std::remove(prefix.begin(),prefix.end(),'-'),prefix.end());
            if((ext==".sha"||ext==".txt")&&prefix.find("SHA")!=std::string::npos)alg=prefix;
        } else {
            const size_t split=line.find_first_of(" \t"); if(split==std::string::npos){invalid();continue;}
            sum=line.substr(0,split); path=line.substr(split); size_t first=path.find_first_not_of(" \t"); if(first==std::string::npos){invalid();continue;} path.erase(0,first); if(!path.empty()&&(path.front()=='*'||path.front()==' '))path.erase(0,1);
        }
        while(!path.empty()&&(path.back()=='\r'||path.back()=='\n'))path.pop_back();
        if(path.empty()||sum.empty()){invalid();continue;}
        std::transform(sum.begin(),sum.end(),sum.begin(),[](unsigned char c){return (char)std::tolower(c);});
        std::replace(path.begin(),path.end(),'\\','/');
        fs::path p=manifest.parent_path()/fs::u8path(path);
        if(!fs::is_regular_file(p)){++missing;out+="MISSING "+path+"\n";continue;}
        auto got=checksumFile(p,alg);
        if(got==sum){++ok;out+="OK      "+path+"\n";}else{++bad;out+="BAD     "+path+"\n";}
    }
    if(passed)*passed=ok>0 && !bad && !missing && !f.bad();
    out+="\nOK="+std::to_string(ok)+" BAD="+std::to_string(bad)+" MISSING="+std::to_string(missing)+"\n";return out;
}
static std::string capabilities(){return "embedded libzpaq 7.15\nclassic compression levels 0..5; modern levels 0..6\nlist, add/update, extract, test, history, rollback, repair\nchecksums: CRC32, MD5, SHA1, SHA224, SHA256, SHA384, SHA512, SHA3-224/256/384/512, BLAKE3\nrecursive selection, separate manifests, UTF-8 names and Unix line endings\nexternal archiver processes: disabled\n";}
static void pauseMsg(const std::string&); static std::string dialogForm(const std::string&,const std::string&,const std::string& initial={});
static int key();
static void scan(Panel&);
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
static void help(){
    const std::string text=russian()?
        "ОСНОВНЫЕ КЛАВИШИ\nTab        перейти между панелями\nEnter      открыть файл, каталог или архив\nBackspace  вернуться на уровень выше\nInsert     отметить файл или каталог\nShift+↑/↓  отметить и переместить курсор\n\nФАЙЛОВЫЕ ОПЕРАЦИИ\nF2         добавить в архив\nF3         просмотр файла или сведения об архиве\nF4         распаковать архив\nF5         копировать или извлечь выделенное\nF6         переместить в соседнюю панель\nF7         создать каталог\nF8         удалить выбранные элементы\n\nМЕНЮ И ВЫХОД\nF9         открыть меню под активным пунктом\nAlt+F1/F2  выбрать путь для левой или правой панели\nEsc        закрыть меню или диалог\nF10        выйти из программы\n\nВ меню можно использовать мышь. Навигация циклическая."
        :
        "MAIN KEYS\nTab        switch panels\nEnter      open a file, directory or archive\nBackspace  go to the parent level\nInsert     mark a file or directory\nShift+Up/Down mark and move the cursor\n\nFILE OPERATIONS\nF2         add to archive\nF3         view a file or archive information\nF4         extract an archive\nF5         copy or extract selection\nF6         move to the other panel\nF7         create a directory\nF8         delete selected items\n\nMENUS AND EXIT\nF9         open the menu under the active heading\nAlt+F1/F2  choose a path for the left or right panel\nEsc        close a menu or dialog\nF10        exit the program\n\nMenus also support the mouse. Navigation wraps around.";
    zfm::console::viewer(std::string(PRODUCT)+(russian()?" — Справка":" — Help"),text,themeBg());
}
static int key(){return zfm::console::readKey();}
static void scan(Panel& p) {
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
        if(!filter.empty()&&name.find(filter)==std::string::npos)continue;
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

// Draw the complete outline after the contents. Neither panel selection nor
// the last file's color can supply the attributes of any side of the frame.
static void panelFrame(int x,int width,int height,const std::string& base,const std::string& title){
    auto& out=zfm::console::paint();
    const auto frame="\x1b[0m"+base+panelBorderColor();
    const int right=x+width-1,bottom=height-1;
    const auto rule=repeatGlyph("─",width-2);
    out<<ansiAt(2,x)<<frame<<"┌"<<rule<<"┐";
    for(int y=3;y<bottom;++y)
        out<<ansiAt(y,x)<<"│"<<ansiAt(y,right)<<"│";
    out<<ansiAt(bottom,x)<<"└"<<rule<<"┘";
    out<<ansiAt(2,x+2)<<"\x1b[0m"<<base<<utf8Trim(title,width-5,true)<<" "<<"\x1b[0m";
}

static size_t firstVisible(const Panel& p,int rows){
    return rows>0 && p.cursor>=size_t(rows)?p.cursor-size_t(rows)+1:0;
}
static void panel(const Panel& p, int x, int width, int height, bool active) {
    auto& out=zfm::console::paint();
    const std::string base=themePanel();
    const std::string nameHeader=russian()?"Имя":"Name", sizeHeader=russian()?"Размер":"Size";
    bool brief=gSettings.plugin["PanelFormat"]=="brief";
    const auto& scheme=palette();
    const auto markedStyle=panelStyle(scheme.marked);
    const auto directoryStyle=panelStyle(colorSetting("DirectoryForeground","bright-white"));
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
    panelFrame(x,width,height,base,std::string(p.archive?" ZPAQ ":" ")+pathText(p.cwd));
}
static bool ensureDirectory(const fs::path& directory);
struct ConflictResult { int action=3; fs::path target; };
static ConflictResult resolveConflict(const std::string& operation,const fs::path& existing);
static std::vector<std::string> marked(const Panel& p) { std::vector<std::string> r; for(auto const& i:p.items) if(i.marked&&i.name!="..") r.push_back(i.name); if(r.empty()&&p.cursor<p.items.size()&&p.items[p.cursor].name!="..") r.push_back(p.items[p.cursor].name); return r; }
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
        if(fs::exists(target)){std::vector<std::string> existing;if(!fs::is_regular_file(target)||!builtinList(target,existing)||existing.empty())throw std::runtime_error(russian()?"Неверный архив":"Invalid archive");
            std::vector<std::string> choices=russian()?std::vector<std::string>{"Добавить в существующий","Выбрать другой файл","Отмена"}:std::vector<std::string>{"Add to existing","Choose another file","Cancel"};
            int action=zfm::console::select(russian()?"Архив уже существует":"Archive already exists",choices,themePanel(),0);if(action<0||action==2)return;
            if(action==1){std::string replacement=dialogForm(russian()?"Добавить в архив":"Add to archive",russian()?"Имя нового архива":"New archive name",pathText(target));if(replacement.empty())return;target=source.cwd/fs::u8path(replacement);if(!target.has_extension())target+=".zpaq";if(fs::exists(target)){errorMsg(russian()?"Ошибка":"Error",russian()?"Архив с таким именем уже существует":"An archive with this name already exists");return;}}
        }
        struct SourceItem{fs::path path;std::string name;};std::vector<SourceItem> files;
        for(const auto& name:names){fs::path root=source.cwd/fs::u8path(name);if(fs::exists(target)&&fs::equivalent(root,target))throw std::runtime_error((russian()?"Недопустимый источник: ":"Invalid source: ")+name);if(fs::is_regular_file(root)){files.push_back({root,name});continue;}if(fs::is_directory(root)){std::error_code ec;for(auto it=fs::recursive_directory_iterator(root,ec);it!=fs::recursive_directory_iterator();it.increment(ec)){if(ec)break;if(it->is_regular_file(ec)){auto rel=fs::relative(it->path(),source.cwd,ec);auto relText=rel.u8string();files.push_back({it->path(),std::string(relText.begin(),relText.end())});}}}}
        if(files.empty())throw std::runtime_error(russian()?"В выбранных каталогах нет файлов":"Selected directories contain no files");
        size_t done=0; for(const auto& item:files){if(!showProgress(russian()?"Добавление в архив":"Adding to archive",item.name,done,files.size(),themePanel()))return;if(!builtinAddAs(target,item.path,item.name))throw std::runtime_error((russian()?"Ошибка добавления: ":"Could not add: ")+item.name);++done;} showProgress(russian()?"Добавление в архив":"Adding to archive",russian()?"Готово":"Done",files.size(),files.size(),themePanel());
        scan(left);scan(right);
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

static void drawDesktop(const Panel&,const Panel&,int,int,int,int);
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
    const std::string prefix=copy?q.archivePrefix:std::string{};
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
        if(!showProgress(title,label,0,1,themePanel(),true))return;
        runExtraction([&](auto stop){
            return zfm::archive::extractSelected(q.archivePath,dest,selected,prefix,stop);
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
        if(!showProgress(russian()?"Распаковка":"Extracting",name,done,names.size(),themePanel(),true))return;
        fs::path archive=q.cwd/fs::u8path(name);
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

static void refreshLocalPanel(Panel& p){
    // Preserve marks and cursor by name across resorting and insertion.
    if(p.archive) return;
    const auto current = p.cursor < p.items.size() ? p.items[p.cursor].name : std::string{};
    std::set<std::string> selected;
    for(const auto& item : p.items)
        if(item.marked) selected.insert(item.name);
    scan(p);
    for(size_t i=0; i<p.items.size(); ++i){
        auto& item = p.items[i];
        if(item.name == current) p.cursor = i;
        item.marked = selected.count(item.name) != 0;
    }
}

static void checksumDialog(Panel& left,Panel& right,int active,bool verify){
    Panel& q=active==0?left:right;
    if(verify){
        std::string manifest;
        if(q.cursor<q.items.size()&&!q.items[q.cursor].dir&&isChecksumName(q.items[q.cursor].name))manifest=pathText(q.cwd/fs::u8path(q.items[q.cursor].name));
        else manifest=dialogForm(russian()?"Проверка контрольных сумм":"Verify checksums",russian()?"Файл манифеста":"Manifest file");
        if(manifest.empty()) return;
        const std::string result=verifyChecksums(fs::u8path(manifest));
        zfm::console::viewer(russian()?"Результаты проверки":"Verification results",result,themeBg());
        return;
    }
    auto& settings=gSettings.plugin;
    auto redraw=[&]{
        const auto [width,height]=terminalSize();
        drawDesktop(left,right,active,width,height,-1);
    };
    const auto choice=zfm::console::checksumDialog(checksumAlgorithms,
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
        output=fs::u8path(path);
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
    size_t done=0;
    for(const auto& name:names){
        const auto source=q.cwd/fs::u8path(name);
        auto dst=target/fs::u8path(name);
        if(!move && !showProgress(title,name,done,names.size(),themePanel()))return false;
        ++done;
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
        std::error_code ec;
        if(move)fs::rename(source,dst,ec);
        else fs::copy(source,dst,fs::copy_options::recursive|fs::copy_options::overwrite_existing|
                      fs::copy_options::copy_symlinks,ec);
        if(ec){errorMsg(title,ec.message());return false;}
    }
    return true;
}
static void transfer(Panel& q,Panel& other,const std::vector<std::string>& names,bool move){
    if(names.empty() || q.archive)return;
    const bool completed=transferItems(q,other,names,move);
    if(move || q.cwd==other.cwd)refreshLocalPanel(q);
    refreshLocalPanel(other);
    if(completed && move)for(auto& item:q.items)item.marked=false;
}

static void menuFileAction(Panel& left,Panel& right,int active,size_t item,bool& leave){
    Panel& q=active==0?left:right; Panel& o=active==0?right:left; auto names=marked(q);
    if(item==0){
        if(q.archive||names.empty()||q.cursor>=q.items.size()||q.items[q.cursor].dir)return;
        viewFile(q.cwd/fs::u8path(names.front())); return;
    }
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
        std::string n=dialogForm(russian()?"Создание каталога":"Create directory",russian()?"Имя каталога":"Directory name"); if(n.empty())return; fs::path target=q.cwd/fs::u8path(n);if(fs::exists(target)){auto r=resolveConflict(russian()?"Создание каталога":"Create directory",target);if(r.action==0&&fs::is_directory(target)){scan(q);return;}if(r.action!=2)return;target=r.target;} if(!ensureDirectory(target))return;scan(q);return;
    }
    if(item==5){
        if(names.empty())return;
        if(q.archive){errorMsg(russian()?"Ошибка операции":"Operation error",russian()?"Удаление внутри архива недоступно":"Delete inside an archive is unavailable");return;}
        std::string prompt=(russian()?"Удалить элементов: ":"Delete items: ")+std::to_string(names.size()); if(gSettings.plugin["ConfirmDelete"]!="0" && !confirmDialog(russian()?"Удаление":"Delete",prompt))return;
        for(const auto& n:names){std::error_code ec;fs::remove_all(q.cwd/fs::u8path(n),ec);if(ec){errorMsg(russian()?"Ошибка удаления":"Delete error",ec.message());break;}} refreshLocalPanel(q);refreshLocalPanel(o); return;
    }
    if(item==7){unpackSelection(q,o);return;}
    if(item==9){leave=true;return;}
}

static void configurationDialog(Panel& left,Panel& right,int active,int initialChoice=-1){
    int selected=0;
    const bool oneShot=initialChoice>=0;
    for(;;){
        std::vector<std::string> items=russian()?std::vector<std::string>{"Движок упаковки...","Цветовая схема...","Язык интерфейса...","Уровень сжатия...","Алгоритм контрольных сумм...","Подтверждение удаления...","О программе...","Сохранить настройки","Закрыть"}:std::vector<std::string>{"Packing engine...","Color scheme...","Interface language...","Compression level...","Checksum algorithm...","Delete confirmation...","About...","Save settings","Close"};
        int choice=oneShot?initialChoice:zfm::console::select(russian()?"Конфигурация ZPAQ-fm":"ZPAQ-fm configuration",items,themePanel(),std::min(selected,(int)items.size()-1));
        if(choice<0||choice==8)break;
        selected=choice;
        if(choice==0){
            int n=zfm::console::horizontalPair(russian()?"Движок упаковки":"Packing engine",
                "ZPAQ 7.15","zpaqfranz 66.1",gSettings.engine=="franz"?1:0);
            if(n>=0)gSettings.engine=n==0?"classic":"franz";
        }
        else if(choice==1){
            std::vector<std::string> themes;
            for(const auto& scheme:zfm::palettes)themes.emplace_back(scheme.name);
            const int n=zfm::console::select(russian()?"Цветовая схема":"Color scheme",themes,themePanel(),zfm::paletteIndex(gSettings.theme));
            if(n>=0)gSettings.theme=zfm::palettes[n].id;
        }
        else if(choice==2){std::vector<std::string> langs={"Русский","English"};int n=zfm::console::select("Language / Язык",langs,themePanel(),russian()?0:1);if(n>=0)gSettings.lang=n==0?"ru":"en";}
        else if(choice==3){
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
                russian()?"Описание метода":"Method description",levels,configuredLevel(),[&]{
                    const auto [width,height]=terminalSize();
                    drawDesktop(left,right,active,width,height,-1);
                });
            if(n>=0)gSettings.plugin["CompressionLevel"]=std::to_string(n);
        }
        else if(choice==4){
            int n=zfm::console::select(russian()?"Алгоритм контрольных сумм":"Checksum algorithm",
                                       checksumAlgorithms,themePanel(),checksumIndex());
            if(n>=0)gSettings.plugin["ChecksumAlgorithm"]=checksumAlgorithms[n];
        }
        else if(choice==5){std::vector<std::string> values=russian()?std::vector<std::string>{"Да","Нет"}:std::vector<std::string>{"Yes","No"};int n=zfm::console::select(russian()?"Подтверждение удаления":"Delete confirmation",values,themePanel(),gSettings.plugin["ConfirmDelete"]=="0"?1:0);if(n>=0)gSettings.plugin["ConfirmDelete"]=n==0?"1":"0";}
        else if(choice==6){about();if(oneShot)break;continue;}

        if(!zfm::console::lastDialogCancelled())saveSettings();
        if(oneShot)break;
    }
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
    zfm::console::paint()<<ansiAt(H-1,1)<<themeStatus()<<selectionInfo(current,W)<<"\x1b[0m";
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
        if(c==2)return russian()?std::vector<std::string>{"Добавить в архив...","Извлечь из архива...","────────────────────────","Выделить по маске...","Снять выделение по маске...","Инвертировать выбор","Выделить все","Снять выделение со всех","────────────────────────","Создать контрольные суммы...","Проверить контрольные суммы..."}:std::vector<std::string>{"Add to archive...","Extract archive...","────────────────────────","Select by mask...","Unselect by mask...","Invert selection","Select all","Unselect all","────────────────────────","Create checksums...","Verify checksums..."};
        return russian()?std::vector<std::string>{"Движок упаковки...","Цветовая схема...","Язык интерфейса...","Уровень сжатия...","Алгоритм контрольных сумм...","Подтверждение удаления...","О программе...","Сохранить настройки"}:std::vector<std::string>{"Packing engine...","Color scheme...","Interface language...","Compression level...","Checksum algorithm...","Delete confirmation...","About...","Save settings"};
    };
    auto items=itemsFor(cat);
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
        const int shortcuts=shortcutWidth?shortcutWidth+2:0;
        const int boxW=std::min(W,std::max(24,labelWidth+shortcuts+4));
        const int x=std::min(menuHeadings(W)[cat].x,W-boxW+1);
        const int textWidth=boxW-4-shortcuts;
        const char* base="\x1b[30;47m";
        auto paintMenuRow=[&](size_t i){
            zfm::console::paint()<<ansiAt(3+int(i),x)<<base<<"│";
            if(isSeparator(i))zfm::console::paint()<<repeatGlyph("─",boxW-2);
            else{
                auto hk=menuHotkey(cat,i);
                if(i==cur)zfm::console::paint()<<"\x1b[44;93m";
                zfm::console::paint()<<" "<<padUtf8(utf8Trim(items[i],textWidth),textWidth)
                         <<std::string(shortcuts-utf8Width(hk),' ')<<hk<<" ";
            }
            zfm::console::paint()<<base<<"│";
        };
        if(redrawSurface){
            // Restore the actual panel contents, then overlay only the popup bounds.

            drawDesktop(left,right,active,W,H,cat);
            auto rule=repeatGlyph("─",boxW-2);
            zfm::console::paint()<<ansiAt(2,x)<<base<<"┌"<<rule<<"┐";
            for(size_t i=0;i<items.size();++i)paintMenuRow(i);
            zfm::console::paint()<<ansiAt(3+int(items.size()),x)<<base<<"└"<<rule<<"┘\x1b[0m"<<std::flush;
            redrawSurface=false;
        }
        size_t oldCur=cur;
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
            if(mx<=x||mx>=x+boxW-1||my<3||my>=3+int(items.size()))continue;
            size_t hit=size_t(my-3);
            if(isSeparator(hit))continue;
            cur=hit;c=13;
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
                else if(cur==10)checksumDialog(left,right,active,true);
            }
            else if(cat==3){
                if(cur<8)configurationDialog(left,right,active,(int)cur);
            }
            if(leave)return zfm::console::keyF10;
            if(!zfm::console::lastDialogCancelled())return 0;
            redrawSurface=true;
            continue;
        }
        if(cur!=oldCur){paintMenuRow(oldCur);paintMenuRow(cur);zfm::console::paint()<<"\x1b[0m"<<std::flush;}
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
    if ((argc > 1 && std::string(argv[1]) == "--version") || std::getenv("ZPAQ_FM_VERSION") || std::getenv("ZPAQ_FM_SHOW_VERSION")) { std::cout << PRODUCT << " (" << SHORT_NAME << ") " << VERSION << "\n"; return 0; }
    try {
        if (argc > 1 && std::string(argv[1]) == "--list" && argc > 2) { std::vector<std::string> n; if(!builtinList(argv[2],n)) return 2; for(auto& x:n) std::cout<<x<<"\n"; return 0; }
        if (argc > 1 && std::string(argv[1]) == "--test" && argc > 2) { bool ok=zfm::archive::verify(argv[2]); std::cout<<(ok?"OK":"FAILED")<<"\n"; return ok?0:2; }
        if (argc > 1 && std::string(argv[1]) == "--history" && argc > 2) { std::string h; bool ok=builtinHistory(argv[2],h); std::cout<<h; return ok?0:2; }
        if (argc > 1 && std::string(argv[1]) == "--rollback" && argc > 4) return builtinExtractVersion(argv[2],argv[4],std::atoi(argv[3]))?0:2;
        if (argc > 1 && std::string(argv[1]) == "--repair" && argc > 2) { std::vector<std::string> n; return builtinList(argv[2],n)?0:2; }
        if (argc > 1 && std::string(argv[1]) == "--hash" && argc > 2) { std::cout<<"SHA1 "<<hashFile(argv[2],false)<<"\nSHA256 "<<hashFile(argv[2],true)<<"\n"; return 0; }
        if (argc > 1 && std::string(argv[1]) == "--checksum-create" && argc > 4) { std::vector<fs::path> roots;for(int i=4;i<argc;++i)roots.emplace_back(argv[i]);return createChecksums(roots,argv[3],argv[2],true,false,false)?0:2; }
        if (argc > 1 && std::string(argv[1]) == "--checksum-verify" && argc > 2) { bool passed=false;std::cout<<verifyChecksums(argv[2],&passed);return passed?0:2; }
        if (argc > 1 && std::string(argv[1]) == "--capabilities") { std::cout<<capabilities(); return 0; }
        if (argc > 1 && std::string(argv[1]) == "--extract" && argc > 3) return builtinExtract(argv[2],argv[3])?0:2;
        if (argc > 1 && std::string(argv[1]) == "--add" && argc > 3) return builtinAdd(argv[2],argv[3])?0:2;
        if (argc > 1 && std::string(argv[1]) == "--set" && argc > 2) { std::string v=argv[2]; auto p=v.find('='); if(p==std::string::npos)return 2; if(v.substr(0,p)=="language")gSettings.lang=v.substr(p+1); else if(v.substr(0,p)=="theme")gSettings.theme=v.substr(p+1); else return 2; saveSettings(); return 0; }
    } catch (const std::exception& e) { std::cerr<<"ZPAQ-fm: "<<e.what()<<"\n"; return 2; }
    Panel p[2];
    p[0].cwd=p[1].cwd=fs::current_path();
    int a=0;
    loadPanelSort(p[0],"Left");loadPanelSort(p[1],"Right");
    scan(p[0]); scan(p[1]);
    initConsole();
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
        int c=pendingAction?std::exchange(pendingAction,0):key();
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
                    const auto row=firstVisible(clicked,H-6)+size_t(y-4);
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
        else if(c==8 && q.archive) { if(!q.archivePrefix.empty()){auto pos=q.archivePrefix.find_last_of('/',q.archivePrefix.size()-2);q.archivePrefix=pos==std::string::npos?std::string{}:q.archivePrefix.substr(0,pos+1);scan(q);}else{fs::path oldArchive=q.archivePath.filename();q.archive=false;q.cwd=q.archivePath.parent_path();q.archivePath.clear();scan(q);for(size_t i=0;i<q.items.size();++i)if(q.items[i].name==pathText(oldArchive)){q.cursor=i;break;}} }
        else if(c==' ') { if(q.cursor<q.items.size() && q.items[q.cursor].name!="..")q.items[q.cursor].marked=!q.items[q.cursor].marked; }
        else if(c==13 && q.cursor<q.items.size()) { auto n=q.items[q.cursor]; if(!q.archive&&!n.dir&&isChecksumName(n.name)){checksumDialog(p[0],p[1],a,true);} else if(q.archive&&n.name==".."){if(!q.archivePrefix.empty()){auto pos=q.archivePrefix.find_last_of('/',q.archivePrefix.size()-2);q.archivePrefix=pos==std::string::npos?std::string{}:q.archivePrefix.substr(0,pos+1);scan(q);}else{fs::path oldArchive=q.archivePath.filename();q.archive=false;q.cwd=q.archivePath.parent_path();q.archivePath.clear();scan(q);for(size_t i=0;i<q.items.size();++i)if(q.items[i].name==pathText(oldArchive)){q.cursor=i;break;}}} else if(q.archive&&n.dir){q.archivePrefix+=n.name+"/";scan(q);} else if(!q.archive&&n.dir){if(n.name==".."){fs::path oldDir=q.cwd.filename();q.cwd=q.cwd.parent_path();scan(q);for(size_t i=0;i<q.items.size();++i)if(q.items[i].name==pathText(oldDir)){q.cursor=i;break;}}else{q.cwd/=fs::u8path(n.name);scan(q);}} else if(!q.archive&&isArchiveName(n.name)){q.archive=true;q.archivePath=q.cwd/fs::u8path(n.name);q.cwd=q.archivePath;q.archivePrefix.clear();scan(q);} }
        else if(c==zfm::console::keyF1) help(); else if(c=='a'||c=='A') about(); else if(c==1000+60) addArchive(p[0],p[1],a);
        else if(c==1000+61) { if(q.archive)zfm::console::viewer(russian()?"Информация об архиве":"Archive information",zfm::archive::describe(q.archivePath),themePanel());else {auto m=marked(q);if(!m.empty()&&!q.items[q.cursor].dir)viewFile(q.cwd/fs::u8path(m[0]));} }
        else if(c==1000+62) { unpackSelection(q,o); }
        else if(c==1000+63) { auto m=marked(q); if(q.archive)extractPanel(q,o,true);else if(!m.empty())transfer(q,o,m,false); }
        else if(c==1000+64) { auto m=marked(q); if(!q.archive&&!m.empty())transfer(q,o,m,true); }
        else if(c==1000+65 || c==1000+66){
            bool leave=false;
            menuFileAction(p[0],p[1],a,c==1000+65?4:5,leave);
        }
        else if(c==1000+67) {pendingAction=topMenu(p[0],p[1],a);} else if(c==1000+68) {restoreConsole();break;}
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
