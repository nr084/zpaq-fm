#include "archive_engine.h"
#include "staging.h"
#include <limits>

#include "../vendor/zpaq/libzpaq.h"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <fstream>
#include <chrono>
#include <ctime>
#include <iomanip>
#include <memory>
#include <map>
#include <set>
#include <sstream>
#include <cstring>
#include <cctype>
#include <new>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace zfm::archive {

static std::string selectedEngine = "classic";
void setEngine(const std::string& engine) { selectedEngine = engine == "franz" ? "franz" : "classic"; }
const char* engineName() { return selectedEngine == "franz" ? "zpaqfranz 66.1" : "ZPAQ 7.15"; }

class FileReader final : public libzpaq::Reader {
    std::ifstream file;
    std::uintmax_t position{};
public:
    explicit FileReader(const fs::path& path) : file(path, std::ios::binary) {}
    int get() override { int c = file.get(); if(c==EOF)return -1; ++position; return c; }
    int read(char* buffer, int size) override { file.read(buffer, size); const auto count=static_cast<int>(file.gcount()); if(count>0)position+=static_cast<std::uintmax_t>(count); return count; }
    bool good() const { return file.good() || file.eof(); }
    std::uintmax_t tell() const { return position; }
    bool seek(std::uintmax_t target) { file.clear(); file.seekg(static_cast<std::streamoff>(target),std::ios::beg); if(!file)return false; position=target; return true; }
};

class FileWriter final : public libzpaq::Writer {
    std::ofstream file;
public:
    explicit FileWriter(const fs::path& path, bool append = false)
        : file(path, std::ios::binary | (append ? std::ios::app : std::ios::trunc)) {}
    void put(int c) override { file.put(static_cast<char>(c)); }
    void write(const char* buffer, int size) override { file.write(buffer, size); }
    bool good() const { return file.good(); }
    bool finish() { file.close(); return !file.fail(); }
};

class CountingWriter final : public libzpaq::Writer {
public:
    std::uintmax_t total{};
    void put(int) override { ++total; }
    void write(const char*, int size) override { if(size>0) total += static_cast<std::uintmax_t>(size); }
};

class SourceReader final : public libzpaq::Reader {
    std::ifstream file;
public:
    explicit SourceReader(const fs::path& path) : file(path, std::ios::binary) { file.exceptions(std::ios::badbit); }
    bool good() const { return file.good(); }
    int get() override { int c = file.get(); return c == EOF ? -1 : c; }
    int read(char* buffer, int size) override { file.read(buffer, size); return static_cast<int>(file.gcount()); }
};

static std::string utf8Path(const fs::path& path) {
#if __cplusplus >= 202002L
    auto text = path.u8string();
    return std::string(text.begin(), text.end());
#else
    return path.u8string();
#endif
}

static bool safeRelativeName(const std::string& value, fs::path& relative) {
    relative = fs::u8path(value);
    if (relative.empty() || relative.is_absolute() || relative.has_root_name() || relative.has_root_directory())
        return false;
    for (const auto& part : relative) {
        if (part == "..") return false;
    }
    return true;
}


static void putLe(libzpaq::StringBuffer& out, std::uint64_t value, int bytes) {
    for (int i=0; i<bytes; ++i) { out.put(static_cast<int>(value & 255)); value >>= 8; }
}

static std::uint64_t fileDate(const fs::path& source) {
    std::error_code ec;
    auto fileTime=fs::last_write_time(source,ec);
    std::time_t stamp=std::time(nullptr);
    if(!ec) {
        const auto systemTime=std::chrono::time_point_cast<std::chrono::system_clock::duration>(
            fileTime-fs::file_time_type::clock::now()+std::chrono::system_clock::now());
        stamp=std::chrono::system_clock::to_time_t(systemTime);
    }
    std::tm tm{};
#ifdef _WIN32
    gmtime_s(&tm,&stamp);
#else
    gmtime_r(&stamp,&tm);
#endif
    return std::uint64_t(tm.tm_year+1900)*10000000000ULL + std::uint64_t(tm.tm_mon+1)*100000000ULL +
           std::uint64_t(tm.tm_mday)*1000000ULL + std::uint64_t(tm.tm_hour)*10000ULL +
           std::uint64_t(tm.tm_min)*100ULL + std::uint64_t(tm.tm_sec);
}

struct JidacState {
    bool jidac=false;
    std::uint32_t fragments=0;
    std::uint64_t date=0;
    std::map<std::string,std::pair<std::uint32_t,std::uint32_t>> hashes;
};
static bool extractImpl(const fs::path& archive, const fs::path& destination,
                        const std::map<std::string,std::string>* selected,const ExtractProgress& cancel={});

static JidacState scanJidacState(const fs::path& archive) {
    JidacState state;
    FileReader input(archive);
    if (!input.good()) return state;
    libzpaq::Decompresser d; d.setInput(&input);
    libzpaq::StringBuffer fn, comment;
    auto u32=[](const char* p)->std::uint32_t{return std::uint32_t((unsigned char)p[0])|
        (std::uint32_t((unsigned char)p[1])<<8)|(std::uint32_t((unsigned char)p[2])<<16)|
        (std::uint32_t((unsigned char)p[3])<<24);};
    auto journaling=[](const libzpaq::StringBuffer& c){return c.size()>=4 &&
        std::string(c.c_str()+c.size()-4,4)==std::string("jDC\x01",4);};
    while (d.findBlock()) while (d.findFilename(&fn)) {
        comment.reset(); d.readComment(&comment);
        std::string name(fn.c_str(),fn.size());
        if (journaling(comment) && name.size()==28 && name.compare(0,3,"jDC")==0) {
            state.jidac=true;
            std::uint64_t date=0; for(size_t i=3;i<17 && std::isdigit((unsigned char)name[i]);++i) date=date*10+name[i]-'0';
            state.date=std::max(state.date,date);
            libzpaq::StringBuffer payload; if(name[17]=='h'){d.setOutput(&payload); while(d.decompress()){} d.readSegmentEnd();} else {d.setOutput(nullptr); d.readSegmentEnd();}
            if(name[17]=='h' && payload.size()>=4 && (payload.size()-4)%24==0) {
                std::uint32_t start=0; for(size_t i=18;i<28 && std::isdigit((unsigned char)name[i]);++i) start=start*10+name[i]-'0';
                const std::uint32_t count=std::uint32_t((payload.size()-4)/24);
                state.fragments=std::max(state.fragments,start+count-1);
                for(std::uint32_t i=0;i<count;++i){
                    const char* p=payload.c_str()+4+i*24;
                    state.hashes[std::string(p,20)]={start+i, u32(p+20)};
                }
            }
        } else { d.setOutput(nullptr); while(d.decompress()){} d.readSegmentEnd(); }
        fn.reset();
    }
    return state;
}

// JIDAC dates are decimal UTC calendar fields, not elapsed seconds.
static std::uint64_t nextDate(std::uint64_t date){
    unsigned second=date%100,minute=date/100%100,hour=date/10000%100;
    unsigned day=date/1000000%100,month=date/100000000%100,year=date/10000000000ULL;
    constexpr unsigned days[]={0,31,28,31,30,31,30,31,31,30,31,30,31};
    if(month<1 || month>12 || !day || year>=10000)throw std::runtime_error("Invalid archive date");
    const unsigned limit=days[month]+(month==2 && year%4==0 && (year%100!=0 || year%400==0));
    if(++second>=60){
        second=0;
        if(++minute>=60){
            minute=0;
            if(++hour>=24){
                hour=0;
                if(++day>limit){
                    day=1;
                    if(++month>12){month=1;++year;}
                }
            }
        }
    }
    if(year>=10000)throw std::runtime_error("Archive timestamp overflow");
    return year*10000000000ULL+month*100000000ULL+day*1000000ULL+hour*10000+minute*100+second;
}

static bool appendJidacTransaction(const fs::path& archive, const fs::path& source,
                                   int compressionLevel, const std::string& archiveName,
                                   const JidacState& old) {
    // This writer currently emits one fragment per file. libzpaq's write
    // length is signed and the block also needs a trailer and model overhead.
    constexpr auto maxBlock=(1ULL<<31)-4096-12;
    const auto expected=fs::file_size(source);
    if(expected>maxBlock)throw std::runtime_error("File exceeds the single-block ZPAQ-fm writer limit");
    SourceReader input(source); if(!input.good()) return false;
    libzpaq::StringBuffer raw; char buffer[65536];
    for(;;){
        int n=input.read(buffer,sizeof buffer);
        if(n<=0)break;
        if(raw.size()+size_t(n)>expected)return false;
        raw.write(buffer,n);
    }
    if(raw.size()!=expected)return false;
    libzpaq::SHA1 sha; sha.write(reinterpret_cast<const char*>(raw.data()),raw.size());
    const std::uint64_t entryDate=fileDate(source);
    const std::string digest(sha.result(),20);
    auto known=old.hashes.find(digest);
    const bool deduplicated=known!=old.hashes.end() && known->second.second==raw.size();
    const std::uint32_t fragment=deduplicated?known->second.first:old.fragments+1;
    const std::uint64_t now=entryDate>old.date?entryDate:nextDate(old.date);
    const std::string stamp=std::to_string(now);
    auto blockName=[&](char type,std::uint32_t number){std::string n="jDC"+stamp+type;std::string s=std::to_string(number);return n+std::string(10-s.size(),'0')+s;};
    auto encode=[&](libzpaq::StringBuffer* in,libzpaq::StringBuffer* out,const char* method,const std::string& name){
        if(selectedEngine=="franz") libzpaq::compressFranzBlock(in,out,method,name.c_str(),"jDC\x01");
        else libzpaq::compressBlock(in,out,method,name.c_str(),"jDC\x01");
    };
    // JIDAC data blocks carry the fragment bytes followed by a compact
    // trailer: one uncompressed fragment size, a movable-block offset (0),
    // and the fragment count. WCX/zpaqfranz validate this trailer as part of
    // the fragment checksum contract.
    const auto sourceSize=raw.size();
    libzpaq::StringBuffer data; const std::string dname=blockName('d',fragment);
    const int level=std::max(0,std::min(selectedEngine=="franz"?6:5,compressionLevel));
    if(!deduplicated){
        putLe(raw,sourceSize,4); putLe(raw,0,4); putLe(raw,1,4);
        encode(&raw,&data,std::to_string(level).c_str(),dname);
    }
    if(data.size()>std::numeric_limits<int>::max())return false;

    libzpaq::StringBuffer cbody; putLe(cbody,data.size(),8);
    libzpaq::StringBuffer cblock; encode(&cbody,&cblock,"0",blockName('c',old.fragments));
    libzpaq::StringBuffer hbody,hblock;
    if(!deduplicated){putLe(hbody,data.size(),4); hbody.write(digest.data(),20); putLe(hbody,sourceSize,4); encode(&hbody,&hblock,"0",blockName('h',fragment));}
    libzpaq::StringBuffer ibody; putLe(ibody,entryDate,8); ibody.write(archiveName.c_str(),static_cast<int>(archiveName.size()+1));
#ifdef _WIN32
    const DWORD attrs=GetFileAttributesW(source.wstring().c_str());
    putLe(ibody,attrs==INVALID_FILE_ATTRIBUTES?0:5,4); if(attrs!=INVALID_FILE_ATTRIBUTES){ibody.put('w');putLe(ibody,attrs,4);}
#else
    putLe(ibody,0,4);
#endif
    putLe(ibody,1,4); putLe(ibody,fragment,4);
    libzpaq::StringBuffer iblock; encode(&ibody,&iblock,"1",blockName('i',1));

    FileWriter output(archive,true); if(!output.good()) return false;
    output.write(reinterpret_cast<const char*>(cblock.data()),cblock.size()); output.write(reinterpret_cast<const char*>(data.data()),data.size());
    if(!deduplicated) output.write(reinterpret_cast<const char*>(hblock.data()),hblock.size());
    output.write(reinterpret_cast<const char*>(iblock.data()),iblock.size());
    return output.finish();
}

static bool convertStreamingAndAdd(const fs::path& archive, const fs::path& source,
                                   int compressionLevel, const std::string& archiveName) {
    if(fs::is_symlink(archive))return false;
    const auto originalSize=fs::file_size(archive);
    const auto stamp=fs::last_write_time(archive);
    zfm::StagingDirectory stage(archive);
    const auto content=stage.path()/"content";
    if(!fs::create_directory(content) || !extractImpl(archive,content,nullptr))return false;
    const auto rebuilt=stage.path()/"archive.zpaq";
    for(const auto& item:fs::recursive_directory_iterator(content)){
        if(!item.is_regular_file())continue;
        const auto rel=item.path().lexically_relative(content);
        if(!appendJidacTransaction(rebuilt,item.path(),compressionLevel,
                                   utf8Path(rel),scanJidacState(rebuilt)))return false;
    }
    if(!appendJidacTransaction(rebuilt,source,compressionLevel,archiveName,
                               scanJidacState(rebuilt)))return false;
    if(fs::file_size(archive)!=originalSize || fs::last_write_time(archive)!=stamp)return false;
#ifndef _WIN32
    fs::permissions(rebuilt,fs::status(archive).permissions() & fs::perms::mask);
#endif
    std::error_code ec;
    fs::rename(rebuilt,archive,ec);
    return !ec;
}

using Selection = std::map<std::string,std::string>;
using Id = std::uint32_t;
struct Fragment {
    std::array<char,20> sha1;
    Id size;
};
struct DataBlock {
    std::uintmax_t offset,end;
    std::vector<Fragment> fragments;
};
// One bounded window per cached catalog, discarded with its offsets.
// The window may include unrequested data. Verify each fragment on use.
struct DecodedWindow {
    Id block=0;
    std::uint64_t start=0;
    std::vector<char> data;
    bool contains(Id first,std::uint64_t at,Id size)const{
        return block==first && at>=start && size<=data.size() && at-start<=data.size()-size;
    }
};
struct Journal {
    mutable DecodedWindow window;
    std::map<Id,DataBlock> blocks;
    struct File {std::vector<Id> ids; std::int64_t modified=0;};
    std::map<std::string,File> files;
    std::vector<std::string> dates;
    std::vector<Entry> streaming;
    bool backslashes=false;
    const DataBlock& blockFor(Id id,Id& first)const {
        auto it=blocks.upper_bound(id);
        if(it==blocks.begin())throw std::runtime_error("Missing ZPAQ block");
        --it;
        first=it->first;
        if(id-first>=it->second.fragments.size())throw std::runtime_error("Missing ZPAQ fragment");
        return it->second;
    }
};

static void requireArchive(bool ok){
    if(!ok)throw std::runtime_error("Invalid or incomplete ZPAQ index");
}

class IndexReader {
    const char* data;
    size_t left;
public:
    explicit IndexReader(libzpaq::StringBuffer& b):data(b.c_str()),left(b.size()){}
    size_t remaining()const{return left;}
    const char* take(size_t n){
        requireArchive(n<=left);
        const char* p=data;
        data+=n;left-=n;
        return p;
    }
    std::uint64_t number(size_t bytes){
        const auto* p=reinterpret_cast<const unsigned char*>(take(bytes));
        std::uint64_t value=0;
        while(bytes)value=(value<<8)|p[--bytes];
        return value;
    }
    Id word(){return static_cast<Id>(number(4));}
    std::string name(){
        const auto end=static_cast<const char*>(std::memchr(data,0,left));
        requireArchive(end && end!=data);
        size_t length=end-data;
        return std::string(take(length+1),length);
    }
};

static bool journalSegment(const std::string& n,libzpaq::StringBuffer& comment){
    return n.size()==28 && n.compare(0,3,"jDC")==0 && comment.size()>=4 &&
           std::memcmp(comment.c_str()+comment.size()-4,"jDC\x01",4)==0;
}

static Id fragmentNumber(const std::string& n){
    std::uint64_t id=0;
    for(size_t i=18;i<28;++i){
        requireArchive(n[i]>='0' && n[i]<='9');
        id=id*10+n[i]-'0';
    }
    requireArchive(id>0 && id<=UINT32_MAX);
    return static_cast<Id>(id);
}

static void readSegment(libzpaq::Decompresser& d,libzpaq::Writer* sink){
    libzpaq::SHA1 sha;
    d.setOutput(sink);d.setSHA1(&sha);
    while(d.decompress()){}
    char digest[21]{};
    d.readSegmentEnd(digest);
    d.setSHA1(nullptr);d.setOutput(nullptr);
    if(digest[0] && std::memcmp(digest+1,sha.result(),20))
        throw std::runtime_error("ZPAQ segment checksum mismatch");
}

static void readFiles(IndexReader& in,Journal& journal){
    while(in.remaining()){
        auto date=in.number(8);
        auto name=in.name();
        if(name.find('\\')!=std::string::npos)journal.backslashes=true;
        if(!date){journal.files.erase(name);continue;}
        in.take(in.word());
        auto count=in.word();
        requireArchive(count<=in.remaining()/4);
        auto& file=journal.files[name];
        file.modified=static_cast<std::int64_t>(date);
        auto& ids=file.ids;
        ids.resize(count);
        for(auto& id:ids)id=in.word();
    }
}

// A c header gives the span of compressed data. Each following h table
// gives the exact compressed length and the fragment range of ONE block.
static Journal readJournal(const fs::path& path,int wanted,std::uintmax_t length,bool probe){
    FileReader input(path);
    if(!input.good())throw std::runtime_error("Cannot open archive");
    Journal result;
    std::uintmax_t next=0,end=0;
    bool seen=false;
    for(;;){
        libzpaq::Decompresser d;
        d.setInput(&input);
        bool jump=false;
        while(!jump && d.findBlock()){
            libzpaq::StringBuffer fn,comment;
            while(d.findFilename(&fn)){
                d.readComment(&comment);
                std::string name(fn.c_str(),fn.size());
                seen=true;
                if(!journalSegment(name,comment)){
                    requireArchive(result.dates.empty());
                    if(probe)return result;
                    CountingWriter count;
                    readSegment(d,&count);
                    result.streaming.push_back({name,count.total});
                }else{
                    requireArchive(result.streaming.empty());
                    libzpaq::StringBuffer payload;
                    if(name[17]=='c'){
                        requireArchive(next==end);
                        if(wanted>0 && result.dates.size()==size_t(wanted))return result;
                        readSegment(d,&payload);
                        IndexReader in(payload);
                        auto bytes=in.number(8);
                        requireArchive(!d.findFilename());
                        next=input.tell()-d.buffered();
                        requireArchive(next<=length && bytes<=length-next);
                        end=next+bytes;
                        result.dates.push_back(name.substr(3,14));
                        requireArchive(input.seek(end));
                        jump=true;
                        break;
                    }
                    requireArchive(!result.dates.empty());
                    if(name[17]=='h'){
                        readSegment(d,&payload);
                        IndexReader in(payload);
                        auto bytes=in.word();
                        requireArchive(bytes && bytes<=end-next && in.remaining()%24==0);
                        const auto first=fragmentNumber(name);
                        const size_t count=in.remaining()/24;
                        requireArchive(count && count-1<=UINT32_MAX-first);
                        DataBlock block{next, next+bytes,{}};
                        block.fragments.resize(count);
                        for(auto& fragment:block.fragments){
                            std::memcpy(fragment.sha1.data(),in.take(20),20);
                            fragment.size=in.word();
                            requireArchive(fragment.size<=INT32_MAX);
                        }
                        requireArchive(result.blocks.emplace(first,std::move(block)).second);
                        next+=bytes;
                    }else if(name[17]=='i'){
                        readSegment(d,&payload);
                        IndexReader in(payload);
                        readFiles(in,result);
                    }else{
                        d.readSegmentEnd();
                    }
                }
                fn.reset();comment.reset();
            }
        }
        if(!jump)break;
    }
    requireArchive(seen && next==end);
    return result;
}

// Keep at most the two open panels. Historical snapshots never replace
// the current listing. Recheck size and mtime before reusing offsets.
static std::shared_ptr<const Journal> catalog(const fs::path& path,int wanted=0,bool probe=false){
    struct Slot {
        fs::path path;
        fs::file_time_type stamp;
        std::uintmax_t size;
        std::shared_ptr<const Journal> data;
    };
    static thread_local std::array<Slot,2> cache{};
    auto key=fs::absolute(path).lexically_normal();
    auto size=fs::file_size(path);
    auto stamp=fs::last_write_time(path);
    if(!wanted){
        for(auto& item:cache)if(item.data && item.path==key && item.size==size && item.stamp==stamp){
            auto hit=item.data;
            if(&item!=&cache[0])std::swap(cache[0],cache[1]);
            return hit;
        }
    }
    auto data=std::make_shared<Journal>(readJournal(path,wanted,size,probe));
    if(!wanted && (!probe || !data->dates.empty())){
        cache[1]=std::move(cache[0]);
        cache[0]={key,stamp,size,data};
    }
    return data;
}

static bool outputPath(const fs::path& archive,const fs::path& destination,
                       const std::string& name,fs::path& output) {
    fs::path relative;
    if(!safeRelativeName(name,relative))return false;
    output=destination;
    for(const auto& part:relative){
        output/=part;
        if(fs::is_symlink(output))return false;
    }
    return !fs::exists(output) || (!fs::equivalent(output,archive) &&
        (name.back()=='/' ? fs::is_directory(output) : fs::is_regular_file(output)));
}

// Write beside the target so that failed decoding, cancellation and full
// disks leave an existing file untouched. Keep one stream open for adjacent
// fragments instead of reopening it for every fragment.
class StagedFiles {
    std::map<fs::path,fs::path> directories;
    struct Target {fs::path path,temp;bool started;};
    std::vector<Target> targets;
    std::ofstream out;
    std::vector<char> smallData;
    bool buffered=false;
    size_t active=SIZE_MAX;
    std::uint64_t position=0;
    void close(){
        if(active==SIZE_MAX)return;
        out.close();active=SIZE_MAX;
        if(!out)throw std::runtime_error("Cannot finish extracted file");
    }
public:
    ~StagedFiles(){
        if(out.is_open())out.close();
        std::error_code ec;
        for(auto& t:targets)if(!t.temp.empty())fs::remove(t.temp,ec);
        for(auto& pair:directories)fs::remove(pair.second,ec);
    }
    // For a single small file keep unverified bytes in memory. Publish via
    // an exclusively created sibling after verification, without a temp directory.
    void publishSmall(){
        auto& target=targets.front();
        auto tmp=target.path.parent_path()/(".zfm-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".tmp");
        if(tmp==target.path)throw std::runtime_error("Temporary name collision");
#ifdef _WIN32
        HANDLE h=CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(h==INVALID_HANDLE_VALUE)throw std::runtime_error("Cannot stage extracted file");
        target.temp.swap(tmp);
        DWORD written=0;
        bool ok=smallData.empty() || (WriteFile(h,smallData.data(),DWORD(smallData.size()),&written,nullptr) && written==smallData.size());
        if(!CloseHandle(h))ok=false;
#else
        int fd=::open(tmp.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0666);
        if(fd<0)throw std::runtime_error("Cannot stage extracted file");
        target.temp.swap(tmp);
        size_t written=0;
        while(written<smallData.size()){
            auto n=::write(fd,smallData.data()+written,smallData.size()-written);
            if(n<=0)break;
            written+=size_t(n);
        }
        bool ok=::close(fd)==0 && written==smallData.size();
#endif
        if(!ok)throw std::runtime_error("Cannot write extracted file");
        fs::rename(target.temp,target.path);
        target.temp.clear();
    }
    size_t add(const fs::path& path,bool small=false){
        if(small){
            buffered=true;
            fs::create_directories(path.parent_path());
            targets.push_back({path,{},false});
            return 0;
        }
        const auto parent=path.parent_path();
        auto it=directories.find(parent);
        if(it==directories.end()){
            fs::create_directories(parent);
            auto dir=parent/(".zfm-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
            if(!fs::create_directory(dir))throw std::runtime_error("Cannot stage extracted files");
            it=directories.emplace(parent,dir).first;
        }
        size_t id=targets.size();
        targets.push_back({path,it->second/std::to_string(id),false});
        return id;
    }
    void write(size_t id,std::uint64_t at,const char* data,size_t n){
        if(buffered){
            if(id || at>1024*1024 || n>1024*1024-at)throw std::runtime_error("Invalid small file bounds");
            if(at+n>smallData.size())smallData.resize(size_t(at+n));
            if(n)std::memcpy(smallData.data()+at,data,n);
            return;
        }
        if(active!=id){
            close();
            auto& target=targets[id];
            out.open(target.temp,std::ios::binary|(target.started?std::ios::in:std::ios::trunc));
            if(!out)throw std::runtime_error("Cannot open temporary output");
            active=id;target.started=true;position=0;
        }
        if(position!=at)out.seekp(at);
        if(n)out.write(data,n);
        if(!out)throw std::runtime_error("Cannot write extracted file");
        position=at+n;
    }
    void commit(){
        if(buffered){publishSmall();return;}
        close();
        for(size_t i=0;i<targets.size();++i)if(!targets[i].started){
            write(i,0,nullptr,0);close();
        }
        for(auto& t:targets){
            fs::rename(t.temp,t.path);
            t.temp.clear();
        }
    }
};

struct OutputRef { size_t file; std::uint64_t offset; };
using BlockPlan=std::map<Id,std::vector<OutputRef>>;

// Output arrives in decoder-sized chunks. Skip unwanted prefixes without
// retaining them, and fan out repeated fragments at their indexed offsets.
class FragmentSink final:public libzpaq::Writer {
    const DataBlock& block;
    const BlockPlan& plan;
    StagedFiles* files;
    DecodedWindow* window=nullptr;
    Id index=0,used=0;
    std::uint64_t consumed=0;
    libzpaq::SHA1 hash;
    void advance(){
        while(!done() && used==block.fragments[index].size){
            if(plan.count(index) && std::memcmp(hash.result(),block.fragments[index].sha1.data(),20))
                throw std::runtime_error("ZPAQ fragment checksum mismatch");
            ++index;used=0;
        }
    }
public:
    FragmentSink(const DataBlock& b,const BlockPlan& p,StagedFiles* f,Id start=0)
        :block(b),plan(p),files(f),index(start){advance();}
    void capture(DecodedWindow& dest){window=&dest;}
    std::uint64_t bytes()const{return consumed;}
    bool done()const{return index>plan.rbegin()->first;}
    void put(int c)override{char b=static_cast<char>(c);write(&b,1);}
    void write(const char* data,int n)override{
        while(n>0 && !done()){
            const int take=std::min(n,int(block.fragments[index].size-used));
            if(window && consumed+take>window->start){
                const auto skip=consumed<window->start?window->start-consumed:0;
                window->data.insert(window->data.end(),data+skip,data+take);
            }
            auto it=plan.find(index);
            if(it!=plan.end()){
                hash.write(data,take);
                if(files)for(auto& ref:it->second)files->write(ref.file,ref.offset+used,data,take);
            }
            data+=take;n-=take;used+=take;consumed+=take;
            advance();
        }
    }
};

// A level-2 unmodelled segment with PASS postprocessing stores a sequence
// of big-endian length-prefixed chunks. Respect actual lengths (not a fixed
// packet size). With PCOMP or a model the normal decoder remains mandatory.
enum class RangeResult { decoded, fallback, cancelled };
static RangeResult readStoredRange(FileReader& input,libzpaq::Decompresser& decoder,
        const DataBlock& block,std::uint64_t skip,std::vector<char>& result,
        const ExtractProgress& cancel){
    libzpaq::StringBuffer header;
    decoder.hcomp(&header);
    if(header.size()<7 || header.c_str()[6]!=0)return RangeResult::fallback;
    const auto resume=input.tell();
    auto pos=resume-decoder.buffered();
    ++skip; // PASS byte precedes the fragment data
    size_t written=0;
    bool first=true;
    while(written<result.size()){
        if(cancel && cancel(0,0))return RangeResult::cancelled;
        requireArchive(pos<=block.end && block.end-pos>=4 && input.seek(pos));
        unsigned char bytes[4];
        requireArchive(input.read(reinterpret_cast<char*>(bytes),4)==4);
        pos+=4;
        const std::uint64_t length=(Id(bytes[0])<<24)|(Id(bytes[1])<<16)|(Id(bytes[2])<<8)|bytes[3];
        requireArchive(length && length<=block.end-pos);
        if(first){
            first=false;
            if(input.get()!=0){
                requireArchive(input.seek(resume)); // restore decoder read-ahead
                return RangeResult::fallback;
            }
        }
        if(skip>=length)skip-=length;
        else{
            const int count=int(std::min<std::uint64_t>(length-skip,result.size()-written));
            requireArchive(input.seek(pos+skip) && input.read(result.data()+written,count)==count);
            written+=count;
            skip=0;
        }
        pos+=length;
    }
    return RangeResult::decoded;
}

static bool extractJournal(const fs::path& archive,const fs::path& destination,
        const Journal& journal,const Selection* selected,const ExtractProgress& cancel,bool verify=false){
    StagedFiles files;
    std::map<Id,BlockPlan> jobs;
    auto schedule=[&](const std::string& target,const std::vector<Id>& ids){
        size_t file=0;
        if(!verify){
            fs::path path;
            if(!outputPath(archive,destination,target,path))return false;
            if(target.back()=='/'){fs::create_directories(path);return true;}
            bool small=selected && selected->size()==1;
            if(small){
                std::uint64_t size=0;
                for(auto id:ids){
                    Id start;
                    const auto& data=journal.blockFor(id,start);
                    size+=data.fragments[id-start].size;
                    if(size>1024*1024){small=false;break;}
                }
            }
            file=files.add(path,small);
        }
        std::uint64_t offset=0;
        for(auto id:ids){
            Id first;
            auto& block=journal.blockFor(id,first);
            jobs[first][id-first].push_back({file,offset});
            offset+=block.fragments[id-first].size;
        }
        return true;
    };
    if(selected){
        for(const auto& [name,target]:*selected){
            auto it=journal.files.find(name);
            if(it==journal.files.end() || (cancel && cancel(0,0)) || !schedule(target,it->second.ids))return false;
        }
    }else{
        for(auto& [name,file]:journal.files)
            if((cancel && cancel(0,0)) || !schedule(name,file.ids))return false;
    }
    // Work includes the mandatory prefix of a solid block, even when
    // the selected file itself occupies only the last few bytes.
    std::uint64_t total=0,completed=0;
    for(const auto& [first,plan]:jobs){
        const auto& fragments=journal.blocks.at(first).fragments;
        for(size_t i=0;i<=plan.rbegin()->first;++i)total+=fragments[i].size;
    }
    FileReader input(archive);
    for(auto& [first,plan]:jobs){
        const auto& block=journal.blocks.at(first);
        // Use the physical span, including gaps and deduplicated fragments.
        // The same sink verifies and scatters bytes on all three paths.
        const Id begin=plan.begin()->first;
        std::uint64_t span=0;
        if(selected && jobs.size()==1){
            for(size_t i=begin;i<=plan.rbegin()->first;++i)span+=block.fragments[i].size;
        }
        const bool small=span && span<=1024*1024;
        const auto offset=total-span;
        auto deliver=[&files,&completed,&total,&block,&planRef=plan,begin,span](const char* data){
            FragmentSink slice(block,planRef,&files,begin);
            slice.write(data,int(span));
            requireArchive(slice.done());
            completed=total;
        };
        if(small && journal.window.contains(first,offset,Id(span))){
            deliver(journal.window.data.data()+(offset-journal.window.start));
            continue;
        }
        if(!input.seek(block.offset))return false;
        FragmentSink sink(block,plan,verify?nullptr:&files);
        libzpaq::Decompresser decoder;
        decoder.setInput(&input);
        libzpaq::StringBuffer fn,comment;
        if(!decoder.findBlock() || !decoder.findFilename(&fn))return false;
        decoder.readComment(&comment);
        const std::string name(fn.c_str(),fn.size());
        if(!journalSegment(name,comment) || name[17]!='d' || fragmentNumber(name)!=first)return false;
        DecodedWindow pending;
        if(small && offset>=65536){
            std::vector<char> raw(static_cast<size_t>(span));
            const auto status=readStoredRange(input,decoder,block,offset,raw,cancel);
            if(status==RangeResult::cancelled)return false;
            if(status==RangeResult::decoded){
                deliver(raw.data());
                continue;
            }
            const auto capacity=std::min<std::uint64_t>(total,8*1024*1024);
            pending.block=first;
            pending.start=total-capacity;
            try {pending.data.reserve(size_t(capacity));sink.capture(pending);}
            catch(const std::bad_alloc&){} // optional acceleration only
        }
        decoder.setOutput(&sink);
        while(!sink.done()){
            if(cancel && cancel(completed+sink.bytes(),total))return false;
            if(!decoder.decompress(16384) && !sink.done())return false;
        }
        if(!pending.data.empty())journal.window=std::move(pending);
        completed+=sink.bytes();
    }
    if(cancel && cancel(completed,total))return false;
    files.commit();
    return true;
}

static std::uintmax_t entrySize(const Journal& journal,const std::vector<Id>& ids){
    std::uintmax_t size=0;
    for(auto id:ids){
        Id first;
        const auto& block=journal.blockFor(id,first);
        size+=block.fragments[id-first].size;
    }
    return size;
}

bool listEntries(const fs::path& archive,std::vector<Entry>& entries){
    auto index=catalog(archive);
    entries=index->streaming;
    entries.reserve(entries.size()+index->files.size());
    for(const auto& [name,file]:index->files)
        entries.push_back({name,entrySize(*index,file.ids),file.modified});
    return true;
}

bool listDirectory(const fs::path& archive,const std::string& prefix,std::vector<Entry>& entries){
    auto index=catalog(archive);
    entries.clear();
    const auto& files=index->files;
    const auto rooted=files.lower_bound("/");
    if(index->backslashes || index->dates.empty() || (rooted!=files.end() && rooted->first.front()=='/')){
        std::vector<Entry> all;
        listEntries(archive,all);
        std::set<std::string> dirs;
        for(auto& e:all){
            std::replace(e.name.begin(),e.name.end(),'\\','/');
            auto start=e.name.find_first_not_of('/');
            if(start==std::string::npos || e.name.compare(start,prefix.size(),prefix))continue;
            e.name.erase(0,start+prefix.size());
            if(e.name.empty())continue;
            auto slash=e.name.find('/');
            if(slash==std::string::npos)entries.push_back(std::move(e));
            else if(slash)dirs.insert(e.name.substr(0,slash+1));
        }
        for(const auto& dir:dirs)entries.push_back({dir,0});
        return true;
    }
    // A folder is one contiguous range in the journal's sorted name index.
    // Jump to its upper bound without visiting, sizing or copying descendants.
    for(auto it=files.lower_bound(prefix);it!=files.end();){
        const auto& name=it->first;
        if(name.compare(0,prefix.size(),prefix))break;
        const auto slash=name.find('/',prefix.size());
        if(slash==std::string::npos){
            if(name.size()>prefix.size())
                entries.push_back({name.substr(prefix.size()),entrySize(*index,it->second.ids),it->second.modified});
            ++it;
        }else{
            if(slash>prefix.size())entries.push_back({name.substr(prefix.size(),slash+1-prefix.size()),0,slash+1==name.size()?it->second.modified:0});
            auto next=name.substr(0,slash+1);
            ++next.back();
            it=files.lower_bound(next);
        }
    }
    return true;
}

bool list(const fs::path& archive,std::vector<std::string>& names){
    auto index=catalog(archive);
    for(auto& [name,ids]:index->files)names.push_back(name);
    for(auto& e:index->streaming)names.push_back(e.name);
    return true;
}

// Lookup one name or a subtree without building the entire panel listing.
std::vector<std::string> selectNames(const fs::path& archive,const std::string& prefix,
                                     const std::vector<std::string>& roots){
    auto index=catalog(archive);
    std::vector<std::string> names;
    if(index->backslashes || index->dates.empty()){
        std::set<std::string> wanted(roots.begin(),roots.end());
        auto include=[&](const std::string& raw){
            auto path=raw;
            std::replace(path.begin(),path.end(),'\\','/');
            if(path.compare(0,prefix.size(),prefix) || path.size()<=prefix.size())return;
            auto relative=path.substr(prefix.size());
            if(wanted.empty() || wanted.count(relative.substr(0,relative.find('/'))))names.push_back(raw);
        };
        for(auto& pair:index->files)include(pair.first);
        for(auto& item:index->streaming)include(item.name);
    }else{
        auto subtree=[&](const std::string& dir){
            for(auto it=index->files.lower_bound(dir);it!=index->files.end() &&
                it->first.compare(0,dir.size(),dir)==0;++it){
                if(it->first.size()>prefix.size())names.push_back(it->first);
            }
        };
        if(roots.empty())subtree(prefix);
        for(auto& root:roots){
            auto path=prefix+root;
            if(index->files.count(path))names.push_back(path);
            subtree(path+"/");
        }
    }
    return names;
}
bool verify(const fs::path& archive){
    auto index=catalog(archive);
    if(index->dates.empty())return !index->streaming.empty();
    return extractJournal(archive,{},*index,nullptr,{},true);
}

class StreamSink final:public libzpaq::Writer {
    StagedFiles& files;
    size_t file;
    std::uint64_t offset=0;
public:
    StreamSink(StagedFiles& f,size_t id):files(f),file(id){}
    void put(int c)override{char b=static_cast<char>(c);write(&b,1);}
    void write(const char* data,int n)override{
        files.write(file,offset,data,n);
        offset+=n;
    }
};

static bool extractStream(const fs::path& archive,const fs::path& destination,
                          const Selection* selected,const ExtractProgress& cancel,int wanted=0){
    FileReader input(archive);
    if(!input.good())return false;
    const auto archiveSize=fs::file_size(archive);
    StagedFiles files;
    std::set<std::string> found;
    libzpaq::Decompresser d;
    d.setInput(&input);
    int block=0;
    while(d.findBlock()){
        ++block;
        libzpaq::StringBuffer fn,comment;
        while(d.findFilename(&fn)){
            const std::string name(fn.c_str(),fn.size());
            d.readComment(&comment);
            std::unique_ptr<StreamSink> writer;
            if((!wanted || block==wanted) && (!selected || selected->count(name))){
                fs::path path;
                if(!outputPath(archive,destination,selected?selected->at(name):name,path))return false;
                writer=std::make_unique<StreamSink>(files,files.add(path));
                found.insert(name);
            }
            libzpaq::SHA1 hash;
            d.setOutput(writer.get());d.setSHA1(&hash);
            while(d.decompress(16384))if(cancel && cancel(input.tell()-d.buffered(),archiveSize))return false;
            char sum[21]{};
            d.readSegmentEnd(sum);
            d.setSHA1(nullptr);d.setOutput(nullptr);
            if(sum[0] && std::memcmp(hash.result(),sum+1,20))return false;
            fn.reset();comment.reset();
        }
        if(wanted && block==wanted)break;
    }
    if(found.empty() || (selected && found.size()!=selected->size()) || (cancel && cancel(0,0)))return false;
    files.commit();
    return true;
}

static bool extractImpl(const fs::path& archive,const fs::path& destination,
                        const Selection* selected,const ExtractProgress& cancel){
    auto index=catalog(archive,0,true);
    if(!index->dates.empty())return extractJournal(archive,destination,*index,selected,cancel);
    return extractStream(archive,destination,selected,cancel);
}
bool extract(const fs::path& archive, const fs::path& destination,const ExtractProgress& cancel) {
    return extractImpl(archive, destination, nullptr,cancel);
}

bool extractSelected(const fs::path& archive, const fs::path& destination,
                     const std::vector<std::string>& names, const std::string& prefix,const ExtractProgress& cancel) {
    std::map<std::string,std::string> selected;
    for(const auto& name:names){
        auto path=name;
        std::replace(path.begin(),path.end(),'\\','/');
        if(path.compare(0,prefix.size(),prefix)!=0 || path.size()==prefix.size())return false;
        selected[name]=path.substr(prefix.size());
    }
    if (selected.empty()) return false;
    return extractImpl(archive, destination, &selected,cancel);
}

bool extractVersion(const fs::path& archive, const fs::path& destination, int wanted) {
    if(wanted<1)return false;
    auto index=catalog(archive,wanted,true);
    if(!index->dates.empty())return index->dates.size()==size_t(wanted) &&
        extractJournal(archive,destination,*index,nullptr,{});
    return extractStream(archive,destination,nullptr,{},wanted);
}
bool history(const fs::path& archive, std::string& text) {
    auto index=catalog(archive);
    if(!index->dates.empty()){
        int version=0;
        for(auto& date:index->dates)text+="Version "+std::to_string(++version)+" ("+date+")\n";
        return true;
    }
    FileReader input(archive);
    if (!input.good()) return false;
    libzpaq::Decompresser decompressor;
    decompressor.setInput(&input);
    libzpaq::StringBuffer filename, comment;
    int block = 0;
    while (decompressor.findBlock()) {
        ++block;
        text += "Version " + std::to_string(block) + "\n";
        while (decompressor.findFilename(&filename)) {
            text += "  " + std::string(filename.c_str(), filename.size()) + "\n";
            decompressor.readComment(&comment);
            decompressor.setOutput(nullptr);
            while (decompressor.decompress()) {}
            decompressor.readSegmentEnd();
            filename.reset();
            comment.reset();
        }
    }
    return block > 0;
}

std::string describe(const fs::path& archive) {
    std::vector<Entry> entries;std::ostringstream out;const bool indexed=!catalog(archive)->dates.empty();
    if(!listEntries(archive,entries)){return "Archive cannot be read";}
    std::uintmax_t total=0;for(auto const& e:entries)total+=e.size;
    std::string h;history(archive,h);int versions=0;for(size_t p=0;(p=h.find("Version ",p))!=std::string::npos;++versions)p+=8;
    out<<"Format: "<<(indexed?"indexed JIDAC/WCX":"streaming ZPAQ")<<"\n"
       <<"Versions: "<<versions<<"\nFiles: "<<entries.size()<<"\nUncompressed size: "<<total<<" bytes\n"
       <<"Archive size: "<<fs::file_size(archive)<<" bytes\n";
    for(auto const& e:entries)out<<e.name<<"  "<<e.size<<" bytes\n";
    return out.str();
}

bool add(const fs::path& archive, const fs::path& source, int compressionLevel) {
    return add(archive, source, compressionLevel, utf8Path(source.filename()));
}

bool add(const fs::path& archive, const fs::path& source, int compressionLevel,
         const std::string& archiveName) {
    if(!fs::is_regular_file(source)||(fs::exists(archive)&&fs::equivalent(source,archive)))return false;
    // WCX uses indexed JIDAC transactions.  Keep the same on-disk contract so
    // the WCX reader can obtain names, dates, attributes and exact sizes
    // without scanning streaming segments.
    const auto name=archiveName.empty()?utf8Path(source.filename()):archiveName;
    fs::path relative;
    if(!safeRelativeName(name,relative) || name.find('\0')!=std::string::npos)return false;
    if(!fs::exists(archive)){
        zfm::StagingDirectory stage(archive);
        const auto created=stage.path()/"new.zpaq";
        if(!appendJidacTransaction(created,source,compressionLevel,name,{}))return false;
        if(fs::exists(archive))return false;
        fs::rename(created,archive);
        return true;
    }
    const auto state=scanJidacState(archive);
    if(!state.jidac)return convertStreamingAndAdd(archive,source,compressionLevel,name);
    return appendJidacTransaction(archive,source,compressionLevel,name,state);
}

} // namespace zfm::archive





