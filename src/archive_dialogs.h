static bool confirmDialog(const std::string&,const std::string&);
// Only a derived key survives the form. Never put the input in gSettings.
static bool enterPassword(const fs::path& path,bool create){
    const bool ru=russian();
    for(;;){
        auto r=zfm::console::form(ru?"Шифрование ZPAQ":"ZPAQ encryption",
            ru?"Пароль":"Password",themePanel(),{}, {ru?"ОК":"OK",ru?"Отмена":"Cancel"},
            create?(ru?"Повторите пароль":"Confirm password"):"",{},true);
        if(!r.accepted)return false;
        const bool empty=r.value.empty(), mismatch=create && r.value!=r.secondValue;
        if(!empty && !mismatch){
            if(path.empty())zfm::archive::newArchivePassword(r.value);
            else zfm::archive::password(path,r.value);
        }
        for(auto field:{&r.value,&r.secondValue}){
            volatile char* bytes=field->data();
            for(size_t i=0;i<field->size();++i)bytes[i]=0;
        }
        if(!empty && !mismatch)return true;
        errorMsg(ru?"Шифрование":"Encryption",empty?(ru?"Введите пароль":"Enter a password"):
            (ru?"Пароли не совпадают":"Passwords do not match"));
    }
}
static void encryptionDialog(){
    const bool ru=russian();
    const int mode=!enabled("Encrypt")?0:zfm::archive::newArchivePasswordSet()?2:1;
    const auto choices=ru?std::vector<std::string>{"Без шифрования","Запрашивать пароль при создании","Задать пароль до выхода..."}:
        std::vector<std::string>{"No encryption","Ask when creating an archive","Set password until exit..."};
    int n=zfm::console::select(ru?"Новые архивы ZPAQ":"New ZPAQ archives",choices,themePanel(),mode,{},false,true);
    if(n<0)return;
    if(n==2){
        if(!enterPassword({},true))return;
    }else zfm::archive::newArchivePassword({});
    gSettings.plugin["Encrypt"]=n?"1":"0";
    saveSettings();
}
static bool unlock(const fs::path& path,bool create=false){
    if(create){
        zfm::archive::forget(path);
        if(!enabled("Encrypt"))return true;
        return zfm::archive::useNewArchivePassword(path) || enterPassword(path,true);
    }
    if(!zfm::archive::encrypted(path) || zfm::archive::hasPassword(path))return true;
    if(!enterPassword(path,false))return false;
    try{std::string info;if(!builtinHistory(path,info))throw std::runtime_error("Invalid archive");}
    catch(...){zfm::archive::forget(path);throw;}
    return true;
}
struct ReleasePassword {
    fs::path path;
    ~ReleasePassword(){
        try{if(!path.empty())zfm::archive::forget(path);}catch(...){}
    }
};
static unsigned estimateMiB(){
    auto opts=currentOptions();
    const int level=configuredLevel();
    const int bits=opts.block==255?(level<2?4:6):int(opts.block);
    static constexpr unsigned minimum[]={64,128,450,450,550,850,554};
    return opts.threads*std::max(minimum[level],(1u<<bits)*(level>=4?12:8));
}
static std::string archiveSettingLabel(const ArchiveSetting& item){
    const auto& value=gSettings.plugin.at(item.id);
    std::string label=russian()?item.ru:item.en;
    if(item.kind==ArchiveSetting::toggle)return (value=="1"?"[x] ":"[ ] ")+label;
    if(item.kind==ArchiveSetting::block)
        return label+"  "+(currentOptions().block==255?(russian()?"Авто":"Auto"):std::to_string(1<<std::stoi(value))+" MiB");
    if(item.kind==ArchiveSetting::digits)
        return label+"  "+(value=="0"?(russian()?"Выкл.":"Off"):std::string(std::stoi(value)-1,'0')+"1");
    return label+"  "+value;
}
static void drawDesktop(const Panel&,const Panel&,int,int,int,int);
static bool visibleSetting(const ArchiveSetting& item,int group){
    if(item.group!=group || group<0)return false;
    const std::string_view key=item.id;
    if(group==1 && key!="ShowAllVersions" && !enabled("ShowAllVersions"))return false;
    if(key=="VersionsDateString")return enabled("ShowVersionsAsDate");
    if(key=="DefaultViewDirName" || key=="DefaultViewIncludeDeleted")return enabled("ShowArchiveDefaultView");
    if(key=="CustomUntilDirName" || key=="UntilVersion")return enabled("CustomUntilListing");
    if(key=="StoreDriveLetters")return enabled("AlwaysStoreFullPaths");
    if(key=="BackgroundOpWarning")return enabled("Background");
    return true;
}
static void archiveSettingsDialog(Panel& left,Panel& right,int active,int group){
    auto redraw=[&]{
        auto [w,h]=terminalSize();
        drawDesktop(left,right,active,std::max(40,w),std::max(16,h),-1);
    };
    const bool ru=russian();
    const std::vector<std::string> groups=ru?
        std::vector<std::string>{"ZPAQ · Упаковка","ZPAQ · История","ZPAQ · Распаковка","ZPAQ · Фоновые задания"}:
        std::vector<std::string>{"ZPAQ · Packing","ZPAQ · History","ZPAQ · Extraction","ZPAQ · Background jobs"};
    int choice=0;
    for(;;){
        std::vector<std::string> names;
        std::vector<const ArchiveSetting*> items;
        for(auto& item:archiveSettings)if(visibleSetting(item,group)){
            items.push_back(&item);names.push_back(archiveSettingLabel(item));
        }
        std::vector<bool> disabled(names.size(),false);
        int hintColor=-1;
        if(group==0){
            auto estimate=estimateMiB();
            names.push_back((ru?"Память ≈ ":"Memory ≈ ")+std::to_string(estimate)+" MiB");
            disabled.push_back(true);
            hintColor=estimate>=1024?0x0000aa:0x663300;
        }
        choice=zfm::console::select(groups[group],names,themePanel(),choice,disabled,false,true,hintColor,redraw);
        if(choice<0)break;
        auto& item=*items.at(choice);
        auto& value=gSettings.plugin.at(item.id);
        auto original=value;
        if(item.kind==ArchiveSetting::toggle)value=value=="1"?"0":"1";
        else if(item.kind==ArchiveSetting::text || item.kind==ArchiveSetting::number){
            redraw();
            auto edited=dialogForm(groups[group],ru?item.ru:item.en,value);
            if(zfm::console::lastDialogCancelled())continue;
            if(!validOption(item,edited)){errorMsg(groups[group],ru?"Недопустимое значение":"Invalid value");continue;}
            value=edited;
        }else{
            std::vector<std::string> labels,values;
            int first=0,last=9;
            if(item.kind==ArchiveSetting::block){
                labels.push_back(ru?"Авто":"Auto");values.push_back("255");
                last=sizeof(void*)==4?6:9;
            }
            for(int n=first;n<=last;++n){
                if(item.kind==ArchiveSetting::digits && n==1)continue;
                labels.push_back(item.kind==ArchiveSetting::block?std::to_string(1<<n)+" MiB":n?"part"+std::string(n-1,'0')+"1.zpaq":(ru?"Выкл.":"Off"));
                values.push_back(std::to_string(n));
            }
            auto pos=std::find(values.begin(),values.end(),value);
            int n=zfm::console::select(ru?item.ru:item.en,labels,themePanel(),pos==values.end()?0:int(pos-values.begin()),{},false,true,-1,redraw);
            if(n<0)continue;
            value=values[n];
        }
        if(value==original)continue;
        applyOptions();saveSettings();
        const std::string_view key=item.id;
        if(group!=1 && key!="MaskDriveLetters" && key!="MultiPartDigits" && key!="ExtractAds")continue;
        for(auto panel:{&left,&right})if(panel->archive){
            panel->archivePrefix.clear();scan(*panel);
        }
    }
}
static void openArchive(Panel& q,const std::string& name){
    auto path=q.cwd/fs::u8path(name);
    if(!unlock(path))return;
    Panel next=q;
    next.archive=true;next.archivePath=path;next.cwd=path;next.archivePrefix.clear();
    try{scan(next);}catch(...){zfm::archive::forget(path);throw;}
    q=std::move(next);
}
static void archiveCommand(Panel& q,int action){
    auto path=q.archive?q.archivePath:(q.cursor<q.items.size()?q.cwd/fs::u8path(q.items[q.cursor].name):fs::path{});
    bool ru=russian();
    if(!fs::is_regular_file(path) || !isArchiveName(pathText(path)))throw std::runtime_error(ru?"Выберите архив":"Select an archive");
    if(!unlock(path))return;
    ReleasePassword release{q.archive?fs::path{}:path};
    if(action==11){
        std::string history;
        if(!builtinHistory(path,history))throw std::runtime_error("ZPAQ history");
        zfm::console::viewer(ru?"История архива":"Archive history",history,themePanel());
    }else if(action==12){
        if(!showProgress(ru?"Проверка":"Testing",pathText(path.filename()),0,1,themePanel(),true))return;
        bool cancelled=false;
        auto ok=zfm::console::withActivity([&](auto stop){return zfm::archive::verify(path,stop);},cancelled);
        if(cancelled)return;
        if(!ok)throw std::runtime_error(ru?"Ошибка проверки архива":"Archive verification failed");
        pauseMsg(ru?"Архив проверен":"Archive verified");
    }else{
        auto query=dialogForm(ru?"Поиск в архиве":"Search archive",ru?"Текст UTF-8 с учётом регистра":"Case-sensitive UTF-8 text");
        if(query.empty())return;
        if(!showProgress(ru?"Поиск":"Search",query,0,1,themePanel(),true))return;
        bool cancelled=false;
        std::vector<std::string> found;
        zfm::console::withActivity([&](auto stop){found=zfm::archive::search(path,query,stop);return true;},cancelled);
        if(cancelled)return;
        std::string lines;
        for(auto& name:found)lines+=name+"\n";
        if(lines.empty())pauseMsg(ru?"Совпадений нет":"No matches");
        else zfm::console::viewer(ru?"Найденные файлы":"Matching files",lines,themePanel());
    }
}
