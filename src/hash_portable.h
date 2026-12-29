#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>
#include <algorithm>

namespace zfm::hash {
static inline std::string hex_bytes(const unsigned char* p, size_t n) {
    static constexpr char h[] = "0123456789abcdef";
    std::string out; out.reserve(n * 2);
    for (size_t i=0;i<n;++i) { out.push_back(h[p[i] >> 4]); out.push_back(h[p[i] & 15]); }
    return out;
}
struct Md5 {
    uint32_t h[4]{0x67452301u,0xefcdab89u,0x98badcfeu,0x10325476u};
    uint64_t bits=0; std::vector<unsigned char> b;
    static uint32_t r(uint32_t x,int n){return (x<<n)|(x>>(32-n));}
    void block(const unsigned char* p) {
        static constexpr uint32_t k[64]={0xd76aa478u,0xe8c7b756u,0x242070dbu,0xc1bdceeeu,0xf57c0fafu,0x4787c62au,0xa8304613u,0xfd469501u,0x698098d8u,0x8b44f7afu,0xffff5bb1u,0x895cd7beu,0x6b901122u,0xfd987193u,0xa679438eu,0x49b40821u,0xf61e2562u,0xc040b340u,0x265e5a51u,0xe9b6c7aau,0xd62f105du,0x02441453u,0xd8a1e681u,0xe7d3fbc8u,0x21e1cde6u,0xc33707d6u,0xf4d50d87u,0x455a14edu,0xa9e3e905u,0xfcefa3f8u,0x676f02d9u,0x8d2a4c8au,0xfffa3942u,0x8771f681u,0x6d9d6122u,0xfde5380cu,0xa4beea44u,0x4bdecfa9u,0xf6bb4b60u,0xbebfbc70u,0x289b7ec6u,0xeaa127fau,0xd4ef3085u,0x04881d05u,0xd9d4d039u,0xe6db99e5u,0x1fa27cf8u,0xc4ac5665u,0xf4292244u,0x432aff97u,0xab9423a7u,0xfc93a039u,0x655b59c3u,0x8f0ccc92u,0xffeff47du,0x85845dd1u,0x6fa87e4fu,0xfe2ce6e0u,0xa3014314u,0x4e0811a1u,0xf7537e82u,0xbd3af235u,0x2ad7d2bbu,0xeb86d391u};
        static constexpr int s[64]={7,12,17,22,7,12,17,22,7,12,17,22,7,12,17,22,5,9,14,20,5,9,14,20,5,9,14,20,5,9,14,20,4,11,16,23,4,11,16,23,4,11,16,23,4,11,16,23,6,10,15,21,6,10,15,21,6,10,15,21,6,10,15,21};
        uint32_t m[16]; for(int i=0;i<16;++i)m[i]=uint32_t(p[i*4])|uint32_t(p[i*4+1])<<8|uint32_t(p[i*4+2])<<16|uint32_t(p[i*4+3])<<24;
        uint32_t a=h[0],bb=h[1],c=h[2],d=h[3];
        for(int i=0;i<64;++i){uint32_t f,g;if(i<16){f=(bb&c)|(~bb&d);g=i;}else if(i<32){f=(d&bb)|(~d&c);g=(5*i+1)%16;}else if(i<48){f=bb^c^d;g=(3*i+5)%16;}else{f=c^(bb|~d);g=(7*i)%16;}uint32_t t=a+f+k[i]+m[g];a=d;d=c;c=bb;bb=bb+ r(t,s[i]);}
        h[0]+=a;h[1]+=bb;h[2]+=c;h[3]+=d;
    }
    void update(const unsigned char* p,size_t n){bits+=uint64_t(n)*8;while(n){size_t t=std::min(n,size_t(64-b.size()));b.insert(b.end(),p,p+t);p+=t;n-=t;if(b.size()==64){block(b.data());b.clear();}}}
    std::string finish(){b.push_back(0x80);while(b.size()!=56){if(b.size()==64){block(b.data());b.clear();}b.push_back(0);}for(int i=0;i<8;++i)b.push_back(static_cast<unsigned char>(bits>>(8*i)));block(b.data());unsigned char o[16];for(int i=0;i<4;++i)for(int j=0;j<4;++j)o[i*4+j]=static_cast<unsigned char>(h[i]>>(8*j));return hex_bytes(o,16);}
};
struct Sha512 {
    uint64_t h[8]; uint64_t bitsLo=0,bitsHi=0; std::vector<unsigned char>b; bool truncated384=false;
    explicit Sha512(bool sha384=false):truncated384(sha384){if(sha384){h[0]=0xcbbb9d5dc1059ed8ULL;h[1]=0x629a292a367cd507ULL;h[2]=0x9159015a3070dd17ULL;h[3]=0x152fecd8f70e5939ULL;h[4]=0x67332667ffc00b31ULL;h[5]=0x8eb44a8768581511ULL;h[6]=0xdb0c2e0d64f98fa7ULL;h[7]=0x47b5481dbefa4fa4ULL;}else{h[0]=0x6a09e667f3bcc908ULL;h[1]=0xbb67ae8584caa73bULL;h[2]=0x3c6ef372fe94f82bULL;h[3]=0xa54ff53a5f1d36f1ULL;h[4]=0x510e527fade682d1ULL;h[5]=0x9b05688c2b3e6c1fULL;h[6]=0x1f83d9abfb41bd6bULL;h[7]=0x5be0cd19137e2179ULL;}}
    static uint64_t R(uint64_t x,int n){return (x>>n)|(x<<(64-n));}
    void block(const unsigned char*p){static constexpr uint64_t k[80]={0x428a2f98d728ae22ULL,0x7137449123ef65cdULL,0xb5c0fbcfec4d3b2fULL,0xe9b5dba58189dbbcULL,0x3956c25bf348b538ULL,0x59f111f1b605d019ULL,0x923f82a4af194f9bULL,0xab1c5ed5da6d8118ULL,0xd807aa98a3030242ULL,0x12835b0145706fbeULL,0x243185be4ee4b28cULL,0x550c7dc3d5ffb4e2ULL,0x72be5d74f27b896fULL,0x80deb1fe3b1696b1ULL,0x9bdc06a725c71235ULL,0xc19bf174cf692694ULL,0xe49b69c19ef14ad2ULL,0xefbe4786384f25e3ULL,0x0fc19dc68b8cd5b5ULL,0x240ca1cc77ac9c65ULL,0x2de92c6f592b0275ULL,0x4a7484aa6ea6e483ULL,0x5cb0a9dcbd41fbd4ULL,0x76f988da831153b5ULL,0x983e5152ee66dfabULL,0xa831c66d2db43210ULL,0xb00327c898fb213fULL,0xbf597fc7beef0ee4ULL,0xc6e00bf33da88fc2ULL,0xd5a79147930aa725ULL,0x06ca6351e003826fULL,0x142929670a0e6e70ULL,0x27b70a8546d22ffcULL,0x2e1b21385c26c926ULL,0x4d2c6dfc5ac42aedULL,0x53380d139d95b3dfULL,0x650a73548baf63deULL,0x766a0abb3c77b2a8ULL,0x81c2c92e47edaee6ULL,0x92722c851482353bULL,0xa2bfe8a14cf10364ULL,0xa81a664bbc423001ULL,0xc24b8b70d0f89791ULL,0xc76c51a30654be30ULL,0xd192e819d6ef5218ULL,0xd69906245565a910ULL,0xf40e35855771202aULL,0x106aa07032bbd1b8ULL,0x19a4c116b8d2d0c8ULL,0x1e376c085141ab53ULL,0x2748774cdf8eeb99ULL,0x34b0bcb5e19b48a8ULL,0x391c0cb3c5c95a63ULL,0x4ed8aa4ae3418acbULL,0x5b9cca4f7763e373ULL,0x682e6ff3d6b2b8a3ULL,0x748f82ee5defb2fcULL,0x78a5636f43172f60ULL,0x84c87814a1f0ab72ULL,0x8cc702081a6439ecULL,0x90befffa23631e28ULL,0xa4506cebde82bde9ULL,0xbef9a3f7b2c67915ULL,0xc67178f2e372532bULL,0xca273eceea26619cULL,0xd186b8c721c0c207ULL,0xeada7dd6cde0eb1eULL,0xf57d4f7fee6ed178ULL,0x06f067aa72176fbaULL,0x0a637dc5a2c898a6ULL,0x113f9804bef90daeULL,0x1b710b35131c471bULL,0x28db77f523047d84ULL,0x32caab7b40c72493ULL,0x3c9ebe0a15c9bebcULL,0x431d67c49c100d4cULL,0x4cc5d4becb3e42b6ULL,0x597f299cfc657e2aULL,0x5fcb6fab3ad6faecULL,0x6c44198c4a475817ULL};uint64_t w[80];for(int i=0;i<16;++i){w[i]=0;for(int j=0;j<8;++j)w[i]=(w[i]<<8)|p[i*8+j];}for(int i=16;i<80;++i){uint64_t s0=R(w[i-15],1)^R(w[i-15],8)^(w[i-15]>>7),s1=R(w[i-2],19)^R(w[i-2],61)^(w[i-2]>>6);w[i]=w[i-16]+s0+w[i-7]+s1;}uint64_t a=h[0],bb=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],hh=h[7];for(int i=0;i<80;++i){uint64_t S1=R(e,14)^R(e,18)^R(e,41),ch=(e&f)^(~e&g),t1=hh+S1+ch+k[i]+w[i],S0=R(a,28)^R(a,34)^R(a,39),maj=(a&bb)^(a&c)^(bb&c),t2=S0+maj;hh=g;g=f;f=e;e=d+t1;d=c;c=bb;bb=a;a=t1+t2;}h[0]+=a;h[1]+=bb;h[2]+=c;h[3]+=d;h[4]+=e;h[5]+=f;h[6]+=g;h[7]+=hh;}
    void update(const unsigned char*p,size_t n){uint64_t old=bitsLo;bitsLo+=uint64_t(n)*8;if(bitsLo<old)++bitsHi;bitsHi+=uint64_t(n)>>61;while(n){size_t t=std::min(n,size_t(128-b.size()));b.insert(b.end(),p,p+t);p+=t;n-=t;if(b.size()==128){block(b.data());b.clear();}}}
    std::string finish(){b.push_back(0x80);while(b.size()!=112){if(b.size()==128){block(b.data());b.clear();}b.push_back(0);}for(int i=7;i>=0;--i)b.push_back(static_cast<unsigned char>(bitsHi>>(i*8)));for(int i=7;i>=0;--i)b.push_back(static_cast<unsigned char>(bitsLo>>(i*8)));block(b.data());unsigned char o[64];for(int i=0;i<8;++i)for(int j=0;j<8;++j)o[i*8+j]=static_cast<unsigned char>(h[i]>>(56-8*j));return hex_bytes(o,truncated384?48:64);}
};
struct Sha3 {
    uint64_t a[25]{}; size_t pos=0,rate,digest;
    Sha3(size_t r,size_t d):rate(r),digest(d){}
    static uint64_t rot(uint64_t x,int n){return n?(x<<n)|(x>>(64-n)):x;}
    void perm(){static constexpr uint64_t rc[24]={1ULL,0x8082ULL,0x800000000000808aULL,0x8000000080008000ULL,0x808bULL,0x80000001ULL,0x8000000080008081ULL,0x8000000000008009ULL,0x8aULL,0x88ULL,0x80008009ULL,0x8000000aULL,0x8000808bULL,0x800000000000008bULL,0x8000000000008089ULL,0x8000000000008003ULL,0x8000000000008002ULL,0x8000000000000080ULL,0x800aULL,0x800000008000000aULL,0x8000000080008081ULL,0x8000000000008080ULL,0x80000001ULL,0x8000000080008008ULL};static constexpr int rr[25]={0,1,62,28,27,36,44,6,55,20,3,10,43,25,39,41,45,15,21,8,18,2,61,56,14};for(int r=0;r<24;++r){uint64_t c[5],d[5],b[25];for(int x=0;x<5;++x)c[x]=a[x]^a[x+5]^a[x+10]^a[x+15]^a[x+20];for(int x=0;x<5;++x)d[x]=c[(x+4)%5]^rot(c[(x+1)%5],1);for(int y=0;y<5;++y)for(int x=0;x<5;++x)a[x+5*y]^=d[x];for(int y=0;y<5;++y)for(int x=0;x<5;++x)b[y+5*((2*x+3*y)%5)]=rot(a[x+5*y],rr[x+5*y]);for(int y=0;y<5;++y)for(int x=0;x<5;++x)a[x+5*y]=b[x+5*y]^((~b[(x+1)%5+5*y])&b[(x+2)%5+5*y]);a[0]^=rc[r];}}
    void update(const unsigned char*p,size_t n){while(n){size_t t=std::min(n,rate-pos);for(size_t i=0;i<t;++i)a[(pos+i)/8]^=uint64_t(p[i])<<((pos+i)%8*8);pos+=t;p+=t;n-=t;if(pos==rate){perm();pos=0;}}}
    std::string finish(){a[pos/8]^=uint64_t(0x06)<<((pos%8)*8);a[(rate-1)/8]^=uint64_t(0x80)<<(((rate-1)%8)*8);perm();unsigned char o[64];for(size_t i=0;i<digest;++i)o[i]=static_cast<unsigned char>(a[i/8]>>((i%8)*8));return hex_bytes(o,digest);}
};
template<class H> static std::string file_hash(const std::filesystem::path& p,H h){std::ifstream f(p,std::ios::binary);if(!f)return {};unsigned char b[65536];while(f){f.read(reinterpret_cast<char*>(b),sizeof b);auto n=f.gcount();if(n>0)h.update(b,size_t(n));}return h.finish();}
static std::string portable(const std::filesystem::path& p,const std::string& alg){if(alg=="MD5")return file_hash(p,Md5{});if(alg=="SHA384")return file_hash(p,Sha512{true});if(alg=="SHA512")return file_hash(p,Sha512{false});if(alg=="SHA3_224")return file_hash(p,Sha3{144,28});if(alg=="SHA3_256")return file_hash(p,Sha3{136,32});if(alg=="SHA3_384")return file_hash(p,Sha3{104,48});if(alg=="SHA3_512")return file_hash(p,Sha3{72,64});return {};}
}
