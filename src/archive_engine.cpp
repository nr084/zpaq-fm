#include "archive_engine.h"
#include "staging.h"
#include "file_times.h"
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
#include <future>
#include <atomic>
#include <deque>
#include <thread>
#include <string_view>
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

static thread_local std::string selectedEngine = "classic";
void setEngine(const std::string& engine) { selectedEngine = engine == "franz" ? "franz" : "classic"; }
const char* engineName() { return selectedEngine == "franz" ? "zpaqfranz 66.1" : "ZPAQ 7.15"; }

#include "archive_io.h"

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

static bool extractImpl(const fs::path& archive, const fs::path& destination,
                        const std::map<std::string,std::string>* selected,const ExtractProgress& cancel={});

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
    struct File {std::vector<Id> ids; std::int64_t modified=0;std::string attrs;int version=0;};
    std::map<std::string,File> files;
    std::vector<std::string> dates;
    std::map<std::string,File> deleted;
    std::set<int> changed;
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

static std::int64_t streamDate(libzpaq::StringBuffer& comment){
    // ZPAQ 7.15 -method s: byte count, UTC timestamp, optional attributes.
    std::string_view s(comment.c_str(),comment.size());
    auto split=s.find(' ');
    if(!split || split==s.npos || s.substr(0,split).find_first_not_of("0123456789")!=s.npos)return 0;
    s.remove_prefix(split+1);
    if(s.size()<14 || (s.size()>14 && s[14]!=' '))return 0;
    std::int64_t date=0;
    for(char ch:s.substr(0,14)){
        if(ch<'0' || ch>'9')return 0;
        date=date*10+ch-'0';
    }
    return zfm::times::valid(date)?date:0;
}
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
        int version=int(journal.dates.size());
        journal.changed.insert(version);
        if(!date){
            auto old=journal.files.find(name);
            if(old!=journal.files.end()){
                if(options.deleted)journal.deleted[name]=std::move(old->second);
                journal.files.erase(old);
            }
            continue;
        }
        journal.deleted.erase(name);
        auto attrSize=in.word();
        auto attrs=in.take(attrSize);
        auto count=in.word();
        requireArchive(count<=in.remaining()/4);
        auto& file=journal.files[name];
        file.attrs.assign(attrs,attrSize);file.version=version;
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
                    if(name.empty() && !result.streaming.empty())result.streaming.back().size+=count.total;
                    else result.streaming.push_back({name,count.total,streamDate(comment)});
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
static void project(Journal&,int,bool);
static std::shared_ptr<const Journal> catalog(const fs::path& path,int wanted=0,bool probe=false,bool view=true,bool changes=false){
    struct Slot {
        fs::path path;
        fs::file_time_type stamp;
        std::uintmax_t size;
        std::shared_ptr<const Journal> data;
        std::uint64_t revision=0;int version=0;bool changes=false;
    };
    static thread_local std::array<Slot,2> cache{};
    auto key=fs::absolute(path).lexically_normal();
    auto parts=volumes(path);
    auto size=parts.back().start+parts.back().size;
    auto stamp=fs::last_write_time(path);
    if(view){
        for(auto& item:cache)if(item.version==wanted && item.changes==changes && parts.size()==1 && item.revision==generation && item.data && item.path==key && item.size==size && item.stamp==stamp){
            auto hit=item.data;
            if(&item!=&cache[0])std::swap(cache[0],cache[1]);
            return hit;
        }
    }
    auto data=std::make_shared<Journal>(readJournal(path,wanted,size,probe));
    if(view && !data->dates.empty())project(*data,wanted,changes);
    if(view && (!probe || !data->dates.empty())){
        cache[1]=std::move(cache[0]);
        cache[0]={key,stamp,size,data,generation,wanted,changes};
    }
    return data;
}

#include "archive_view.h"
static bool outputPath(const fs::path& archive,const fs::path& destination,
                       const std::string& name,fs::path& output) {
    fs::path relative;
    if(!safeRelativeName(name,relative))return false;
    if(name.find(':')!=std::string::npos){
        auto colon=name.find(':');
        if(!options.extractAds || colon==0 || colon+1>=name.size() ||
           name.find_first_of(":/\\",colon+1)!=std::string::npos)return false;
#ifdef _WIN32
        if(colon==1 || fs::is_symlink(destination/fs::u8path(name.substr(0,colon))))return false;
#endif
    }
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
#include "search_sink.h"
class StagedFiles {
    SearchSink* search;
public:
    explicit StagedFiles(SearchSink* sink=nullptr):search(sink){}
private:
    std::map<fs::path,fs::path> directories;
#ifdef _WIN32
    std::map<fs::path,size_t> mainFiles;
#endif
    struct Target {
        fs::path path,temp;
        bool started;
        std::int64_t modified=0;
        std::uint64_t size=0;
        const Journal::File* record=nullptr;
        std::vector<std::pair<std::uint64_t,std::array<char,20>>> segments;
    };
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
    void stageSmall(){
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
        target.started=true;
    }
    size_t add(const fs::path& path,bool small=false,std::int64_t modified=0){
#ifdef _WIN32
        auto leaf=path.filename().wstring();
        auto colon=leaf.find(L':');
        if(colon!=std::wstring::npos){
            auto base=path.parent_path()/leaf.substr(0,colon);
            auto it=mainFiles.find(base);
            if(it==mainFiles.end())throw std::runtime_error("Select the base file with its NTFS streams");
            size_t id=targets.size();
            targets.push_back({path,targets[it->second].temp.wstring()+leaf.substr(colon),false});
            return id;
        }
        mainFiles.emplace(path,targets.size());
#endif
        if(small){
            buffered=true;
            fs::create_directories(path.parent_path());
            targets.push_back({path,{},false,modified});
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
        targets.push_back({path,it->second/std::to_string(id),false,modified});
        return id;
    }
    void write(size_t id,std::uint64_t at,const char* data,size_t n){
        if(search){search->write(id,at,data,n);return;}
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
    void expect(size_t id,std::uint64_t size,const Journal::File& record){
        auto& t=targets.at(id);t.size=size;t.record=&record;
    }
    void streamSegment(size_t id,std::uint64_t n,const char* digest){
        auto& t=targets.at(id);
        t.size+=n;
        if(options.verifyWritten){
            t.segments.emplace_back();
            t.segments.back().first=n;
            std::memcpy(t.segments.back().second.data(),digest,20);
        }
    }
    std::uint64_t checkBytes()const{
        std::uint64_t size=0;
        if(options.verifyWritten)for(auto& t:targets)size+=t.size;
        return size;
    }
    bool commit(const Journal* journal,const ExtractProgress& cancel,std::uint64_t completed){
        if(buffered)stageSmall();
        close();
        for(size_t i=0;i<targets.size();++i)if(!targets[i].started){
            write(i,0,nullptr,0);close();
        }
        // Decoder hashes cover input, not seeks, interleaved writes or short output.
        // Validate every temporary file before publishing the first one.
        const auto total=completed+checkBytes();
        std::vector<char> buf;
        for(const auto& t:targets){
            if(cancel && cancel(completed,total))return false;
            if(fs::file_size(t.temp)!=t.size)throw std::runtime_error("Extracted size mismatch: "+utf8Path(t.path));
            if(!options.verifyWritten)continue;
            if(buf.empty())buf.resize(256*1024);
            std::ifstream input(t.temp,std::ios::binary);
            if(!input)throw std::runtime_error("Cannot verify output: "+utf8Path(t.path));
            auto check=[&](std::uint64_t length,const std::array<char,20>& expected){
                libzpaq::SHA1 sha;
                while(length){
                    auto n=std::min<std::uint64_t>(length,buf.size());
                    if(!input.read(buf.data(),n))throw std::runtime_error("Short output read: "+utf8Path(t.path));
                    sha.write(buf.data(),n);
                    length-=n;completed+=n;
                    if(cancel && cancel(completed,total))return false;
                }
                if(std::memcmp(sha.result(),expected.data(),20))
                    throw std::runtime_error("SHA1 mismatch after writing: "+utf8Path(t.path));
                return true;
            };
            if(t.record){
                for(auto id:t.record->ids){
                    Id first;
                    const auto& block=journal->blockFor(id,first);
                    const auto& f=block.fragments[id-first];
                    if(!check(f.size,f.sha1))return false;
                }
            }else for(auto& segment:t.segments)
                if(!check(segment.first,segment.second))return false;
        }
        // All streams must be closed before setting the base file's timestamp.
        for(auto& t:targets)zfm::times::restoreDate(t.temp,t.modified);
        for(auto& t:targets){
#ifdef _WIN32
            if(t.path.filename().wstring().find(L':')!=std::wstring::npos){t.temp.clear();continue;}
#endif
            fs::rename(t.temp,t.path);
            t.temp.clear();
        }
        // Removing a staging directory changes its parent's modification time.
        for(auto& pair:directories)fs::remove(pair.second);
        directories.clear();
        return true;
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
        const Journal& journal,const Selection* selected,const ExtractProgress& cancel,bool verify=false,SearchSink* search=nullptr){
    StagedFiles files(search);
    std::map<Id,BlockPlan> jobs;
    std::map<fs::path,std::int64_t> dates;
    auto schedule=[&](const std::string& name,const std::string& target,const Journal::File& record){
        const auto& ids=record.ids;
        size_t file=0;
        if(search)file=search->add(target);
        else if(!verify){
            fs::path path;
            if(!outputPath(archive,destination,target,path))return false;
            if(selected && options.directoryDates){
                // Masks omit directory entries. Only date newly created ancestors
                // inside the visible selection, never the destination itself.
                auto parent=path.parent_path();
                auto source=fs::u8path(name).parent_path();
                auto relative=fs::u8path(target).parent_path();
                while(!relative.empty() && !source.empty() && !fs::exists(parent)){
                    auto dir=journal.files.find(source.generic_u8string()+"/");
                    if(dir!=journal.files.end())dates.emplace(parent,dir->second.modified);
                    parent=parent.parent_path();
                    relative=relative.parent_path();
                    source=source.parent_path();
                }
            }
            if(target.back()=='/' && options.directoryDates)dates[path]=record.modified;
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
            file=files.add(path,small,record.modified);
        }
        std::uint64_t offset=0;
        for(auto id:ids){
            Id first;
            auto& block=journal.blockFor(id,first);
            jobs[first][id-first].push_back({file,offset});
            offset+=block.fragments[id-first].size;
        }
        if(!search && !verify)files.expect(file,offset,record);
        return true;
    };
    if(selected){
        for(const auto& [name,target]:*selected){
            auto it=journal.files.find(name);
            if(it==journal.files.end() || (cancel && cancel(0,0)) || !schedule(name,target,it->second))return false;
        }
    }else{
        for(auto& [name,file]:journal.files)
            if((cancel && cancel(0,0)) || !schedule(name,name,file))return false;
    }
    // Work includes the mandatory prefix of a solid block, even when
    // the selected file itself occupies only the last few bytes.
    std::uint64_t total=0,completed=0;
    for(const auto& [first,plan]:jobs){
        const auto& fragments=journal.blocks.at(first).fragments;
        for(size_t i=0;i<=plan.rbegin()->first;++i)total+=fragments[i].size;
    }
    const auto workload=total+files.checkBytes();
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
            if(cancel && cancel(completed+sink.bytes(),workload))return false;
            if(!decoder.decompress(16384) && !sink.done())return false;
        }
        if(!pending.data.empty())journal.window=std::move(pending);
        completed+=sink.bytes();
    }
    if(cancel && cancel(completed,workload))return false;
    if(!files.commit(&journal,cancel,total))return false;
    for(auto it=dates.rbegin();it!=dates.rend();++it)zfm::times::restoreDate(it->first,it->second);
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

bool listDirectory(const fs::path& archive,const std::string& location,std::vector<Entry>& entries){
    entries.clear();
    if(options.all && location.empty()){
        auto dirs=folders(*catalog(archive));
        for(auto& pair:dirs)entries.push_back({pair.first+"/",0});
        if(!entries.empty())return true;
    }
    auto view=resolveView(archive,location);
    auto prefix=location.substr(view.prefix.size());
    auto index=catalog(archive,view.version,false,true,view.changes);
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
std::vector<std::string> selectNames(const fs::path& archive,const std::string& location,
                                     const std::vector<std::string>& roots){
    if(options.all && location.empty() && !roots.empty()){
        auto dirs=folders(*catalog(archive));
        if(!dirs.empty()){
            std::vector<std::string> selected;
            for(const auto& name:roots){
                auto part=selectNames(archive,dirs.at(name).prefix,{});
                selected.insert(selected.end(),part.begin(),part.end());
            }
            return selected;
        }
    }
    auto view=resolveView(archive,location);
    auto prefix=location.substr(view.prefix.size());
    auto index=catalog(archive,view.version,false,true,view.changes);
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
    if(!view.prefix.empty())for(auto& path:names)path=view.prefix+path;
    return names;
}
bool verify(const fs::path& archive,const ExtractProgress& cancel){
    auto index=catalog(archive,0,false,false);
    if(index->dates.empty())return !index->streaming.empty();
    return extractJournal(archive,{},*index,nullptr,cancel,true);
}

class StreamSink final:public libzpaq::Writer {
    StagedFiles& files;
    size_t file;
    std::uint64_t offset=0;
public:
    StreamSink(StagedFiles& f,size_t id):files(f),file(id){}
    void finish(std::uint64_t size,const char* digest){files.streamSegment(file,size,digest);}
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
    std::unique_ptr<StreamSink> writer;
    while(d.findBlock()){
        ++block;
        libzpaq::StringBuffer fn,comment;
        while(d.findFilename(&fn)){
            const std::string name(fn.c_str(),fn.size());
            d.readComment(&comment);
            if(!name.empty())writer.reset();
            if(!name.empty() && (!wanted || block==wanted) && (!selected || selected->count(name))){
                fs::path path;
                if(!outputPath(archive,destination,selected?selected->at(name):name,path))return false;
                writer=std::make_unique<StreamSink>(files,files.add(path,false,streamDate(comment)));
                found.insert(name);
            }
            libzpaq::SHA1 hash;
            d.setOutput(writer.get());d.setSHA1(&hash);
            while(d.decompress(16384))if(cancel && cancel(input.tell()-d.buffered(),archiveSize))return false;
            char sum[21]{};
            d.readSegmentEnd(sum);
            d.setSHA1(nullptr);d.setOutput(nullptr);
            const auto length=hash.usize();
            const auto digest=hash.result();
            if(sum[0] && std::memcmp(digest,sum+1,20))return false;
            if(writer)writer->finish(length,digest);
            fn.reset();comment.reset();
        }
        // A selected stream may continue into anonymous segments in later blocks.
        if(wanted && block>wanted && !writer)break;
    }
    if(found.empty() || (selected && found.size()!=selected->size()) || (cancel && cancel(0,0)))return false;
    return files.commit(nullptr,cancel,archiveSize);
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
                     const std::vector<std::string>& names, const std::string& prefix,const ExtractProgress& cancel,bool browsing) {
    if(browsing && options.all && !folders(*catalog(archive)).empty()){
        std::map<std::string,Selection> groups;
        for(auto& name:names){
            if(name.compare(0,prefix.size(),prefix) || name.size()<=prefix.size())return false;
            auto slash=name.find('/');
            if(slash==std::string::npos)return false;
            groups[name.substr(0,slash+1)][name.substr(slash+1)]=name.substr(prefix.size());
        }
        for(auto& [label,selected]:groups){
            auto v=resolveView(archive,label);
            auto journal=catalog(archive,v.version,false,true,v.changes);
            if(!extractJournal(archive,destination,*journal,&selected,cancel))return false;
        }
        return !groups.empty();
    }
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
    Stats stats;
    return pack(archive,{{source,archiveName.empty()?utf8Path(source.filename()):archiveName}},compressionLevel,stats);
}
#include "archive_pack.h"

bool pack(const fs::path& archive,const std::vector<Source>& files,int level,Stats& stats,
          const ExtractProgress& cancel,int rollback){
    if(files.empty() && rollback==0)return false;
    PackLock lock(archive);
    if(fs::exists(archive) && catalog(archive,0,true,false)->dates.empty()){
        if(rollback || encrypted(archive) || volumes(archive).size()!=1)return false;
        auto stamp=fs::last_write_time(archive);
        auto length=fs::file_size(archive);
        zfm::StagingDirectory stage(archive);
        auto content=stage.path()/"files",rebuilt=stage.path()/"converted";
        fs::create_directory(content);
        if(!extractImpl(archive,content,nullptr,cancel))return false;
        std::vector<Source> all;
        for(auto& item:fs::recursive_directory_iterator(content))if(item.is_regular_file())
            all.push_back({item.path(),item.path().lexically_relative(content).generic_u8string()});
        Stats previous;
        if(!transaction(rebuilt,all,level,previous,cancel,0,{}) ||
           !transaction(rebuilt,files,level,stats,cancel,0,{}) ||
           fs::last_write_time(archive)!=stamp || fs::file_size(archive)!=length)return false;
#ifndef _WIN32
        fs::permissions(rebuilt,fs::status(archive).permissions() & fs::perms::mask);
#endif
        std::error_code ec;
        fs::rename(rebuilt,archive,ec);return !ec;
    }
    return transaction(archive,files,level,stats,cancel,rollback,{});
}
std::vector<std::string> search(const fs::path& archive,const std::string& query,const ExtractProgress& cancel){
    std::vector<std::string> results;
    if(query.empty())return results;
    auto index=catalog(archive);
    if(index->dates.empty())throw std::runtime_error("Search requires an indexed archive");
    if(query.size()>65536)throw std::runtime_error("Search text too long");
    SearchSink sink(query);
    if(!extractJournal(archive,{},*index,nullptr,cancel,false,&sink))return {};
    return sink.results();
}
bool removeEntries(const fs::path& archive,const std::vector<std::string>& names){
    if(names.empty() || !fs::exists(archive))return false;
    PackLock lock(archive);Stats stats;
    auto raw=catalog(archive,0,false,false);
    std::map<std::string,std::string> paths;
    for(auto& [name,file]:raw->files)if(!paths.emplace(portable(name),name).second)return false;
    std::vector<std::string> keysToRemove;
    for(auto& name:names){
        auto it=paths.find(name);
        if(it==paths.end())return false;
        keysToRemove.push_back(it->second);
    }
    return transaction(archive,{},0,stats,{},0,keysToRemove);
}

} // namespace zfm::archive
