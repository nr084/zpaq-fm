// Run from a fresh test directory.
#define main fm_entry
#include "../src/zpaqfm.cpp"
#undef main
#undef NDEBUG
#include <cassert>
int main(){
    std::ofstream("sample")<<"abc";
    std::ofstream("empty");
    assert(checksumFile("empty","BLAKE3")=="af1349b9f5f9a1a6a0404dea36dcc9499bcb25c9adc112b7cc9a93cae41f3262");
    assert(checksumFile("sample","BLAKE3")=="6437b3ac38465133ffb63b75273a8db548c558465d79db03fd359c6cd5bd9d85");
    std::ofstream("big",std::ios::binary)<<std::string(2000000,'Y');
    bool stopped=false;
    try{checksumFile("big","SHA256",[](auto n){return n>0;});}
    catch(ChecksumCancelled&){stopped=true;}
    assert(stopped);
    bool changed=false;
    try{checksumFile("big","SHA1",[](auto){std::ofstream("big",std::ios::app)<<"a";return false;});}
    catch(const std::runtime_error&){changed=true;}
    assert(changed);
    for(auto& alg:checksumAlgorithms){
        auto name="Checksums"+checksumExt(alg);
        assert(createChecksums({"sample","empty","big"},name,alg,true,false,true));
        bool passed=false;
        auto result=verifyChecksums(name,&passed);
        if(!passed)std::cerr<<name<<"\n"<<result;
        assert(passed);
        std::cout<<alg<<" "<<checksumFile("sample",alg)<<" "<<checksumFile("big",alg)<<"\n";
    }
    std::ofstream("bad.sha1")<<"# comment\n123 sample\n"<<checksumFile("empty","SHA1")<<" *sample\n"
        <<checksumFile("sample","SHA1")<<" *absent\n"<<checksumFile("sample","SHA1")<<" *sample\n";
    bool ok;
    auto s=verifyChecksums("bad.sha1",&ok);
    assert(!ok && s.find("OK=1 BAD=1 MISSING=1 ERROR=1")!=s.npos);
    std::ofstream("mix.txt")<<"\xef\xbb\xbfSHA3-256 (sample) = "<<checksumFile("sample","SHA3-256")
        <<"\n"<<checksumFile("sample","SHA1")<<"  sample\n";
    verifyChecksums("mix.txt",&ok);assert(ok);
    std::ofstream("legacy.sfv")<<"352441c2  *sample\n";
    verifyChecksums("legacy.sfv",&ok);assert(ok);
    std::ofstream("comment.sfv")<<"; hi\n";
    verifyChecksums("comment.sfv",&ok);assert(!ok);
    fs::create_directory("separate");
    std::ofstream("separate/file")<<"abc";
    for(int i=0;i<2;++i)assert(createChecksums({"separate"},{},"SHA1",true,true,true));
    assert(!fs::exists("separate/file.sha1.sha1"));
    std::ofstream("keep.sha1")<<"old";
    assert(!createChecksums({"absent"},"keep.sha1","SHA1",true,false,true));
    std::string kept;std::ifstream("keep.sha1")>>kept;assert(kept=="old");
    return 0;
}