// Single source of truth for WCX import, the bilingual F9 menu and --set.
struct ArchiveSetting {
    int group;const char *id,*initial,*ru,*en;
    enum Type{toggle,threads,block,digits,text,number,rgb} kind=toggle;
    const char *helpRu="", *helpEn="";
};
// Negative groups are profile/CLI compatibility keys, never menu entries.
static bool panelMode=false;
static const ArchiveSetting archiveSettings[]={
    {-1,"Threads","1","","",ArchiveSetting::threads},
    {0,"BlockSize","255","Размер блока","Block size",ArchiveSetting::block,
        "Большие блоки требуют больше памяти. Если сомневаетесь, оставьте «Авто».",
        "Larger blocks need more memory. Choose Auto if unsure."},
    {-1,"BlockSizeOvr","0","",""},
    {0,"ForceAddIdenticalFiles","0","Сравнивать содержимое файлов","Compare contents even if dates match",ArchiveSetting::toggle,
        "Проверяет содержимое, даже если размер и дата совпадают. Полезно, если редактор сохраняет дату файла.",
        "Reads files even when size and date match. Useful if your editor preserves file dates."},
    {-1,"KeepDeletedFiles","1","",""},
    {0,"AlwaysStoreFullPaths","0","Записывать полные пути","Store full paths",ArchiveSetting::toggle,
        "Сохраняет весь путь от корня диска. Выключите, чтобы в архив вошли только выбранные папки и файлы.",
        "Stores paths from the drive root. Turn off to keep just the selected files and folders."},
#ifdef _WIN32
    {0,"StoreDriveLetters","0","Сохранять диск или имя сервера","Store drive or server name",ArchiveSetting::toggle,
        "Добавляет к полному пути букву диска или имя сетевого сервера. Помогает различать одинаковые пути на разных дисках.",
        "Includes the drive letter or server name in full paths. This distinguishes identical paths on different drives."},
    {0,"StoreAds","0","Записывать потоки NTFS","Store NTFS streams",ArchiveSetting::toggle,
        "Сохраняет дополнительные данные NTFS вместе с файлом, например метку о скачивании из интернета.",
        "Saves extra NTFS data with each file, such as a mark that it was downloaded from the internet."},
#endif
    {-1,"Encrypt","0","",""},
    {1,"ShowAllVersions","0","Показывать все версии","Show all versions",ArchiveSetting::toggle,
        "Открывает каждую версию архива как папку. Выключите, чтобы видеть только последнее состояние.",
        "Shows each archive version as a folder. Turn off to see only the latest files."},
    {1,"ShowVersionsAsDate","0","Называть версии по дате","Use dates as version names",ArchiveSetting::toggle,
        "Вместо номера версии показывает дату и время её создания по UTC. Часовой пояс компьютера не учитывается.",
        "Names version folders by their creation date and time in UTC instead of a number. Local time zones do not apply."},
    {1,"VersionsDateString","$Y-$M-$D-$h-$m-$s","Шаблон даты UTC","UTC date template",ArchiveSetting::text,
        "$Y, $M, $D — год, месяц и день. $h, $m, $s — часы, минуты и секунды. Например, $Y-$M-$D.",
        "Use $Y, $M and $D for year, month and day. Use $h, $m and $s for hours, minutes and seconds. Try $Y-$M-$D."},
    {1,"ShowArchiveDefaultView","0","Папка текущего состояния","Latest state folder",ArchiveSetting::toggle,
        "Добавляет рядом с версиями папку со всеми файлами последней версии. Копии в архиве не создаются.",
        "Adds a folder with all files from the latest version alongside the history. No extra copies are stored."},
    {1,"DefaultViewDirName","00000000","Имя папки текущего состояния","Latest folder name",ArchiveSetting::text,
        "Как назвать папку с последней версией, например «Сейчас». Имена внутри архива останутся прежними.",
        "Choose a name such as Latest for the current files folder. Names inside the archive stay the same."},
    {1,"DefaultViewIncludeDeleted","0","Включать удалённые файлы","Include deleted in latest folder",ArchiveSetting::toggle,
        "В папке текущего состояния также будут видны ранее удалённые файлы. Их можно извлечь клавишей F5.",
        "Also shows previously deleted files in the latest state folder. Press F5 to recover them."},
    {1,"MaskEmptyVersions","0","Скрывать пустые версии","Hide empty versions",ArchiveSetting::toggle,
        "Скрывает версии, в которых ничего не изменилось. История архива сохраняется.",
        "Hides versions with no changes. The archive still keeps the full history."},
    {1,"FullStateExtraction","0","Показывать снимки целиком","Full snapshots instead of changes",ArchiveSetting::toggle,
        "В каждой версии показывает все файлы на тот момент. Если выключить, видны только изменения этой версии.",
        "Shows every file as it was at that point in time. Turn off to see only the changes made in each version."},
    {1,"CustomUntilListing","0","Добавить папку для одной версии","Custom snapshot folder",ArchiveSetting::toggle,
        "Добавляет отдельную папку для выбранной версии. Удобно, если часто возвращаетесь к одной дате.",
        "Adds a shortcut folder for a specific version. Useful if you often return to the same point in time."},
    {1,"CustomUntilDirName","_Until","Имя папки версии","Snapshot folder name",ArchiveSetting::text,
        "Введите имя папки для быстрого доступа к выбранной версии, например «До обновления».",
        "Name the shortcut to your chosen version, for example Before update."},
    {1,"UntilVersion","1","Номер версии для папки","Snapshot number",ArchiveSetting::number,
        "Введите номер версии из истории архива, начиная с 1. Если такой версии нет, папка не появится.",
        "Enter a version number from the archive history, starting at 1. The folder appears only if that version exists."},
    {0,"RollbackSupport","0","Выбирать базовую версию для F2","Ask for base version when updating",ArchiveSetting::toggle,
        "F2 спросит, к какой версии добавить файлы. 0 — последняя. При выборе ранней версии последующие изменения останутся только в истории.",
        "F2 asks which version to build on. Use 0 for the latest. If you choose an older version, later changes remain only in history."},
    {2,"VerifyWritten","0","Проверять запись (SHA1)","Verify written files (SHA1)",ArchiveSetting::toggle,
        "Перед заменой файла повторно читает распакованные данные и сверяет SHA1. Так можно заметить ошибку записи, но распаковка займёт больше времени.",
        "Reads extracted data back and checks SHA1 before replacing the file. This can catch write errors but takes extra time."},
    {2,"SetDirDates","1","Восстанавливать даты каталогов","Restore directory timestamps",ArchiveSetting::toggle,
        "Возвращает папкам дату и время изменения из архива после записи файлов. Работает, если эти данные сохранены.",
        "Restores folder modification times after extracting files, if the archive contains those times."},
    {2,"MaskDriveLetters","1","Скрывать диск или имя сервера","Mask drive or server name",ArchiveSetting::toggle,
        "Скрывает начальную часть пути с диском или сервером. Например, C:/Фото станет Фото.",
        "Hides the drive or server prefix. For example, C:/Photos becomes Photos."},
#ifdef _WIN32
    {2,"ExtractAds","0","Извлекать потоки NTFS","Restore NTFS streams",ArchiveSetting::toggle,
        "Восстанавливает дополнительные данные NTFS вместе с файлом. Для этого диск назначения должен поддерживать потоки NTFS.",
        "Restores extra NTFS data saved with the file. The destination must support NTFS streams."},
#endif
    {2,"MultiPartDigits","0","Нумерация томов","Volume numbering",ArchiveSetting::digits,
        "Для архива из нескольких частей выберите пример с подходящим номером и откройте первую часть. Все части должны лежать рядом.",
        "For an archive split into parts, choose the matching number pattern and open the first part. Keep all parts together."},
    {-1,"SupportTextSearch","1","",""},
    {-1,"RememberPassword","0","",""},
    {-1,"Color1","255","","",ArchiveSetting::rgb},
    {-1,"Color2","16711680","","",ArchiveSetting::rgb},
    {3,"Background","0","Упаковка и извлечение в фоне","Pack and extract in background",ArchiveSetting::toggle,
        "Продолжайте работать в панелях во время упаковки или распаковки. Нажмите B, чтобы посмотреть или отменить задания.",
        "Keep using the panels while packing or extracting. Press B to view or cancel jobs."},
    {0,"MemoryWarning","1","Предупреждать о расходе памяти","Warn about high memory use",ArchiveSetting::toggle,
        "Спрашивает, продолжать ли упаковку, если по оценке потребуется от 1 ГиБ памяти. Уменьшите блок, чтобы снизить расход.",
        "Asks before packing if estimated memory use reaches 1 GiB. Smaller blocks can reduce memory use."},
    {3,"BackgroundOpWarning","1","Подтверждать параллельный запуск","Confirm concurrent background jobs",ArchiveSetting::toggle,
        "Если задание уже выполняется, программа спросит, запускать ли ещё одно. Одновременная запись в один архив всегда запрещена.",
        "Asks before starting another job while one is running. Two jobs can never write to the same archive at once."},
    {-1,"DiscardPackAbort","1","",""},
    {0,"CompressionBlockStats","0","Статистика после упаковки","Show compression statistics",ArchiveSetting::toggle,
        "Показывает объём записанных и повторно использованных данных. Для фоновых заданий показывает число записанных блоков.",
        "Shows how much data was written and reused. For background jobs, shows the number of blocks written."}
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
