#pragma once
struct Sha224Ctx {
    uint32_t h[8] = {0xc1059ed8, 0x367cd507, 0x3070dd17, 0xf70e5939,
                     0xffc00b31, 0x68581511, 0x64f98fa7, 0xbefa4fa4};
    uint64_t bits = 0;
    std::vector<unsigned char> b;
    static uint32_t R(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
    void block(const unsigned char *p) {
        static const uint32_t k[64] = {
            0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
            0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
            0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
            0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
            0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
            0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
            0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
            0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
        uint32_t w[64];
        for (int i = 0; i < 16; ++i)
            w[i] = (uint32_t(p[i * 4]) << 24) | (uint32_t(p[i * 4 + 1]) << 16) |
                   (uint32_t(p[i * 4 + 2]) << 8) | p[i * 4 + 3];
        for (int i = 16; i < 64; ++i) {
            uint32_t s0 = R(w[i - 15], 7) ^ R(w[i - 15], 18) ^ (w[i - 15] >> 3),
                     s1 = R(w[i - 2], 17) ^ R(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = h[0], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7], bb = h[1];
        for (int i = 0; i < 64; ++i) {
            uint32_t S1 = R(e, 6) ^ R(e, 11) ^ R(e, 25), ch = (e & f) ^ (~e & g),
                     t1 = hh + S1 + ch + k[i] + w[i], S0 = R(a, 2) ^ R(a, 13) ^ R(a, 22),
                     maj = (a & bb) ^ (a & c) ^ (bb & c), t2 = S0 + maj;
            hh = g;
            g = f;
            f = e;
            e = d + t1;
            d = c;
            c = bb;
            bb = a;
            a = t1 + t2;
        }
        h[0] += a;
        h[1] += bb;
        h[2] += c;
        h[3] += d;
        h[4] += e;
        h[5] += f;
        h[6] += g;
        h[7] += hh;
    }
    void update(const unsigned char *p, size_t n) {
        bits += n * 8;
        while (n) {
            size_t take = std::min(n, 64 - b.size());
            b.insert(b.end(), p, p + take);
            p += take;
            n -= take;
            if (b.size() == 64) {
                block(b.data());
                b.clear();
            }
        }
    }
    std::string finish() {
        b.push_back(0x80);
        while (b.size() != 56) {
            if (b.size() == 64) {
                block(b.data());
                b.clear();
            }
            b.push_back(0);
        }
        for (int i = 7; i >= 0; --i)
            b.push_back((unsigned char)(bits >> (i * 8)));
        block(b.data());
        static const char *x = "0123456789abcdef";
        std::string o;
        for (int i = 0; i < 7; ++i)
            for (int j = 3; j >= 0; --j) {
                unsigned char c = (h[i] >> (j * 8));
                o += x[c >> 4];
                o += x[c & 15];
            }
        return o;
    }
};
static inline uint32_t b3rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
static void b3g(uint32_t *v, int a, int b, int c, int d, uint32_t x, uint32_t y) {
    v[a] = v[a] + v[b] + x;
    v[d] = b3rotr(v[d] ^ v[a], 16);
    v[c] += v[d];
    v[b] = b3rotr(v[b] ^ v[c], 12);
    v[a] = v[a] + v[b] + y;
    v[d] = b3rotr(v[d] ^ v[a], 8);
    v[c] += v[d];
    v[b] = b3rotr(v[b] ^ v[c], 7);
}
static std::array<uint32_t, 16> b3compress(const std::array<uint32_t, 8> &cv,
                                           const std::array<uint32_t, 16> &m, uint64_t counter, uint32_t len,
                                           uint32_t flags) {
    static const uint32_t iv[8] = {0x6A09E667, 0xBB67AE85, 0x3C6EF372, 0xA54FF53A,
                                   0x510E527F, 0x9B05688C, 0x1F83D9AB, 0x5BE0CD19};
    static const int p[7][16] = {{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15},
                                 {2, 6, 3, 10, 7, 0, 4, 13, 1, 11, 12, 5, 9, 14, 15, 8},
                                 {3, 4, 10, 12, 13, 2, 7, 14, 6, 5, 9, 0, 11, 15, 8, 1},
                                 {10, 7, 12, 9, 14, 3, 13, 15, 4, 0, 11, 2, 5, 8, 1, 6},
                                 {12, 13, 9, 11, 15, 10, 14, 8, 7, 2, 5, 3, 0, 1, 6, 4},
                                 {9, 14, 11, 5, 8, 12, 15, 1, 13, 3, 0, 10, 2, 6, 4, 7},
                                 {11, 15, 5, 0, 1, 9, 8, 6, 14, 10, 2, 12, 3, 4, 7, 13}};
    std::array<uint32_t, 16> v;
    for (int i = 0; i < 8; ++i)
        v[i] = cv[i];
    for (int i = 0; i < 4; ++i)
        v[i + 8] = iv[i];
    v[12] = (uint32_t)counter;
    v[13] = (uint32_t)(counter >> 32);
    v[14] = len;
    v[15] = flags;
    for (int r = 0; r < 7; ++r) {
        auto &s = p[r];
        b3g(v.data(), 0, 4, 8, 12, m[s[0]], m[s[1]]);
        b3g(v.data(), 1, 5, 9, 13, m[s[2]], m[s[3]]);
        b3g(v.data(), 2, 6, 10, 14, m[s[4]], m[s[5]]);
        b3g(v.data(), 3, 7, 11, 15, m[s[6]], m[s[7]]);
        b3g(v.data(), 0, 5, 10, 15, m[s[8]], m[s[9]]);
        b3g(v.data(), 1, 6, 11, 12, m[s[10]], m[s[11]]);
        b3g(v.data(), 2, 7, 8, 13, m[s[12]], m[s[13]]);
        b3g(v.data(), 3, 4, 9, 14, m[s[14]], m[s[15]]);
    }
    for (int i = 0; i < 8; ++i) {
        v[i] ^= v[i + 8];
        v[i + 8] ^= cv[i];
    }
    return v;
}
struct B3Output {
    std::array<uint32_t, 8> cv;
    std::array<uint32_t, 16> block;
    uint64_t counter;
    uint32_t len, flags;
};
static std::array<uint32_t, 8> b3chunk(const std::vector<unsigned char> &d, size_t off, size_t n, uint64_t no,
                                       B3Output *last) {
    std::array<uint32_t, 8> cv = {0x6A09E667, 0xBB67AE85, 0x3C6EF372, 0xA54FF53A,
                                  0x510E527F, 0x9B05688C, 0x1F83D9AB, 0x5BE0CD19};
    size_t blocks = (n + 63) / 64;
    if (!blocks)
        blocks = 1;
    for (size_t bi = 0; bi < blocks; ++bi) {
        size_t take = std::min<size_t>(64, n - bi * 64);
        std::array<uint32_t, 16> m{};
        for (size_t j = 0; j < take; ++j)
            m[j / 4] |= uint32_t(d[off + bi * 64 + j]) << ((j % 4) * 8);
        uint32_t fl = (bi == 0 ? 1 : 0) | (bi + 1 == blocks ? 2 : 0);
        if (bi + 1 == blocks && last)
            *last = {cv, m, no, (uint32_t)take, fl};
        auto out = b3compress(cv, m, no, (uint32_t)take, fl);
        for (int i = 0; i < 8; ++i)
            cv[i] = out[i];
    }
    return cv;
}

// Incremental BLAKE3. Keep the final chunk unmerged until the root is known.
class Blake3 {
    using CV = std::array<uint32_t, 8>;
    std::vector<unsigned char> chunk;
    std::vector<CV> stack;
    uint64_t count = 0;
    static B3Output parent(const CV &left, const CV &right) {
        B3Output out{
            {0x6A09E667, 0xBB67AE85, 0x3C6EF372, 0xA54FF53A, 0x510E527F, 0x9B05688C, 0x1F83D9AB, 0x5BE0CD19},
            {},
            0,
            64,
            4};
        std::copy(left.begin(), left.end(), out.block.begin());
        std::copy(right.begin(), right.end(), out.block.begin() + 8);
        return out;
    }
    static CV compress(const B3Output &node, uint32_t extra = 0) {
        auto words = b3compress(node.cv, node.block, node.counter, node.len, node.flags | extra);
        CV cv;
        std::copy_n(words.begin(), 8, cv.begin());
        return cv;
    }

  public:
    void update(const unsigned char *data, size_t n) {
        while (n) {
            if (chunk.size() == 1024) {
                auto cv = b3chunk(chunk, 0, 1024, count, nullptr);
                for (auto k = ++count; !(k & 1); k >>= 1) {
                    cv = compress(parent(stack.back(), cv));
                    stack.pop_back();
                }
                stack.push_back(cv);
                chunk.clear();
            }
            size_t len = std::min(n, 1024 - chunk.size());
            chunk.insert(chunk.end(), data, data + len);
            data += len;
            n -= len;
        }
    }
    std::string finish() {
        B3Output root{};
        auto cv = b3chunk(chunk, 0, chunk.size(), count, &root);
        while (!stack.empty()) {
            root = parent(stack.back(), cv);
            stack.pop_back();
            if (!stack.empty())
                cv = compress(root);
        }
        auto words = compress(root, 8);
        unsigned char bytes[32];
        for (unsigned i = 0; i < 32; ++i)
            bytes[i] = words[i / 4] >> (8 * (i % 4));
        return zfm::hash::hex_bytes(bytes, 32);
    }
};
class Crc32 {
    uint32_t value = ~0u;

  public:
    void update(const unsigned char *data, size_t n) {
        static const auto t = [] {
            std::array<std::array<uint32_t, 256>, 8> table{};
            for (unsigned i = 0; i < 256; ++i) {
                auto x = i;
                for (auto &row : table) {
                    for (int bit = 0; bit < 8; ++bit)
                        x = (x >> 1) ^ ((x & 1) ? 0xedb88320u : 0);
                    row[i] = x;
                }
            }
            return table;
        }();
        while (n >= 8) {
            const auto v = value;
            value = t[7][data[0] ^ (v & 255)] ^ t[6][data[1] ^ ((v >> 8) & 255)] ^
                    t[5][data[2] ^ ((v >> 16) & 255)] ^ t[4][data[3] ^ (v >> 24)] ^ t[3][data[4]] ^
                    t[2][data[5]] ^ t[1][data[6]] ^ t[0][data[7]];
            n -= 8;
            data += 8;
        }
        while (n--)
            value = t[0][(value ^ *data++) & 255] ^ (value >> 8);
    }
    std::string finish() {
        unsigned char out[4];
        for (int i = 0; i < 4; ++i)
            out[i] = (~value) >> (24 - i * 8);
        return zfm::hash::hex_bytes(out, 4);
    }
};
static std::string normalizedAlgorithm(std::string name) {
    std::string key;
    for (unsigned char c : name)
        if (c != '-' && c != '_')
            key += char(std::toupper(c));
    if (key == "SFV" || key=="CRC")
        return "CRC32";
    if (key.size() == 7 && key.substr(0, 4) == "SHA3")
        key.insert(4, "_");
    for (auto &a : checksumAlgorithms)
        if (key == a)
            return key;
    return {};
}
static size_t digestLength(const std::string &alg) {
    if (alg == "CRC32")
        return 8;
    if (alg == "MD5")
        return 32;
    if (alg == "SHA1")
        return 40;
    if (alg == "BLAKE3")
        return 64;
    if (alg.empty())
        return 0;
    return std::stoul(alg.substr(alg.size() - 3)) / 4;
}
struct ChecksumCancelled {};
using CheckTick = std::function<bool(uint64_t)>;
#ifdef _WIN32
struct CngDigest {
    struct Providers {
        std::map<std::string, BCRYPT_ALG_HANDLE> handles;
        ~Providers() {
            for (auto &it : handles)
                if (it.second)
                    BCryptCloseAlgorithmProvider(it.second, 0);
        }
    };
    BCRYPT_HASH_HANDLE hash = nullptr;
    ~CngDigest() {
        if (hash)
            BCryptDestroyHash(hash);
    }
    bool open(const std::string &alg) {
        static thread_local Providers providers;
        auto &provider = providers.handles[alg];
        if (!provider) {
            std::wstring name(alg.begin(), alg.end());
            std::replace(name.begin(), name.end(), L'_', L'-');
            if (BCryptOpenAlgorithmProvider(&provider, name.c_str(), nullptr, 0))
                return false;
        }
        return BCryptCreateHash(provider, &hash, nullptr, 0, nullptr, 0, 0) == 0;
    }
};
#endif
static std::string checksumFile(const fs::path &path, const std::string &algorithm,
                                const CheckTick &stop = {}) {
    const auto alg = normalizedAlgorithm(algorithm);
    if (alg.empty() || !fs::is_regular_file(path))
        throw std::runtime_error("Invalid checksum input");
    const auto stamp = fs::last_write_time(path);
    const auto size = fs::file_size(path);
    std::ifstream in(path, std::ios::binary);
    if (!in)
        throw std::runtime_error("Cannot open file");
    auto read = [&](auto update) {
        static thread_local std::vector<unsigned char> buffer(256 * 1024);
        uint64_t readBytes = 0;
        while (readBytes < size) {
            const auto n = size_t(std::min<uint64_t>(size - readBytes, buffer.size()));
            if (!in.read(reinterpret_cast<char *>(buffer.data()), n))
                throw std::runtime_error("Short read");
            update(buffer.data(), n);
            readBytes += n;
            if (stop && stop(n))
                throw ChecksumCancelled{};
        }
        if (in.get() != -1 || in.bad() || fs::file_size(path) != size || fs::last_write_time(path) != stamp)
            throw std::runtime_error("File changed during hashing");
    };
    auto compute = [&](auto ctx) {
        read([&](unsigned char *p, size_t n) { ctx.update(p, n); });
        return ctx.finish();
    };
    if (alg == "CRC32")
        return compute(Crc32{});
    if (alg == "BLAKE3")
        return compute(Blake3{});
    if (alg == "SHA224")
        return compute(Sha224Ctx{});
#ifdef _WIN32
    CngDigest cng;
    if (cng.open(alg)) {
        read([&](unsigned char *p, size_t n) {
            if (BCryptHashData(cng.hash, p, ULONG(n), 0))
                throw std::runtime_error("BCryptHashData");
        });
        unsigned char bytes[64];
        auto n = digestLength(alg) / 2;
        if (BCryptFinishHash(cng.hash, bytes, ULONG(n), 0))
            throw std::runtime_error("BCryptFinishHash");
        return zfm::hash::hex_bytes(bytes, n);
    }
#endif
    if (alg == "SHA1") {
        libzpaq::SHA1 ctx;
        read([&](unsigned char *p, size_t n) { ctx.write((char *)p, int(n)); });
        return zfm::hash::hex_bytes((const unsigned char *)ctx.result(), 20);
    }
    if (alg == "SHA256") {
        libzpaq::SHA256 ctx;
        read([&](unsigned char *p, size_t n) {
            for (size_t i = 0; i < n; ++i)
                ctx.put(p[i]);
        });
        return zfm::hash::hex_bytes((const unsigned char *)ctx.result(), 32);
    }
    if (alg == "MD5")
        return compute(zfm::hash::Md5{});
    if (alg == "SHA384" || alg == "SHA512")
        return compute(zfm::hash::Sha512{alg == "SHA384"});
    const auto n = digestLength(alg) / 2;
    return compute(zfm::hash::Sha3{200 - 2 * n, n});
}
