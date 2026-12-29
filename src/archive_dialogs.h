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
static const char* settingHelpTitle(){return russian()?"Описание параметра":"Setting description";}
static void encryptionDialog(const std::function<void()>& redraw={}){
    const bool ru=russian();
    const int mode=!enabled("Encrypt")?0:zfm::archive::newArchivePasswordSet()?2:1;
    using Items=std::vector<zfm::console::DescribedItem>;
    auto choices=ru?Items{
        {"Без шифрования","Новые архивы можно открыть без пароля. Пароль сеанса будет сброшен. Защита старых архивов не изменится."},
        {"Запрашивать пароль при создании","При создании каждого архива введите пароль дважды. Так у разных архивов могут быть разные пароли."},
        {"Задать пароль до выхода...","Введите пароль и повторите его. Он будет действовать для всех новых архивов до выхода из программы."}
    }:Items{
        {"No encryption","New archives open without a password. Clears the session password. Existing archives keep their protection."},
        {"Ask when creating an archive","Enter a password twice for each new archive. This lets you use different passwords for different archives."},
        {"Set password until exit...","Enter and confirm one password for all new archives. The program forgets it when you quit."}
    };
    int n=zfm::console::describedSelect(ru?"Новые архивы ZPAQ":"New ZPAQ archives",settingHelpTitle(),choices,mode,redraw);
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
static unsigned estimateMiB(int block=-1){
    auto opts=currentOptions();
    const int level=configuredLevel();
    if(block<0)block=int(opts.block);
    const int bits=block==255?(level<2?4:6):block;
    static constexpr unsigned minimum[]={64,128,450,450,550,850,554};
    return opts.threads*std::max(minimum[level],(1u<<bits)*(level>=4?12:8));
}
static std::string memoryHint(int block=-1){
    return (russian()?"Память ≈ ":"Memory ≈ ")+std::to_string(estimateMiB(block))+(russian()?" МиБ.":" MiB.");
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
        std::vector<zfm::console::DescribedItem> names;
        std::vector<const ArchiveSetting*> items;
        for(auto& item:archiveSettings)if(visibleSetting(item,group)){
            items.push_back(&item);
            std::string hint=ru?item.helpRu:item.helpEn;
            if(item.kind==ArchiveSetting::block)hint+=" "+memoryHint();
            names.push_back({archiveSettingLabel(item),hint});
        }
        choice=zfm::console::describedSelect(groups[group],settingHelpTitle(),names,choice,redraw);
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
            std::vector<zfm::console::DescribedItem> labels;
            std::vector<std::string> values;
            int first=0,last=9;
            if(item.kind==ArchiveSetting::block){
                labels.push_back({ru?"Авто":"Auto",(ru?"Размер зависит от уровня сжатия. ":"The compression level determines the block size. ")+memoryHint(255)});values.push_back("255");
                last=sizeof(void*)==4?6:9;
            }
            for(int n=first;n<=last;++n){
                if(item.kind==ArchiveSetting::digits && n==1)continue;
                if(item.kind==ArchiveSetting::block){
                    labels.push_back({std::to_string(1<<n)+(ru?" МиБ":" MiB"),memoryHint(n)+" "+(ru?item.helpRu:item.helpEn)});
                }else if(n==0){
                    labels.push_back({ru?"Выкл.":"Off",ru?"Открывает каждый файл отдельно, даже если его имя заканчивается числом.":"Opens each file separately, even if its name ends in a number."});
                }else{
                    const std::string prefix="part"+std::string(n-1,'0');
                    labels.push_back({prefix+"1.zpaq",(ru?"Откройте ":"Open ")+prefix+"1.zpaq"+
                        (ru?". Следующая часть — ":". The next part is ")+prefix+"2.zpaq."});
                }
                values.push_back(std::to_string(n));
            }
            auto pos=std::find(values.begin(),values.end(),value);
            int n=zfm::console::describedSelect(ru?item.ru:item.en,settingHelpTitle(),labels,pos==values.end()?0:int(pos-values.begin()),redraw);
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
