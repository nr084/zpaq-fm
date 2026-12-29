// Included inside zfm::archive. Offsets always count the 32-byte encryption salt.
static thread_local Options options;
static thread_local std::uint64_t generation=0;
void configure(const Options& value){ options=value; ++generation; }
static fs::path identity(const fs::path& path){return fs::absolute(path).lexically_normal();}
struct Secret {
    std::array<char,32> hash{};
    ~Secret(){volatile char* p=hash.data();for(int i=0;i<32;++i)p[i]=0;}
};
static thread_local std::map<fs::path,Secret> keys;
bool hasPassword(const fs::path& path){return keys.count(identity(path))!=0;}
void forget(const fs::path& path){if(keys.erase(identity(path)))++generation;}
static Secret deriveSecret(const std::string& value){
    Secret result;
    libzpaq::SHA256 sha;
    for(unsigned char c:value)sha.put(c);
    std::memcpy(result.hash.data(),sha.result(),32);
    return result;
}
// The optional session key is never part of Options or an INI profile.
// Workers inherit only the key bound to their own archive.
static thread_local std::unique_ptr<Secret> creationKey;
void newArchivePassword(const std::string& value){
    creationKey.reset();
    if(!value.empty())creationKey=std::make_unique<Secret>(deriveSecret(value));
}
bool newArchivePasswordSet(){return bool(creationKey);}
bool useNewArchivePassword(const fs::path& path){
    if(!creationKey)return false;
    keys[identity(path)]=*creationKey;
    ++generation;
    return true;
}
void password(const fs::path& path,const std::string& value){
    forget(path);
    if(value.empty())return;
    keys[identity(path)]=deriveSecret(value);
    ++generation;
}
bool encrypted(const fs::path& path){
    std::ifstream in(path,std::ios::binary);
    int c=in.get();
    return c>=0 && c!='7' && c!='z';
}
static std::unique_ptr<libzpaq::AES_CTR> cipher(const fs::path& path,const char* salt){
    auto it=keys.find(identity(path));
    if(it==keys.end())throw std::runtime_error("ZPAQ password required");
    Secret key;
    libzpaq::stretchKey(key.hash.data(),it->second.hash.data(),salt);
    return std::make_unique<libzpaq::AES_CTR>(key.hash.data(),32,salt);
}
struct Volume {fs::path path;std::uintmax_t start,size;};
static std::vector<Volume> volumes(const fs::path& path){
    std::vector<Volume> v{{path,0,fs::file_size(path)}};
    if(!options.digits)return v;
    auto stem=path.stem().u8string();
    auto begin=stem.find_last_not_of("0123456789")+1;
    auto width=stem.size()-begin;
    if(width<options.digits || width>9 || stem.substr(begin)!=std::string(width-1,'0')+"1")return v;
    for(unsigned n=2;n<1000000;++n){
        auto digits=std::to_string(n);
        if(digits.size()>width)break;
        auto next=path.parent_path()/fs::u8path(stem.substr(0,begin)+std::string(width-digits.size(),'0')+digits);
        next+=path.extension();
        if(!fs::exists(next))break;
        auto size=fs::file_size(next);
        if(!size || fs::is_symlink(next))throw std::runtime_error("Invalid ZPAQ volume");
        v.push_back({next,v.back().start+v.back().size,size});
    }
    return v;
}
class FileReader final:public libzpaq::Reader {
    std::ifstream file;
    std::vector<Volume> parts;
    size_t index=0;
    std::uintmax_t position=0;
    std::unique_ptr<libzpaq::AES_CTR> aes;
public:
    explicit FileReader(const fs::path& path):file(path,std::ios::binary){
        if(!file)return;
        parts=volumes(path);
        if(encrypted(path)){
            char salt[32];
            if(read(salt,32)!=32)throw std::runtime_error("Truncated ZPAQ salt");
            aes=cipher(path,salt);
            char first=0;
            if(read(&first,1)!=1 || (first!='7' && first!='z') || !seek(32))
                throw std::runtime_error("Incorrect password or damaged archive");
        }
    }
    bool good()const{return file.good() || file.eof();}
    std::uintmax_t tell()const{return position;}
    int get()override{char c;return read(&c,1)==1?static_cast<unsigned char>(c):-1;}
    bool seek(std::uintmax_t target){
        if(parts.empty() || target>parts.back().start+parts.back().size)return false;
        size_t i=0;
        while(i+1<parts.size() && target>=parts[i+1].start)++i;
        if(i!=index){file.close();file.open(parts[i].path,std::ios::binary);index=i;}
        file.clear();file.seekg(target-parts[i].start);
        if(!file)return false;
        position=target;return true;
    }
    int read(char* buffer,int size)override{
        int done=0;
        while(done<size && !parts.empty()){
            auto left=parts[index].start+parts[index].size-position;
            if(!left){
                if(index+1==parts.size())break;
                if(!seek(position))throw std::runtime_error("Cannot open next ZPAQ volume");
                continue;
            }
            int n=int(std::min<std::uintmax_t>(size-done,left));
            if(!file.read(buffer+done,n))throw std::runtime_error("Archive read failed");
            if(aes)aes->encrypt(buffer+done,n,position);
            position+=n;done+=n;
        }
        return done;
    }
};

std::function<void()> workerContext(const fs::path& archive){
    std::map<fs::path,Secret> saved;
    auto it=keys.find(identity(archive));
    if(it!=keys.end())saved.insert(*it);
    return [config=options,engine=selectedEngine,saved]{
        configure(config);setEngine(engine);keys=saved;
    };
}
