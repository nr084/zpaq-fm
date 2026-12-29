#include <thread>
#include "../src/transfer_rate.h"
// Run with tests/settings-menu.ps1. Only console input is simulated.
#define main zfm_main
#include "../src/zpaqfm.cpp"
#undef main
#undef NDEBUG
#include <cassert>
#include <deque>
std::deque<int> keys;
namespace zfm::console { int syntheticEvent(); int testWidth=91; }
int zfm::console::syntheticEvent(){assert(!keys.empty());int c=keys.front();keys.pop_front();return c;}
int main(int argc,char** argv){
    namespace a=zfm::archive;
    using namespace zfm::console;
    fs::current_path(argv[1]);
    Panel l,r;l.cwd=r.cwd=fs::current_path();
    panelMode=true;
    std::ofstream("legacy.ini")<<"Background=1\nBackgroundOpWarning=1\nConfirmDelete=1\n";
    readIni("legacy.ini",false);
    assert(enabled("ConfirmDelete") && !enabled("Background") && !enabled("BackgroundOpWarning"));
    gSettings.plugin.insert({{"KeepDeletedFiles","0"},{"DiscardPackAbort","0"},{"Threads","12"}});
    applyOptions();
    auto opts=currentOptions();
    assert(opts.keep && opts.discard && opts.threads==1);
    auto visible=[](std::string id){
        for(auto& item:archiveSettings)if(item.id==id)return visibleSetting(item,item.group);
        std::abort();
    };
    for(auto id:{"Threads","KeepDeletedFiles","VersionsDateString","UntilVersion","Color1","StoreDriveLetters"})assert(!visible(id));
    int described=0;
    for(const auto& item:archiveSettings)if(item.group>=0){
        assert(*item.helpRu && *item.helpEn);
        assert(std::string(item.helpRu)!=item.helpEn);
        ++described;
    }
    assert(described==24);
    for(const auto& item:settingsMenu)if(item.action!=SettingAction::Rule)assert(*item.hintRu && *item.hintEn);
    for(auto width:{40,91,160}){
        testWidth=width;gSettings.lang=width==160?"en":"ru";
        for(auto n:{0,1,2,4,5,6,7,8,9}){
            keys.clear();for(int i=0;i<n;++i)keys.push_back(keyDown);
            keys.insert(keys.end(),{13,27,27});
            topMenu(l,r,0,3);assert(keys.empty());
        }
    }
    for(bool ru:{true,false}){
        gSettings.lang=ru?"ru":"en";
        testWidth=ru?40:91;
        const auto entries=checksumChoices(ru);
        assert(entries.size()==12);
        for(int i=0;i<12;++i){
            assert(!entries[i].description.empty());
            keys={keyHome};
            for(int j=0;j<i;++j)keys.push_back(keyDown);
            keys.push_back(13);
            configurationDialog(l,r,0,SettingAction::Checksum);
            assert(checksumIndex()==i && keys.empty());
            keys={13};
            auto selected=zfm::console::checksumDialog(entries,{i,false,false,false},ru,[]{});
            assert(selected.algorithm==i && keys.empty());
        }
    }
    keys={13,keyDown,13,27};archiveSettingsDialog(l,r,0,0);
    assert(currentOptions().block==0);
    keys={keyEnd,13,keyDown,13,27};archiveSettingsDialog(l,r,0,2);
    assert(currentOptions().digits==2);
    keys={keyRight,13};configurationDialog(l,r,0,SettingAction::Engine);
    assert(gSettings.engine=="franz");
    keys={keyLeft,13};configurationDialog(l,r,0,SettingAction::Engine);
    assert(gSettings.engine=="classic");
    keys={13,keyDown,13,27};archiveSettingsDialog(l,r,0,1);
    assert(visible("VersionsDateString"));
    keys={13,27};archiveSettingsDialog(l,r,0,1);
    assert(!visible("VersionsDateString"));
    keys={keyDown,keyDown,13,'x',13,'y',13,13,27};
    encryptionDialog();assert(!enabled("Encrypt") && !a::newArchivePasswordSet() && keys.empty());
    keys={keyDown,keyDown,keyDown,13,keyDown,keyDown,13,'a','b','c','7',13,'a','b','c','7',13};
    topMenu(l,r,0,3);
    assert(enabled("Encrypt") && a::newArchivePasswordSet() && keys.empty());
    std::ifstream profile(configPath());
    std::string ini((std::istreambuf_iterator<char>(profile)),{});
    profile.close();
    std::istringstream lines(ini);
    for(std::string line;std::getline(lines,line);)
        assert(line.rfind("Background=",0)!=0 && line.rfind("BackgroundOpWarning=",0)!=0);
    assert(ini.find("Color.PanelBackground=")!=std::string::npos);
    assert(ini.find("abc7")==std::string::npos && ini.find("Encrypt=1")!=std::string::npos);
    std::ofstream("data.txt")<<"test";
    assert(unlock("secure.zpaq",true));
    assert(a::add("secure.zpaq","data.txt",1,"one"));
    a::forget("secure.zpaq");
    assert(a::encrypted("secure.zpaq"));
    keys={keyUp,13};encryptionDialog();
    assert(!a::newArchivePasswordSet() && enabled("Encrypt"));
    keys={27};assert(!unlock("cancel.zpaq",true));
    keys={'p',9,'p',13};assert(unlock("ask.zpaq",true) && a::hasPassword("ask.zpaq"));
    keys={keyUp,13};encryptionDialog();
    assert(!enabled("Encrypt") && unlock("ask.zpaq",true) && !a::hasPassword("ask.zpaq"));
    keys={'a','b','c','7',13};assert(unlock("secure.zpaq"));
    assert(a::add("secure.zpaq","data.txt",1,"two"));
    std::vector<std::string> names;
    assert(a::list("secure.zpaq",names) && names.size()==2 && keys.empty());
}
