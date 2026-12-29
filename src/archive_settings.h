// Single source of truth for WCX import, the bilingual F9 menu and --set.
struct ArchiveSetting {
    int group;const char *id,*initial,*ru,*en;
    enum Type{toggle,threads,block,digits,text,number,rgb} kind=toggle;
};
// Negative groups are profile/CLI compatibility keys, never menu entries.
static bool panelMode=false;
static const ArchiveSetting archiveSettings[]={
    {-1,"Threads","1","","",ArchiveSetting::threads},
    {0,"BlockSize","255","Размер блока","Block size",ArchiveSetting::block},
    {-1,"BlockSizeOvr","0","",""},
    {0,"ForceAddIdenticalFiles","0","Сравнивать содержимое файлов","Compare contents even if dates match"},
    {-1,"KeepDeletedFiles","1","",""},
    {0,"AlwaysStoreFullPaths","0","Записывать полные пути","Store full paths"},
#ifdef _WIN32
    {0,"StoreDriveLetters","0","Сохранять диск или имя сервера","Store drive or server name"},
    {0,"StoreAds","0","Записывать потоки NTFS","Store NTFS streams"},
#endif
    {-1,"Encrypt","0","",""},
    {1,"ShowAllVersions","0","Показывать все версии","Show all versions"},
    {1,"ShowVersionsAsDate","0","Называть версии по дате","Use dates as version names"},
    {1,"VersionsDateString","$Y-$M-$D-$h-$m-$s","Шаблон даты UTC","UTC date template",ArchiveSetting::text},
    {1,"ShowArchiveDefaultView","0","Папка текущего состояния","Latest state folder"},
    {1,"DefaultViewDirName","00000000","Имя папки текущего состояния","Latest folder name",ArchiveSetting::text},
    {1,"DefaultViewIncludeDeleted","0","Включать удалённые файлы","Include deleted in latest folder"},
    {1,"MaskEmptyVersions","0","Скрывать пустые версии","Hide empty versions"},
    {1,"FullStateExtraction","0","Показывать снимки целиком","Full snapshots instead of changes"},
    {1,"CustomUntilListing","0","Добавить папку для одной версии","Custom snapshot folder"},
    {1,"CustomUntilDirName","_Until","Имя папки версии","Snapshot folder name",ArchiveSetting::text},
    {1,"UntilVersion","1","Номер версии для папки","Snapshot number",ArchiveSetting::number},
    {0,"RollbackSupport","0","Выбирать базовую версию для F2","Ask for base version when updating"},
    {2,"VerifyWritten","0","Проверять запись (SHA1)","Verify written files (SHA1)"},
    {2,"SetDirDates","1","Восстанавливать даты каталогов","Restore directory timestamps"},
    {2,"MaskDriveLetters","1","Скрывать диск или имя сервера","Mask drive or server name"},
#ifdef _WIN32
    {2,"ExtractAds","0","Извлекать потоки NTFS","Restore NTFS streams"},
#endif
    {2,"MultiPartDigits","0","Нумерация томов","Volume numbering",ArchiveSetting::digits},
    {-1,"SupportTextSearch","1","",""},
    {-1,"RememberPassword","0","",""},
    {-1,"Color1","255","","",ArchiveSetting::rgb},
    {-1,"Color2","16711680","","",ArchiveSetting::rgb},
    {3,"Background","0","Упаковка и извлечение в фоне","Pack and extract in background"},
    {0,"MemoryWarning","1","Предупреждать о расходе памяти","Warn about high memory use"},
    {3,"BackgroundOpWarning","1","Подтверждать параллельный запуск","Confirm concurrent background jobs"},
    {-1,"DiscardPackAbort","1","",""},
    {0,"CompressionBlockStats","0","Статистика после упаковки","Show compression statistics"}
};
static bool validOption(const ArchiveSetting& item,const std::string& value){
    if(item.kind==ArchiveSetting::text)return !value.empty() && value.size()<=128 &&
        value!="." && value!=".." && value.find_first_of("\\/:*?\"<>|")==std::string::npos &&
        std::none_of(value.begin(),value.end(),[](unsigned char c){return c<32;});
    if(value.empty() || value.size()>8 || value.find_first_not_of("0123456789")!=std::string::npos)return false;
    int n=std::stoi(value);
    switch(item.kind){
        case ArchiveSetting::threads:return n>=1 && n<=256;
        case ArchiveSetting::block:return n<=11 || n==255;
        case ArchiveSetting::digits:return n==0 || (n>=2 && n<=9);
        case ArchiveSetting::number:return n>0;
        case ArchiveSetting::rgb:return n<=16777215;
        default:return value=="0" || value=="1";
    }
}
static bool importOption(const std::string& key,const std::string& value){
    for(auto& item:archiveSettings)if(key==item.id){
        if(!validOption(item,value))return false;
        gSettings.plugin[key]=value;
        return true;
    }
    return false;
}
static bool enabled(const char* key){auto it=gSettings.plugin.find(key);return it!=gSettings.plugin.end() && it->second=="1";}
static zfm::archive::Options currentOptions(){
    auto& p=gSettings.plugin;
    for(auto& item:archiveSettings)if(!validOption(item,p[item.id]))p[item.id]=item.initial;
    zfm::archive::Options o;
    o.threads=panelMode?1:std::min(std::stoi(p["Threads"]),sizeof(void*)==4?2:32);
    o.block=std::stoi(p["BlockSize"]);
    if(panelMode && o.block>(sizeof(void*)==4?6u:9u))o.block=255;
    o.digits=std::stoi(p["MultiPartDigits"]);
    o.force=enabled("ForceAddIdenticalFiles");o.keep=enabled("KeepDeletedFiles");
    // F2 is additive. Only explicit deletion (F8) removes other entries.
    if(panelMode)o.keep=true;
    o.discard=panelMode || enabled("DiscardPackAbort");o.directoryDates=enabled("SetDirDates");
    o.verifyWritten=enabled("VerifyWritten");
    o.maskDrives=enabled("MaskDriveLetters");o.fullPaths=enabled("AlwaysStoreFullPaths");
#ifdef _WIN32
    o.storeAds=enabled("StoreAds");o.extractAds=enabled("ExtractAds");o.drives=enabled("StoreDriveLetters");
#endif
    o.all=enabled("ShowAllVersions");o.asDate=enabled("ShowVersionsAsDate");
    o.showLatest=enabled("ShowArchiveDefaultView");
    o.deleted=o.all && o.showLatest && enabled("DefaultViewIncludeDeleted");
    o.hideEmpty=enabled("MaskEmptyVersions");o.fullState=enabled("FullStateExtraction");
    o.custom=enabled("CustomUntilListing");o.untilVersion=std::stoi(p["UntilVersion"]);
    o.format=p["VersionsDateString"];o.latest=p["DefaultViewDirName"];o.until=p["CustomUntilDirName"];
    return o;
}
static void applyOptions(){
    auto opts=currentOptions();
    zfm::archive::configure(opts);zfm::archive::setEngine(gSettings.engine);
}
