// Run from a fresh test directory. Link like desktop-audit.cpp.
#define main fm_main
#include "../src/zpaqfm.cpp"
#undef main
#define REQUIRE(x) do {if(!(x))throw std::runtime_error("line "+std::to_string(__LINE__)+": "+#x);}while(false)
static std::string bytes(const fs::path& p){
    std::ifstream s(p,std::ios::binary);
    return {std::istreambuf_iterator<char>(s),{}};
}
int main()try{
    namespace a=zfm::archive;
    REQUIRE(fs::create_directory("case"));
    fs::current_path("case");
    gSettings.plugin={{"Threads","2"},{"BlockSize","0"},{"ForceAddIdenticalFiles","1"},
        {"Background","1"},{"BackgroundOpWarning","0"}};
    applyOptions();
    std::ofstream("one.txt")<<"first";
    std::ofstream("keep.txt")<<"keep";
    std::ofstream("large.bin",std::ios::binary)<<std::string(3200000,'k');
    a::Stats stats;
    auto sources=collectSources("a.zpaq",{"one.txt","keep.txt","large.bin"});
    REQUIRE(a::pack("a.zpaq",sources,1,stats));
    REQUIRE(stats.blocks==4 && stats.reused>0);
    auto before=bytes("a.zpaq");
    std::ofstream("one.txt")<<"second";
    a::Stats stopped;
    REQUIRE(!a::pack("a.zpaq",sources,1,stopped,[](auto done,auto){return done>500000;}));
    REQUIRE(bytes("a.zpaq")==before);
    REQUIRE(a::verify("a.zpaq"));
    REQUIRE(a::add("a.zpaq","one.txt",1));
    REQUIRE(a::removeEntries("a.zpaq",{"keep.txt"}));
    std::string pattern((1<<20)-4096-12,'x');
    pattern.back()='A';
    std::ofstream("boundary.bin",std::ios::binary)<<pattern<<"BC";
    REQUIRE(a::add("boundary.zpaq","boundary.bin",1));
    REQUIRE(a::search("boundary.zpaq","ABC").size()==1);
    REQUIRE(a::search("boundary.zpaq","ABD").empty());
    std::cout<<"cancel and retry OK\n";
    for(auto k:{"ShowAllVersions","ShowVersionsAsDate","ShowArchiveDefaultView",
                "DefaultViewIncludeDeleted","CustomUntilListing"})gSettings.plugin[k]="1";
    gSettings.plugin["DefaultViewDirName"]="All";
    applyOptions();
    std::vector<a::Entry> entries;
    REQUIRE(a::listDirectory("a.zpaq","",entries) && entries.size()==5);
    REQUIRE(a::listDirectory("a.zpaq","All/",entries) && entries.size()==3);
    REQUIRE(a::listDirectory("a.zpaq","_Until/",entries) && entries.size()==3);
    gSettings.plugin["ShowVersionsAsDate"]="0";
    applyOptions();
    REQUIRE(a::listDirectory("a.zpaq","00000002/",entries) && entries.size()==1);
    auto chosen=a::selectNames("a.zpaq","",{"00000001","00000002"});
    REQUIRE(a::extractSelected("a.zpaq","out",chosen,"",{},true));
    REQUIRE(bytes("out/00000001/one.txt")=="first");
    REQUIRE(bytes("out/00000002/one.txt")=="second");
    gSettings.plugin["FullStateExtraction"]="1";
    applyOptions();
    REQUIRE(a::listDirectory("a.zpaq","00000002/",entries) && entries.size()==3);
    std::cout<<"history view OK\n";
    gSettings.plugin["ShowAllVersions"]="0";
    applyOptions();
    a::password("new.zpaq","secret");
    REQUIRE(queueJob("new.zpaq","new.zpaq",true,[sources](auto& stop,auto& stats){
        return a::pack("new.zpaq",sources,1,stats,stop);
    }));
    a::forget("new.zpaq");
    REQUIRE(queueJob("a.zpaq","async",false,[](auto& stop,auto&){
        return a::extract("a.zpaq","async",stop);
    }));
    gSettings.engine="franz";applyOptions();
    for(auto& task:jobs)REQUIRE(task->result.get());
    jobs.clear();
    REQUIRE(a::encrypted("new.zpaq"));
    a::password("new.zpaq","secret");
    REQUIRE(a::verify("new.zpaq"));
    REQUIRE(bytes("async/one.txt")=="second");
    REQUIRE(!fs::exists("async/keep.txt"));
    std::cout<<"concurrent pack, extract and isolated password OK\n";
    REQUIRE(a::add("new.zpaq","keep.txt",6));
    REQUIRE(a::verify("new.zpaq"));
    gSettings.plugin["AlwaysStoreFullPaths"]="1";
    applyOptions();
    REQUIRE(builtinAdd("absolute.zpaq","one.txt"));
    REQUIRE(a::extract("absolute.zpaq","absolute"));
    REQUIRE(bytes(fs::path("absolute")/fs::absolute("one.txt").relative_path())=="second");
    gSettings.plugin["AlwaysStoreFullPaths"]="0";
#ifdef _WIN32
    std::ofstream("one.txt:comment")<<"stream";
    REQUIRE(bytes("one.txt:comment")=="stream");
    gSettings.plugin["StoreAds"]="1";gSettings.plugin["ExtractAds"]="1";applyOptions();
    REQUIRE(builtinAdd("streams.zpaq","one.txt"));
    REQUIRE(a::extract("streams.zpaq","streams"));
    REQUIRE(bytes("streams/one.txt:comment")=="stream");
    REQUIRE(bytes("streams/one.txt")=="second");
    std::cout<<"NTFS ADS OK\n";
#endif
    std::cout<<"PASS\n";return 0;
}catch(std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
