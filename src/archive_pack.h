// JIDAC writer. Only publish a transaction after every compressor and the
// index writer have completed. A folder, including its empty nodes, is one update.
struct PackLock {
    fs::path name;
    explicit PackLock(const fs::path& path):name(path){
        name+=".zfm-lock";
        if(!fs::create_directory(name))throw std::runtime_error("Archive in use (.zfm-lock)");
    }
    ~PackLock(){std::error_code ec;fs::remove(name,ec);}
};
static void encode(libzpaq::StringBuffer& raw,libzpaq::StringBuffer& data,
                   int level,const std::string& name,std::atomic<bool>* stop=nullptr){
    auto check=[](void* context){
        if(context && static_cast<std::atomic<bool>*>(context)->load())
            throw std::runtime_error("Compression cancelled");
    };
    auto compressor=selectedEngine=="franz"?libzpaq::compressFranzBlock:libzpaq::compressBlock;
    compressor(&raw,&data,std::to_string(level).c_str(),name.c_str(),"jDC\x01",true,check,stop);
}
static bool transaction(const fs::path& archive,const std::vector<Source>& sources,
        int level,Stats& stats,const ExtractProgress& cancel,int rollback,
        const std::vector<std::string>& removed){
    if(fs::is_symlink(archive))return false;
    bool exists=fs::exists(archive);
    if(exists && volumes(archive).size()!=1)throw std::runtime_error("Multi-volume archives are read-only");
    const auto length=exists?fs::file_size(archive):0;
    const auto stamp=exists?fs::last_write_time(archive):fs::file_time_type{};
    auto old=exists?catalog(archive,0,false,false):std::make_shared<const Journal>();
    if(exists && old->dates.empty())throw std::runtime_error("Streaming archive needs conversion");
    if(rollback<0 || size_t(rollback)>old->dates.size())return false;
    std::map<std::string,std::pair<Id,Id>> hashes;
    Id last=0;
    for(const auto& [first,block]:old->blocks){
        Id n=first;
        for(auto& f:block.fragments){
            hashes[std::string(f.sha1.data(),20)]={n,f.size};last=n++;
        }
    }
    auto now=zfm::times::now();
    if(!old->dates.empty())now=std::max(now,nextDate(std::stoull(old->dates.back())));
    auto blockName=[&](char kind,Id number){
        auto s=std::to_string(number);
        return "jDC"+std::to_string(now)+kind+std::string(10-s.size(),'0')+s;
    };
    const auto headerName=blockName('c',last+1);
    zfm::StagingDirectory stage(archive);
    auto temp=stage.path()/"update";
    std::ofstream out(temp,std::ios::binary);
    out.exceptions(std::ios::failbit|std::ios::badbit);
    std::unique_ptr<libzpaq::AES_CTR> aes;
    if(exists?encrypted(archive):keys.count(identity(archive))>0){
        char salt[32];
        if(exists){if(!std::ifstream(archive,std::ios::binary).read(salt,32))return false;}
        else{libzpaq::random(salt,32);out.write(salt,32);}
        aes=cipher(archive,salt);
    }
    auto write=[&](libzpaq::StringBuffer& data){
        if(data.size()>INT32_MAX)throw std::runtime_error("Oversized block");
        auto p=reinterpret_cast<char*>(data.data());
        if(aes)aes->encrypt(p,int(data.size()),length+std::uint64_t(out.tellp()));
        out.write(p,data.size());
    };
    auto header=[&](std::uint64_t size){
        libzpaq::StringBuffer body,encoded;
        putLe(body,size,8);encode(body,encoded,0,headerName);write(encoded);
    };
    auto start=out.tellp();header(0);auto base=out.tellp();
    std::map<std::string,Journal::File> changes;
    std::set<std::string> seen;
    if(rollback){
        auto snapshot=catalog(archive,rollback,false,false);
        changes=snapshot->files;
        for(auto& item:old->files)if(!changes.count(item.first))changes[item.first]={};
    }
    for(const auto& name:removed){
        if(!old->files.count(name))return false;
        changes[name]={};
    }
    struct Block {Id id;std::string hash;Id size;std::unique_ptr<libzpaq::StringBuffer> bytes;};
    std::atomic<bool> stop{false};
    std::deque<std::future<Block>> queue;
    std::vector<Block> tables;
    struct StopWorkers {std::atomic<bool>& flag;~StopWorkers(){flag=true;}} guard{stop};
    std::uint64_t total=0;
    for(auto& s:sources)if(!fs::is_directory(s.path))total+=fs::file_size(s.path);
    auto interrupted=[&](){return cancel && cancel(stats.bytes,total);};
    bool cancelled=false;
    auto drain=[&](){
        auto& pending=queue.front();
        while(pending.wait_for(std::chrono::milliseconds(50))!=std::future_status::ready){
            if(interrupted()){cancelled=true;if(options.discard){stop=true;return false;}}
        }
        auto block=pending.get();queue.pop_front();
        libzpaq::StringBuffer h;
        putLe(h,block.bytes->size(),4);h.write(block.hash.data(),20);putLe(h,block.size,4);
        write(*block.bytes);++stats.blocks;
        block.bytes=std::make_unique<libzpaq::StringBuffer>();
        encode(h,*block.bytes,0,blockName('h',block.id));tables.push_back(std::move(block));
        return true;
    };
    level=std::clamp(level,0,selectedEngine=="franz"?6:5);
    unsigned bits=options.block<=11?options.block:(level<2?4:6);
    auto capacity=(1ULL<<(20+bits))-4096-12;
    const unsigned parallel=std::clamp(options.threads,1u,sizeof(void*)==4?2u:32u);
    for(const auto& s:sources){
        if(cancelled || interrupted()){cancelled=true;break;}
        if(fs::is_symlink(s.path) || (exists && fs::equivalent(s.path,archive)))return false;
        auto name=s.name;
        std::replace(name.begin(),name.end(),'\\','/');
        bool dir=fs::is_directory(s.path);
        if(dir && !name.empty() && name.back()!='/')name+='/';
        fs::path relative;
        auto check=name;
        if(options.drives && check.size()>2 && check[1]==':' && check[2]=='/')check.erase(0,3);
        if(options.drives && check.rfind("//",0)==0)check.erase(0,2);
        if(!safeRelativeName(check,relative) || name.find('\0')!=std::string::npos ||
           !seen.insert(name).second || (!dir && !fs::is_regular_file(s.path)))return false;
        const auto modified=fs::last_write_time(s.path);
        auto size=dir?0:fs::file_size(s.path);
        Journal::File entry;
        entry.modified=zfm::times::fileDate(s.path);
        auto found=old->files.find(name);
        if(!options.force && !rollback && found!=old->files.end() &&
           found->second.modified==entry.modified && entrySize(*old,found->second.ids)==size){
            stats.bytes+=size;stats.reused+=size;continue;
        }
#ifdef _WIN32
        auto attrs=GetFileAttributesW(s.path.c_str());
        if(attrs!=INVALID_FILE_ATTRIBUTES){
            entry.attrs="w";
            for(int i=0;i<4;i++)entry.attrs+=char(attrs>>(8*i));
        }
#endif
        if(!dir){
            SourceReader input(s.path);if(!input.good())return false;
            // WCX schedules writes by fragment. A zero-byte file therefore
            // needs one empty fragment. Only directories use an empty ID list.
            for(std::uint64_t left=size;left || entry.ids.empty();){
                Id count=Id(std::min<std::uint64_t>(capacity,left));
                auto data=std::make_unique<libzpaq::StringBuffer>();
                libzpaq::SHA1 sha;
                char buf[65536];
                for(Id i=0;i<count;){
                    if(interrupted()){cancelled=true;break;}
                    int n=int(std::min<Id>(sizeof buf,count-i));
                    if(input.read(buf,n)!=n)return false;
                    data->write(buf,n);sha.write(buf,n);i+=n;stats.bytes+=n;
                }
                if(cancelled)break;
                std::string hash(sha.result(),20);
                auto match=hashes.find(hash);
                if(match!=hashes.end() && match->second.second==count){
                    entry.ids.push_back(match->second.first);
                    stats.reused+=count;
                }else{
                    if(last>=INT32_MAX-1)return false;
                    Id id=++last;
                    entry.ids.push_back(id);hashes[hash]={id,count};
                    putLe(*data,count,4);putLe(*data,0,4);putLe(*data,1,4);
                    queue.push_back(std::async(std::launch::async,
                        [data=std::move(data),id,level,hash,count,engine=selectedEngine,label=blockName('d',id),&stop]{
                            setEngine(engine);
                            auto bytes=std::make_unique<libzpaq::StringBuffer>();
                            encode(*data,*bytes,level,label,&stop);
                            return Block{id,hash,count,std::move(bytes)};
                        }));
                    if(queue.size()>=parallel && !drain())return false;
                }
                left-=count;
            }
            if(cancelled)break;
            if(input.get()!=-1 || fs::last_write_time(s.path)!=modified)return false;
        }
        changes[name]=std::move(entry);
    }
    if(cancelled && options.discard)return false;
    while(!queue.empty())if(!drain())return false;
    if(!cancelled && !options.keep && !sources.empty())
        for(auto& pair:old->files)if(!seen.count(pair.first))changes[pair.first]={};
    if(changes.empty())return !cancelled && exists;
    auto bytes=out.tellp()-base;
    for(auto& table:tables)write(*table.bytes);
    libzpaq::StringBuffer body;
    for(auto& [name,file]:changes){
        putLe(body,file.modified,8);body.write(name.c_str(),int(name.size()+1));
        if(!file.modified)continue;
        putLe(body,file.attrs.size(),4);body.write(file.attrs.data(),int(file.attrs.size()));
        putLe(body,file.ids.size(),4);for(auto id:file.ids)putLe(body,id,4);
    }
    libzpaq::StringBuffer index;
    encode(body,index,1,blockName('i',1));write(index);
    stats.stored=std::uint64_t(out.tellp());
    out.seekp(start);header(bytes);
    if(out.tellp()!=base)return false;
    out.close();
    if(interrupted())cancelled=true;
    if(cancelled && options.discard)return false;
    if(!exists){
        if(fs::exists(archive))return false;
        fs::rename(temp,archive);
    }else{
        if(fs::file_size(archive)!=length || fs::last_write_time(archive)!=stamp)return false;
        std::ifstream in(temp,std::ios::binary);
        std::ofstream dest(archive,std::ios::binary|std::ios::app);
        if(!in || !dest)return false;
        char buf[65536];
        std::uint64_t copied=0;
        try{
            while(copied<stats.stored){
                if(interrupted()){cancelled=true;if(options.discard)break;}
                auto n=std::min<std::uint64_t>(stats.stored-copied,sizeof buf);
                if(!in.read(buf,n) || !dest.write(buf,n))break;
                copied+=n;
            }
            dest.close();
            if(!dest || copied!=stats.stored){fs::resize_file(archive,length);return false;}
        }catch(...){dest.close();fs::resize_file(archive,length);throw;}
    }
    ++generation;
    return !cancelled;
}
