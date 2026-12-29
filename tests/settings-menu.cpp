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
    gSettings.plugin={{"KeepDeletedFiles","0"},{"DiscardPackAbort","0"},{"Threads","12"}};
    applyOptions();
    auto opts=currentOptions();
    assert(opts.keep && opts.discard && opts.threads==1);
    auto visible=[](std::string id){
        for(auto& item:archiveSettings)if(item.id==id)return visibleSetting(item,item.group);
        std::abort();
    };
    for(auto id:{"Threads","KeepDeletedFiles","VersionsDateString","UntilVersion","BackgroundOpWarning","Color1","StoreDriveLetters"})assert(!visible(id));
    int described=0;
    for(const auto& item:archiveSettings)if(item.group>=0){
        assert(*item.helpRu && *item.helpEn);
        assert(std::string(item.helpRu)!=item.helpEn);
        ++described;
    }
    assert(described==26);
    for(auto width:{40,91,160}){
        testWidth=width;gSettings.lang=width==160?"en":"ru";
        for(auto n:{0,1,2,4,5,6}){
            keys.clear();for(int i=0;i<n;++i)keys.push_back(keyDown);
            keys.insert(keys.end(),{13,27,27});
            topMenu(l,r,0,3);assert(keys.empty());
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
    assert(ini.find("abc7")==std::string::npos && ini.find("Encrypt=1")!=std::string::npos);
    std::ofstream("data.txt")<<"test";
    assert(unlock("secure.zpaq",true));
    auto worker=a::workerContext("secure.zpaq");
    a::forget("secure.zpaq");
    assert(std::async(std::launch::async,[&]{
        worker();return a::add("secure.zpaq","data.txt",1,"one");
    }).get());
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
