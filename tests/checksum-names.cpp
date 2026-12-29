#define main zfm_main
#include "../src/zpaqfm.cpp"
#undef main

int main() {
    // Run in a new empty directory. Check actual directory entries even on NTFS.
    const std::pair<const char*, const char*> formats[] = {
        {"CRC32",".sfv"}, {"MD5",".md5"}, {"SHA1",".sha1"}, {"SHA224",".sha224"},
        {"SHA256",".sha256"}, {"SHA384",".sha384"}, {"SHA512",".sha512"},
        {"SHA3_224",".sha3-224"}, {"SHA3_256",".sha3-256"}, {"SHA3_384",".sha3-384"},
        {"SHA3_512",".sha3-512"}, {"BLAKE3",".blake3"}
    };
    for (const auto& [algorithm, extension] : formats)
        if (checksumExt(algorithm) != extension) return 1;
    if (!fs::create_directory("sample")) return 2;
    const fs::path file = "sample/file.txt";
    std::ofstream(file) << "sample";
    if (!createChecksums({file}, {}, "SHA1", true, false, true, true)) return 3;
    if (!createChecksums({file}, {}, "CRC32", true, true, true)) return 4;
    int seen = 0;
    for (const auto& entry : fs::directory_iterator("sample")) {
        const auto name = entry.path().filename().string();
        if (name == "Checksums.sha1" || name == "file.txt.sfv") ++seen;
    }
    if (seen != 2) return 5;
    fs::rename("sample/Checksums.sha1", "sample/legacy.SHA1");
    bool valid = false;
    verifyChecksums("sample/legacy.SHA1", &valid);
    return valid ? 0 : 6;
}
