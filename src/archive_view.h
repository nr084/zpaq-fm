// A view has a virtual root only in the file manager. The ordinary CLI
// always addresses the latest snapshot unless a version is requested.
struct View {int version=0;bool changes=false;std::string prefix;};
static std::string versionLabel(int number,const std::string& date){
    std::ostringstream s;
    s<<std::setfill('0')<<std::setw(8)<<number;
    if(!options.asDate)return s.str();
    auto label=options.format;
    int offset=0;
    for(char code:std::string("YMDhms")){
        int n=code=='Y'?4:2;
        std::string key="$";key+=code;
        for(auto pos=label.find(key);pos!=std::string::npos;pos=label.find(key,pos+n))
            label.replace(pos,2,date.substr(offset,n));
        offset+=n;
    }
    return label;
}
static std::map<std::string,View> folders(const Journal& journal){
    std::map<std::string,View> result;
    if(!options.all || journal.dates.empty())return result;
    auto insert=[&](std::string label,int n,bool changes){
        if(label.empty() || label=="." || label==".." || label.find_first_of("\\/:*?\"<>|")!=std::string::npos)
            throw std::runtime_error("Invalid history folder name");
        auto key=label;
        for(int i=1;result.count(key);++i)key=label+" ("+std::to_string(i)+")";
        result.emplace(key,View{n,changes,key+"/"});
    };
    if(options.showLatest)insert(options.latest,0,false);
    if(options.custom && options.untilVersion>0 && size_t(options.untilVersion)<=journal.dates.size())
        insert(options.until,options.untilVersion,false);
    int n=0;
    for(const auto& date:journal.dates){
        ++n;
        if(!options.hideEmpty || journal.changed.count(n))
            insert(versionLabel(n,date),n,!options.fullState);
    }
    return result;
}
static View resolveView(const fs::path& path,const std::string& prefix){
    if(!options.all || prefix.empty())return {};
    auto dirs=folders(*catalog(path));
    if(dirs.empty())return {};
    return dirs.at(prefix.substr(0,prefix.find('/')));
}
static std::string portable(std::string name){
    std::replace(name.begin(),name.end(),'\\','/');
    if(name.size()>=3 && std::isalpha((unsigned char)name[0]) && name[1]==':' && name[2]=='/'){
        if(options.maskDrives)name.erase(0,3);
        else name[1]='_';
    }else if(name.rfind("//",0)==0 && options.maskDrives){
        auto slash=name.find('/',2);
        if(slash!=std::string::npos)name.erase(0,slash+1);
    }
    auto pos=name.find_first_not_of('/');
    if(pos==std::string::npos)return {};
    name.erase(0,pos);
    while(name.rfind("./",0)==0)name.erase(0,2);
    return name;
}
static void project(Journal& journal,int wanted,bool changes){
    if(!wanted && options.deleted)journal.files.insert(journal.deleted.begin(),journal.deleted.end());
    if(!changes && !journal.backslashes && std::none_of(journal.files.begin(),journal.files.end(),[](auto& entry){
        const auto& n=entry.first;
        return n.front()=='/' || n.rfind("./",0)==0 || n.find(':')!=std::string::npos;
    }))return;
    std::map<std::string,Journal::File> mapped;
    for(auto& [name,file]:journal.files){
        if(changes && file.version!=wanted)continue;
        auto visible=portable(name);
        if(visible.empty())continue;
        if(visible.find(':')!=std::string::npos && !options.extractAds)continue;
        if(!mapped.emplace(visible,std::move(file)).second)
            throw std::runtime_error("Archive paths collide. Disable drive masking.");
    }
    journal.files.swap(mapped);journal.backslashes=false;
}
