/* SPDX-License-Identifier: MIT */
/* Original bounded WPA2-PSK/CCMP primitives and supplicant state machine.
 * Algorithms: FIPS197 AES128; SHA1/HMAC/PBKDF2; RFC3394 key unwrap; IEEE802.11
 * RSN descriptor-version2 four-way/group-key exchange and CCMP128.
 * No imported implementation or binary archive. An optional AES callback can
 * use fun_aes128 on qualified hardware; portable AES is the default.
 * Caller must supply a cryptographic random source and integrity-checked
 * MPDUs. WPA1/TKIP, SAE, PMF, 802.1X and fast-transition are not negotiated.
 */
#ifndef FUN_WIFI_SECURITY_H
#define FUN_WIFI_SECURITY_H
#include "fun_wifi_frame.h"

enum {FUN_WIFI_CRYPTO_INVALID=-30,FUN_WIFI_CRYPTO_MIC=-31,FUN_WIFI_CRYPTO_REPLAY=-32,
      FUN_WIFI_CRYPTO_NOT_READY=-33,FUN_WIFI_CRYPTO_TIMEOUT=-34,FUN_WIFI_CRYPTO_ERROR=-35};
static inline void fun_wifi_secret_clear(void *p,size_t n)
{volatile uint8_t *q=(volatile uint8_t*)p;while(n--)*q++=0;}
static inline int fun_wifi_secret_equal(const uint8_t *a,const uint8_t *b,size_t n)
{uint8_t difference=0;for(size_t i=0;i<n;++i)difference|=a[i]^b[i];return difference==0;}
static inline uint16_t fun_wifi_be16(const uint8_t *p){return (uint16_t)((uint16_t)p[0]<<8|p[1]);}
static inline uint32_t fun_wifi_be32(const uint8_t *p)
{return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3];}
static inline void fun_wifi_put_be16(uint8_t *p,unsigned n){p[0]=(uint8_t)(n>>8);p[1]=(uint8_t)n;}
static inline void fun_wifi_put_be32(uint8_t *p,uint32_t n)
{for(unsigned i=0;i<4;++i)p[i]=(uint8_t)(n>>(24u-8u*i));}
static inline uint64_t fun_wifi_be64(const uint8_t *p)
{uint64_t n=0;for(unsigned i=0;i<8;++i)n=n<<8|p[i];return n;}
static inline void fun_wifi_put_be64(uint8_t *p,uint64_t n)
{for(unsigned i=0;i<8;++i)p[i]=(uint8_t)(n>>(56u-8u*i));}
static inline uint32_t fun_wifi_rol32(uint32_t x,unsigned n){return x<<n|x>>(32u-n);}
typedef struct {uint32_t h[5];uint64_t bytes;uint8_t block[64];unsigned used;} fun_wifi_sha1;
static inline void fun_wifi_sha1_transform(fun_wifi_sha1 *s,const uint8_t *block)
{
    uint32_t w[80];for(unsigned i=0;i<16;++i)w[i]=fun_wifi_be32(block+4*i);
    for(unsigned i=16;i<80;++i)w[i]=fun_wifi_rol32(w[i-3]^w[i-8]^w[i-14]^w[i-16],1);
    uint32_t a=s->h[0],b=s->h[1],c=s->h[2],d=s->h[3],e=s->h[4];
    for(unsigned i=0;i<80;++i){
        uint32_t f,k;if(i<20){f=(b&c)|(~b&d);k=0x5a827999u;}
        else if(i<40){f=b^c^d;k=0x6ed9eba1u;}
        else if(i<60){f=(b&c)|(b&d)|(c&d);k=0x8f1bbcdcu;}
        else{f=b^c^d;k=0xca62c1d6u;}
        uint32_t t=fun_wifi_rol32(a,5)+f+e+k+w[i];e=d;d=c;c=fun_wifi_rol32(b,30);b=a;a=t;
    }
    s->h[0]+=a;s->h[1]+=b;s->h[2]+=c;s->h[3]+=d;s->h[4]+=e;fun_wifi_secret_clear(w,sizeof(w));
}
static inline void fun_wifi_sha1_init(fun_wifi_sha1 *s)
{*s=(fun_wifi_sha1){{0x67452301u,0xefcdab89u,0x98badcfeu,0x10325476u,0xc3d2e1f0u},0,{0},0};}
static inline void fun_wifi_sha1_update(fun_wifi_sha1 *s,const uint8_t *p,size_t n)
{
    s->bytes+=n;
    while(n){size_t take=64u-s->used;if(take>n)take=n;fun_radio_move(s->block+s->used,p,take);
        s->used+=(unsigned)take;p+=take;n-=take;if(s->used==64u){fun_wifi_sha1_transform(s,s->block);s->used=0;}}
}
static inline void fun_wifi_sha1_final(fun_wifi_sha1 *s,uint8_t out[20])
{
    uint64_t bits=s->bytes*8u;s->block[s->used++]=0x80;
    if(s->used>56u){while(s->used<64u)s->block[s->used++]=0;fun_wifi_sha1_transform(s,s->block);s->used=0;}
    while(s->used<56u)s->block[s->used++]=0;
    fun_wifi_put_be64(s->block+56,bits);
    fun_wifi_sha1_transform(s,s->block);for(unsigned i=0;i<5;++i)fun_wifi_put_be32(out+4*i,s->h[i]);
    fun_wifi_secret_clear(s,sizeof(*s));
}
static inline void fun_wifi_sha1_digest(const uint8_t *p,size_t n,uint8_t out[20])
{fun_wifi_sha1 s;fun_wifi_sha1_init(&s);fun_wifi_sha1_update(&s,p,n);fun_wifi_sha1_final(&s,out);}
static inline void fun_wifi_hmac_sha1(const uint8_t *key,size_t key_bytes,const uint8_t *data,size_t bytes,uint8_t out[20])
{
    uint8_t k[64]={0},inner[20];if(key_bytes>64u)fun_wifi_sha1_digest(key,key_bytes,k);else fun_radio_move(k,key,key_bytes);
    for(unsigned i=0;i<64;++i)k[i]^=0x36;
    fun_wifi_sha1 s;fun_wifi_sha1_init(&s);fun_wifi_sha1_update(&s,k,64);fun_wifi_sha1_update(&s,data,bytes);fun_wifi_sha1_final(&s,inner);
    for(unsigned i=0;i<64;++i)k[i]^=0x36^0x5c;
    fun_wifi_sha1_init(&s);fun_wifi_sha1_update(&s,k,64);fun_wifi_sha1_update(&s,inner,20);fun_wifi_sha1_final(&s,out);
    fun_wifi_secret_clear(k,sizeof(k));fun_wifi_secret_clear(inner,sizeof(inner));
}
static inline int fun_wifi_pbkdf2_sha1(const uint8_t *password,size_t password_bytes,const uint8_t *salt,size_t salt_bytes,
                                      unsigned iterations,uint8_t *out,size_t bytes)
{
    if((!password&&password_bytes)||(!salt&&salt_bytes)||!out||password_bytes>1024u||salt_bytes>256u||
       !iterations||iterations>1000000u||!bytes||bytes>64u)return FUN_WIFI_CRYPTO_INVALID;
    uint8_t input[260],u[20],value[20];fun_radio_move(input,salt,salt_bytes);
    for(unsigned block=1;bytes;++block){fun_wifi_put_be32(input+salt_bytes,block);
        fun_wifi_hmac_sha1(password,password_bytes,input,salt_bytes+4,u);fun_radio_move(value,u,20);
        for(unsigned j=1;j<iterations;++j){fun_wifi_hmac_sha1(password,password_bytes,u,20,u);for(unsigned i=0;i<20;++i)value[i]^=u[i];}
        size_t take=bytes<20u?bytes:20u;fun_radio_move(out,value,take);out+=take;bytes-=take;}
    fun_wifi_secret_clear(input,sizeof(input));fun_wifi_secret_clear(u,sizeof(u));fun_wifi_secret_clear(value,sizeof(value));return 0;
}
static inline int fun_wifi_wpa2_pmk(const uint8_t *passphrase,size_t bytes,const uint8_t *ssid,size_t ssid_bytes,uint8_t pmk[32])
{
    if(bytes<8u||bytes>63u||!ssid_bytes||ssid_bytes>32u)return FUN_WIFI_CRYPTO_INVALID;
    return fun_wifi_pbkdf2_sha1(passphrase,bytes,ssid,ssid_bytes,4096,pmk,32);
}
static inline int fun_wifi_bytes_compare(const uint8_t *a,const uint8_t *b,unsigned n)
{for(unsigned i=0;i<n;++i)if(a[i]!=b[i])return a[i]<b[i]?-1:1;return 0;}
static inline void fun_wifi_wpa2_ptk(const uint8_t pmk[32],const uint8_t own[6],const uint8_t ap[6],
                                     const uint8_t snonce[32],const uint8_t anonce[32],uint8_t ptk[48])
{
    const uint8_t label[]="Pairwise key expansion";uint8_t input[100],digest[20];
    fun_radio_move(input,label,sizeof(label));unsigned p=sizeof(label);
    const uint8_t *a=own,*b=ap;if(fun_wifi_bytes_compare(a,b,6)>0){a=ap;b=own;}
    fun_radio_move(input+p,a,6);fun_radio_move(input+p+6,b,6);p+=12;
    a=snonce;b=anonce;if(fun_wifi_bytes_compare(a,b,32)>0){a=anonce;b=snonce;}
    fun_radio_move(input+p,a,32);fun_radio_move(input+p+32,b,32);p+=64;
    for(unsigned i=0,done=0;done<48;++i){input[p]=(uint8_t)i;fun_wifi_hmac_sha1(pmk,32,input,p+1,digest);
        unsigned take=48u-done;if(take>20u)take=20u;fun_radio_move(ptk+done,digest,take);done+=take;}
    fun_wifi_secret_clear(input,sizeof(input));fun_wifi_secret_clear(digest,sizeof(digest));
}
static const uint8_t fun_wifi_aes_sbox[256]={
    0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,
    0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,
    0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,
    0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,
    0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,
    0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
    0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,0x7f,0x50,0x3c,0x9f,0xa8,
    0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,
    0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,
    0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,
    0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,
    0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
    0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,
    0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,
    0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,
    0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16,
};
static const uint8_t fun_wifi_aes_inverse_sbox[256]={
    0x52,0x09,0x6a,0xd5,0x30,0x36,0xa5,0x38,0xbf,0x40,0xa3,0x9e,0x81,0xf3,0xd7,0xfb,
    0x7c,0xe3,0x39,0x82,0x9b,0x2f,0xff,0x87,0x34,0x8e,0x43,0x44,0xc4,0xde,0xe9,0xcb,
    0x54,0x7b,0x94,0x32,0xa6,0xc2,0x23,0x3d,0xee,0x4c,0x95,0x0b,0x42,0xfa,0xc3,0x4e,
    0x08,0x2e,0xa1,0x66,0x28,0xd9,0x24,0xb2,0x76,0x5b,0xa2,0x49,0x6d,0x8b,0xd1,0x25,
    0x72,0xf8,0xf6,0x64,0x86,0x68,0x98,0x16,0xd4,0xa4,0x5c,0xcc,0x5d,0x65,0xb6,0x92,
    0x6c,0x70,0x48,0x50,0xfd,0xed,0xb9,0xda,0x5e,0x15,0x46,0x57,0xa7,0x8d,0x9d,0x84,
    0x90,0xd8,0xab,0x00,0x8c,0xbc,0xd3,0x0a,0xf7,0xe4,0x58,0x05,0xb8,0xb3,0x45,0x06,
    0xd0,0x2c,0x1e,0x8f,0xca,0x3f,0x0f,0x02,0xc1,0xaf,0xbd,0x03,0x01,0x13,0x8a,0x6b,
    0x3a,0x91,0x11,0x41,0x4f,0x67,0xdc,0xea,0x97,0xf2,0xcf,0xce,0xf0,0xb4,0xe6,0x73,
    0x96,0xac,0x74,0x22,0xe7,0xad,0x35,0x85,0xe2,0xf9,0x37,0xe8,0x1c,0x75,0xdf,0x6e,
    0x47,0xf1,0x1a,0x71,0x1d,0x29,0xc5,0x89,0x6f,0xb7,0x62,0x0e,0xaa,0x18,0xbe,0x1b,
    0xfc,0x56,0x3e,0x4b,0xc6,0xd2,0x79,0x20,0x9a,0xdb,0xc0,0xfe,0x78,0xcd,0x5a,0xf4,
    0x1f,0xdd,0xa8,0x33,0x88,0x07,0xc7,0x31,0xb1,0x12,0x10,0x59,0x27,0x80,0xec,0x5f,
    0x60,0x51,0x7f,0xa9,0x19,0xb5,0x4a,0x0d,0x2d,0xe5,0x7a,0x9f,0x93,0xc9,0x9c,0xef,
    0xa0,0xe0,0x3b,0x4d,0xae,0x2a,0xf5,0xb0,0xc8,0xeb,0xbb,0x3c,0x83,0x53,0x99,0x61,
    0x17,0x2b,0x04,0x7e,0xba,0x77,0xd6,0x26,0xe1,0x69,0x14,0x63,0x55,0x21,0x0c,0x7d,
};

static inline uint8_t fun_wifi_aes_xtime(uint8_t x){return (uint8_t)((x<<1)^((0u-(x>>7))&0x1bu));}
static inline uint8_t fun_wifi_aes_multiply(uint8_t a,uint8_t b)
{uint8_t out=0;for(unsigned i=0;i<8;++i){out^=(uint8_t)((0u-(b&1u))&a);a=fun_wifi_aes_xtime(a);b>>=1;}return out;}
static inline int fun_wifi_aes128_software(const uint8_t key[16],const uint8_t input[16],uint8_t output[16],int decrypt)
{
    if(!key||!input||!output||(decrypt!=0&&decrypt!=1))return FUN_WIFI_CRYPTO_INVALID;
    uint8_t keys[176],s[16],t[16];fun_radio_move(keys,key,16);uint8_t rcon=1;
    for(unsigned n=16;n<176;n+=4){for(unsigned i=0;i<4;++i)t[i]=keys[n-4+i];
        if(!(n&15u)){uint8_t x=t[0];t[0]=fun_wifi_aes_sbox[t[1]]^rcon;t[1]=fun_wifi_aes_sbox[t[2]];
            t[2]=fun_wifi_aes_sbox[t[3]];t[3]=fun_wifi_aes_sbox[x];rcon=fun_wifi_aes_xtime(rcon);}
        for(unsigned i=0;i<4;++i)keys[n+i]=keys[n-16+i]^t[i];}
    for(unsigned i=0;i<16;++i)s[i]=input[i]^keys[(decrypt?160u:0u)+i];
    for(unsigned round=1;round<=10;++round){
        if(decrypt){
            for(unsigned row=0;row<4;++row)for(unsigned col=0;col<4;++col)t[row+4*col]=s[row+4*((col+4-row)&3u)];
            for(unsigned i=0;i<16;++i)s[i]=fun_wifi_aes_inverse_sbox[t[i]]^keys[(10u-round)*16u+i];
            if(round<10)for(unsigned col=0;col<4;++col){unsigned i=4*col;uint8_t a=s[i],b=s[i+1],c=s[i+2],d=s[i+3];
                s[i]=fun_wifi_aes_multiply(a,14)^fun_wifi_aes_multiply(b,11)^fun_wifi_aes_multiply(c,13)^fun_wifi_aes_multiply(d,9);
                s[i+1]=fun_wifi_aes_multiply(a,9)^fun_wifi_aes_multiply(b,14)^fun_wifi_aes_multiply(c,11)^fun_wifi_aes_multiply(d,13);
                s[i+2]=fun_wifi_aes_multiply(a,13)^fun_wifi_aes_multiply(b,9)^fun_wifi_aes_multiply(c,14)^fun_wifi_aes_multiply(d,11);
                s[i+3]=fun_wifi_aes_multiply(a,11)^fun_wifi_aes_multiply(b,13)^fun_wifi_aes_multiply(c,9)^fun_wifi_aes_multiply(d,14);}
        }else{
            for(unsigned i=0;i<16;++i)t[i]=fun_wifi_aes_sbox[s[i]];
            for(unsigned row=0;row<4;++row)for(unsigned col=0;col<4;++col)s[row+4*col]=t[row+4*((col+row)&3u)];
            if(round<10)for(unsigned col=0;col<4;++col){unsigned i=4*col;uint8_t a=s[i],b=s[i+1],c=s[i+2],d=s[i+3],x=a^b^c^d;
                s[i]^=x^fun_wifi_aes_xtime(a^b);s[i+1]^=x^fun_wifi_aes_xtime(b^c);
                s[i+2]^=x^fun_wifi_aes_xtime(c^d);s[i+3]^=x^fun_wifi_aes_xtime(d^a);}
            for(unsigned i=0;i<16;++i)s[i]^=keys[round*16u+i];
        }
    }
    fun_radio_move(output,s,16);fun_wifi_secret_clear(keys,sizeof(keys));fun_wifi_secret_clear(s,sizeof(s));fun_wifi_secret_clear(t,sizeof(t));return 0;
}
typedef int (*fun_wifi_aes_callback)(void *,const uint8_t *,const uint8_t *,uint8_t *,int);
typedef struct {fun_wifi_aes_callback aes;void *user;} fun_wifi_crypto;
static inline int fun_wifi_crypto_aes(const fun_wifi_crypto *crypto,const uint8_t *key,const uint8_t *in,uint8_t *out,int decrypt)
{return crypto&&crypto->aes?crypto->aes(crypto->user,key,in,out,decrypt):fun_wifi_aes128_software(key,in,out,decrypt);}
static inline int fun_wifi_aes_unwrap(const fun_wifi_crypto *crypto,const uint8_t key[16],const uint8_t *input,
                                      size_t bytes,uint8_t *out,size_t capacity)
{
    if(!key||!input||!out||bytes<24u||bytes>264u||(bytes&7u)||capacity<bytes-8u)return FUN_WIFI_CRYPTO_INVALID;
    uint8_t a[8],block[16];fun_radio_move(a,input,8);fun_radio_move(out,input+8,bytes-8u);unsigned n=(unsigned)(bytes/8u-1u);
    for(unsigned j=6;j--;)for(unsigned i=n;i>0;--i){uint64_t value=fun_wifi_be64(a)^((uint64_t)n*j+i);
        fun_wifi_put_be64(block,value);fun_radio_move(block+8,out+8u*(i-1u),8);
        if(fun_wifi_crypto_aes(crypto,key,block,block,1)){fun_wifi_secret_clear(a,sizeof(a));fun_wifi_secret_clear(block,sizeof(block));fun_wifi_secret_clear(out,bytes-8u);return FUN_WIFI_CRYPTO_ERROR;}
        fun_radio_move(a,block,8);fun_radio_move(out+8u*(i-1u),block+8,8);}
    const uint8_t iv[8]={0xa6,0xa6,0xa6,0xa6,0xa6,0xa6,0xa6,0xa6};
    int valid=fun_wifi_secret_equal(a,iv,8);fun_wifi_secret_clear(a,sizeof(a));fun_wifi_secret_clear(block,sizeof(block));
    if(!valid){fun_wifi_secret_clear(out,bytes-8u);return FUN_WIFI_CRYPTO_MIC;}return (int)(bytes-8u);
}
static inline int fun_wifi_ccm_block(const fun_wifi_crypto *crypto,const uint8_t *key,uint8_t state[16],const uint8_t *data,unsigned bytes)
{
    uint8_t block[16];for(unsigned i=0;i<16;++i)block[i]=state[i]^(i<bytes?data[i]:0u);
    int result=fun_wifi_crypto_aes(crypto,key,block,state,0);fun_wifi_secret_clear(block,sizeof(block));return result;
}
static inline int fun_wifi_ccm_mac(const fun_wifi_crypto *crypto,const uint8_t key[16],const uint8_t nonce[13],
    const uint8_t *aad,unsigned aad_bytes,const uint8_t *plain,unsigned bytes,uint8_t mac[16])
{
    if(!key||!nonce||!aad||!mac||(!plain&&bytes)||aad_bytes>30u||bytes>65535u)return FUN_WIFI_CRYPTO_INVALID;
    uint8_t block[32]={0};block[0]=0x59;fun_radio_move(block+1,nonce,13);fun_wifi_put_be16(block+14,bytes);
    if(fun_wifi_crypto_aes(crypto,key,block,mac,0))goto fail;
    for(unsigned i=0;i<32;++i)block[i]=0;
    fun_wifi_put_be16(block,aad_bytes);fun_radio_move(block+2,aad,aad_bytes);
    unsigned length=(aad_bytes+2u+15u)&~15u;
    for(unsigned i=0;i<length;i+=16)if(fun_wifi_ccm_block(crypto,key,mac,block+i,16))goto fail;
    for(unsigned i=0;i<bytes;i+=16){unsigned take=bytes-i;if(take>16)take=16;
        if(fun_wifi_ccm_block(crypto,key,mac,plain+i,take))goto fail;}
    fun_wifi_secret_clear(block,sizeof(block));return 0;
fail:
    fun_wifi_secret_clear(block,sizeof(block));fun_wifi_secret_clear(mac,16);return FUN_WIFI_CRYPTO_ERROR;
}
static inline int fun_wifi_ccm_stream(const fun_wifi_crypto *crypto,const uint8_t key[16],const uint8_t nonce[13],
                                     unsigned counter,uint8_t out[16])
{
    uint8_t block[16];block[0]=1;fun_radio_move(block+1,nonce,13);fun_wifi_put_be16(block+14,counter);
    int result=fun_wifi_crypto_aes(crypto,key,block,out,0);fun_wifi_secret_clear(block,sizeof(block));return result;
}
static inline int fun_wifi_ccmp_parameters(const uint8_t *packet,size_t bytes,fun_wifi_frame *frame,
                                          uint8_t aad[30],unsigned *aad_bytes,uint8_t nonce[13],uint64_t pn)
{
    int result=fun_wifi_frame_parse(packet,bytes,frame);if(result)return result;
    if((frame->control&12u)!=8u||(frame->control&0x8400u)||(frame->sequence&15u)||frame->amsdu)return FUN_RADIO_UNSUPPORTED;
    uint16_t fc=(uint16_t)((frame->control&~0x3870u)|0x4000u);
    unsigned qos=!!(frame->control&0x80u),address4=!!frame->address4;
    if(qos)fc&=(uint16_t)~0x8000u;
    fun_radio_put16(aad,fc);fun_radio_move(aad+2,packet+4,18);aad[20]=packet[22]&15u;aad[21]=0;
    unsigned n=22;if(address4){fun_radio_move(aad+n,packet+24,6);n+=6;}
    nonce[0]=0;
    if(qos){uint8_t priority=packet[24u+6u*address4]&15u;aad[n++]=priority;aad[n++]=0;nonce[0]=priority;}
    fun_radio_move(nonce+1,packet+10,6);for(unsigned i=0;i<6;++i)nonce[7+i]=(uint8_t)(pn>>(40u-8u*i));
    *aad_bytes=n;return 0;
}
/* One PN per newly sealed MPDU. A failed AES operation still consumes its PN;
 * queue retries must retain the immutable ciphertext rather than reseal it. */
static inline int fun_wifi_ccmp_seal(const fun_wifi_crypto *crypto,const uint8_t key[16],uint64_t *pn,unsigned key_id,
                                    const uint8_t *input,size_t bytes,uint8_t *out,size_t capacity)
{
    if(!key||!pn||!input||!out||key_id>3||*pn>=0xffffffffffffULL)return FUN_WIFI_CRYPTO_INVALID;
    uint8_t aad[30],nonce[13],mac[16],stream[16];unsigned aad_bytes;fun_wifi_frame frame;
    int error=fun_wifi_ccmp_parameters(input,bytes,&frame,aad,&aad_bytes,nonce,*pn+1u);if(error)return error;
    if((frame.control&0x4000u)||frame.body_bytes>1536u||capacity<bytes+16u)return FUN_WIFI_CRYPTO_INVALID;
    ++*pn;unsigned h=(unsigned)frame.header_bytes,n=(unsigned)frame.body_bytes;
    fun_radio_move(out,input,h);fun_radio_move(out+h+8,input+h,n);out[1]|=0x40;
    out[h]=(uint8_t)*pn;out[h+1]=(uint8_t)(*pn>>8);out[h+2]=0;out[h+3]=(uint8_t)(0x20u|(key_id<<6));
    for(unsigned i=0;i<4;++i)out[h+4+i]=(uint8_t)(*pn>>(16u+8u*i));
    error=fun_wifi_ccm_mac(crypto,key,nonce,aad,aad_bytes,out+h+8,n,mac);if(error)goto fail;
    error=fun_wifi_ccm_stream(crypto,key,nonce,0,stream);if(error)goto fail;
    for(unsigned i=0;i<8;++i)out[h+8+n+i]=mac[i]^stream[i];
    for(unsigned i=0;i<n;i+=16){error=fun_wifi_ccm_stream(crypto,key,nonce,i/16u+1u,stream);if(error)goto fail;
        unsigned take=n-i;if(take>16)take=16;for(unsigned j=0;j<take;++j)out[h+8+i+j]^=stream[j];}
    fun_wifi_secret_clear(mac,sizeof(mac));fun_wifi_secret_clear(stream,sizeof(stream));return (int)(bytes+16u);
fail:
    fun_wifi_secret_clear(out+h,bytes+16u-h);fun_wifi_secret_clear(mac,sizeof(mac));fun_wifi_secret_clear(stream,sizeof(stream));return FUN_WIFI_CRYPTO_ERROR;
}
static inline int fun_wifi_ccmp_open(const fun_wifi_crypto *crypto,const uint8_t key[16],uint64_t *last_pn,
                                    unsigned expected_key_id,const uint8_t *input,size_t bytes,uint8_t *out,size_t capacity)
{
    if(!key||!last_pn||!input||!out||expected_key_id>3)return FUN_WIFI_CRYPTO_INVALID;
    fun_wifi_frame frame;int error=fun_wifi_frame_parse(input,bytes,&frame);if(error)return error;
    unsigned h=(unsigned)frame.header_bytes;if(!(frame.control&0x4000u)||frame.body_bytes<16u||
        frame.body_bytes>1552u||capacity<bytes-16u)return FUN_WIFI_CRYPTO_INVALID;
    const uint8_t *ccmp=input+h;if(ccmp[2]||(ccmp[3]&0x3fu)!=0x20u||(ccmp[3]>>6)!=expected_key_id)return FUN_WIFI_CRYPTO_INVALID;
    uint64_t pn=ccmp[0]|(uint64_t)ccmp[1]<<8;for(unsigned i=0;i<4;++i)pn|=(uint64_t)ccmp[4+i]<<(16u+8u*i);
    if(pn<=*last_pn)return FUN_WIFI_CRYPTO_REPLAY;
    uint8_t aad[30],nonce[13],mac[16],stream[16],tag[8];unsigned aad_bytes;
    error=fun_wifi_ccmp_parameters(input,bytes,&frame,aad,&aad_bytes,nonce,pn);if(error)return error;
    unsigned n=(unsigned)frame.body_bytes-16u;fun_radio_move(tag,input+h+8+n,8);fun_radio_move(out,input,h);
    for(unsigned i=0;i<n;i+=16){error=fun_wifi_ccm_stream(crypto,key,nonce,i/16u+1u,stream);if(error)goto fail;
        unsigned take=n-i;if(take>16)take=16;for(unsigned j=0;j<take;++j)out[h+i+j]=input[h+8+i+j]^stream[j];}
    error=fun_wifi_ccm_mac(crypto,key,nonce,aad,aad_bytes,out+h,n,mac);if(error)goto fail;
    error=fun_wifi_ccm_stream(crypto,key,nonce,0,stream);if(error)goto fail;
    uint8_t difference=0;for(unsigned i=0;i<8;++i)difference|=tag[i]^mac[i]^stream[i];
    if(difference){error=FUN_WIFI_CRYPTO_MIC;goto fail;}
    out[1]&=(uint8_t)~0x40u;*last_pn=pn;fun_wifi_secret_clear(mac,sizeof(mac));fun_wifi_secret_clear(stream,sizeof(stream));return (int)(bytes-16u);
fail:
    fun_wifi_secret_clear(out+h,n);fun_wifi_secret_clear(mac,sizeof(mac));fun_wifi_secret_clear(stream,sizeof(stream));return error?error:FUN_WIFI_CRYPTO_ERROR;
}

#define FUN_WIFI_WPA2_EAPOL_MAX 363u
#define FUN_WIFI_WPA2_RSN_MAX 66u
static const uint8_t fun_wifi_wpa2_rsn_ie[22]={48,20,1,0,0,15,172,4,1,0,0,15,172,4,1,0,0,15,172,2,0,0};
enum {FUN_WIFI_WPA2_IDLE,FUN_WIFI_WPA2_WAIT_M1,FUN_WIFI_WPA2_WAIT_M3,
      FUN_WIFI_WPA2_WAIT_M4_TX,FUN_WIFI_WPA2_ESTABLISHED,FUN_WIFI_WPA2_FAILED};
typedef int (*fun_wifi_random_callback)(void *,uint8_t *,size_t);
typedef struct {
    fun_wifi_crypto crypto;fun_wifi_random_callback random;void *random_user;
    uint8_t pmk[32],own[6],ap[6],snonce[32],anonce[32],ptk[48],candidate_ptk[48];
    uint8_t gtk[4][16],pending_gtk[16],ap_rsn[FUN_WIFI_WPA2_RSN_MAX],tx[FUN_WIFI_WPA2_EAPOL_MAX],last_key_digest[20];
    uint64_t replay,candidate_replay,pending_gtk_rsc,tx_pn,rx_pn[17],gtk_rx_pn[4][17];
    uint32_t deadline_ms,tx_deadline_ms,next_tx_ms,token_counter,tx_token,pairwise_installs,gtk_installs;
    uint16_t tx_bytes;uint8_t initialized,state,ap_rsn_bytes,gtk_valid,replay_valid,candidate_valid,tk_valid;
    uint8_t pending,inflight,tx_kind,tx_protected,attempts,last_key_pairwise,last_key_valid;
    uint8_t pending_install,pending_gtk_id;int error;
} fun_wifi_wpa2;
static inline int fun_wifi_wpa2_due(uint32_t now,uint32_t deadline)
{return (uint32_t)(now-deadline)<0x80000000u;}
static inline int fun_wifi_wpa2_rsn_compatible(const uint8_t *ie,size_t bytes)
{
    if(!ie||bytes<20u||bytes>FUN_WIFI_WPA2_RSN_MAX||ie[0]!=48||ie[1]+2u!=bytes)return 0;
    const uint8_t ccmp[4]={0,15,172,4},psk[4]={0,15,172,2};
    const uint8_t *p=ie+2;size_t n=bytes-2u;
    if(fun_radio_le16(p)!=1u||!fun_radio_equal(p+2,ccmp,4))return 0;
    p+=6;n-=6;if(n<2u)return 0;unsigned count=fun_radio_le16(p);p+=2;n-=2;
    if(!count||count>n/4u)return 0;
    unsigned pair=0,akm=0;
    for(unsigned i=0;i<count;++i,p+=4,n-=4)pair|=fun_radio_equal(p,ccmp,4);
    if(n<2u)return 0;
    count=fun_radio_le16(p);p+=2;n-=2;if(!count||count>n/4u)return 0;
    for(unsigned i=0;i<count;++i,p+=4,n-=4)akm|=fun_radio_equal(p,psk,4);
    if(n){if(n<2u||(fun_radio_le16(p)&64u))return 0;p+=2;n-=2;}
    if(n){if(n<2u)return 0;
    count=fun_radio_le16(p);p+=2;n-=2;if(count>n/16u)return 0;p+=16u*count;n-=16u*count;}
    (void)p;return pair&&akm&&(n==0u||n==4u);
}
static inline int fun_wifi_wpa2_init(fun_wifi_wpa2 *out,const uint8_t pmk[32],const uint8_t own[6],
    const fun_wifi_crypto *crypto,fun_wifi_random_callback random,void *random_user)
{
    if(!out||!pmk||!own||!random||(own[0]&1u))return FUN_WIFI_CRYPTO_INVALID;
    uint8_t any=0;for(unsigned i=0;i<6;++i)any|=own[i];if(!any)return FUN_WIFI_CRYPTO_INVALID;
    fun_wifi_secret_clear(out,sizeof(*out));
    if(crypto)out->crypto=*crypto;
    out->random=random;out->random_user=random_user;
    fun_radio_move(out->pmk,pmk,32);fun_radio_move(out->own,own,6);out->initialized=1;return 0;
}
static inline void fun_wifi_wpa2_stop(fun_wifi_wpa2 *security)
{
    if(!security)return;
    fun_wifi_secret_clear(security->ptk,sizeof(security->ptk));fun_wifi_secret_clear(security->candidate_ptk,sizeof(security->candidate_ptk));
    fun_wifi_secret_clear(security->gtk,sizeof(security->gtk));fun_wifi_secret_clear(security->pending_gtk,sizeof(security->pending_gtk));
    fun_wifi_secret_clear(security->snonce,sizeof(security->snonce));fun_wifi_secret_clear(security->anonce,sizeof(security->anonce));
    fun_wifi_secret_clear(security->tx,sizeof(security->tx));fun_wifi_secret_clear(security->last_key_digest,sizeof(security->last_key_digest));
    fun_wifi_secret_clear(security->rx_pn,sizeof(security->rx_pn));fun_wifi_secret_clear(security->gtk_rx_pn,sizeof(security->gtk_rx_pn));
    security->tx_pn=security->replay=security->candidate_replay=security->pending_gtk_rsc=0;
    security->pending=security->inflight=security->tk_valid=security->gtk_valid=security->candidate_valid=security->replay_valid=0;
    security->pending_install=security->pending_gtk_id=security->tx_protected=security->last_key_valid=security->last_key_pairwise=0;
    security->tx_bytes=0;security->state=FUN_WIFI_WPA2_IDLE;security->error=0;
}
static inline void fun_wifi_wpa2_deinit(fun_wifi_wpa2 *security)
{
    if(!security)return;
    fun_wifi_wpa2_stop(security);
    fun_wifi_secret_clear(security,sizeof(*security));
}
static inline int fun_wifi_wpa2_start(fun_wifi_wpa2 *security,const uint8_t ap[6],const uint8_t *rsn,size_t rsn_bytes,uint32_t now)
{
    if(!security||!security->initialized||!ap||(ap[0]&1u)||!fun_wifi_wpa2_rsn_compatible(rsn,rsn_bytes))return FUN_WIFI_CRYPTO_INVALID;
    fun_wifi_wpa2_stop(security);fun_radio_move(security->ap,ap,6);fun_radio_move(security->ap_rsn,rsn,rsn_bytes);
    security->ap_rsn_bytes=(uint8_t)rsn_bytes;security->state=FUN_WIFI_WPA2_WAIT_M1;security->deadline_ms=now+5000u;return 0;
}
static inline int fun_wifi_wpa2_ready(const fun_wifi_wpa2 *security)
{return security&&security->initialized&&security->state==FUN_WIFI_WPA2_ESTABLISHED&&security->tk_valid&&security->gtk_valid;}
static inline void fun_wifi_wpa2_failure(fun_wifi_wpa2 *security,int error)
{fun_wifi_wpa2_stop(security);security->state=FUN_WIFI_WPA2_FAILED;security->error=error;}
static inline int fun_wifi_wpa2_poll(fun_wifi_wpa2 *security,uint32_t now)
{
    if(!security||!security->initialized)return FUN_WIFI_CRYPTO_INVALID;
    if(security->state==FUN_WIFI_WPA2_FAILED)return security->error;
    if(security->state!=FUN_WIFI_WPA2_IDLE&&security->state!=FUN_WIFI_WPA2_ESTABLISHED&&fun_wifi_wpa2_due(now,security->deadline_ms)){
        fun_wifi_wpa2_failure(security,FUN_WIFI_CRYPTO_TIMEOUT);return security->error;}
    if(security->inflight&&fun_wifi_wpa2_due(now,security->tx_deadline_ms)){
        security->inflight=0;
        if(security->attempts>=3u){fun_wifi_wpa2_failure(security,FUN_WIFI_CRYPTO_TIMEOUT);return security->error;}
        security->pending=1;security->next_tx_ms=now+100u;
    }
    return 0;
}
static inline int fun_wifi_wpa2_mic(const uint8_t kck[16],const uint8_t *packet,size_t bytes,uint8_t mic[20])
{
    if(!packet||bytes<99u||bytes>FUN_WIFI_WPA2_EAPOL_MAX)return FUN_WIFI_CRYPTO_INVALID;
    uint8_t copy[FUN_WIFI_WPA2_EAPOL_MAX];fun_radio_move(copy,packet,bytes);for(unsigned i=81;i<97;++i)copy[i]=0;
    fun_wifi_hmac_sha1(kck,16,copy,bytes,mic);fun_wifi_secret_clear(copy,sizeof(copy));return 0;
}
static inline int fun_wifi_wpa2_queue(fun_wifi_wpa2 *security,unsigned kind,uint64_t replay,uint32_t now)
{
    unsigned data_bytes=kind==2u?sizeof(fun_wifi_wpa2_rsn_ie):0u;unsigned bytes=99u+data_bytes;
    for(unsigned i=0;i<bytes;++i)security->tx[i]=0;
    security->tx[0]=2;security->tx[1]=3;fun_wifi_put_be16(security->tx+2,bytes-4u);security->tx[4]=2;
    fun_wifi_put_be16(security->tx+5,kind==2u?0x010au:kind==4u?0x030au:0x0302u);
    fun_wifi_put_be64(security->tx+9,replay);
    if(kind==2u){fun_radio_move(security->tx+17,security->snonce,32);fun_radio_move(security->tx+99,fun_wifi_wpa2_rsn_ie,data_bytes);}
    fun_wifi_put_be16(security->tx+97,data_bytes);uint8_t mic[20];
    const uint8_t *ptk=kind==6u?security->ptk:security->candidate_ptk;
    fun_wifi_wpa2_mic(ptk,security->tx,bytes,mic);fun_radio_move(security->tx+81,mic,16);fun_wifi_secret_clear(mic,sizeof(mic));
    security->tx_bytes=(uint16_t)bytes;security->tx_kind=(uint8_t)kind;
    security->tx_protected=(uint8_t)(security->tk_valid?1u:0u);
    security->pending=1;security->inflight=0;
    security->attempts=0;security->next_tx_ms=now;return 0;
}
/* Checks only plaintext key-data IE structure. GTK installation is committed
 * after MIC, wrap-integrity, RSN binding, nonce and replay checks all pass. */
static inline int fun_wifi_wpa2_key_data(fun_wifi_wpa2 *security,const uint8_t *plain,unsigned bytes,
    int need_rsn,uint8_t gtk[16],unsigned *key_id)
{
    unsigned found=0,rsn_found=0;const uint8_t *p=plain;unsigned n=bytes;
    while(n){
        if(p[0]==0xddu&&(n==1u||p[1]==0u)){
            for(unsigned i=1;i<n;++i)if(p[i])return FUN_WIFI_CRYPTO_INVALID;
            break;
        }
        if(n<2u||p[1]>n-2u)return FUN_WIFI_CRYPTO_INVALID;
        unsigned length=p[1];
        if(p[0]==48u){if(rsn_found++||length+2u!=security->ap_rsn_bytes||
            !fun_radio_equal(p,security->ap_rsn,length+2u))return FUN_WIFI_CRYPTO_INVALID;}
        else if(p[0]==221u&&length>=4u&&p[2]==0&&p[3]==15&&p[4]==172&&p[5]==1){
            if(found++||length!=22u||(p[6]&0xf8u)||p[7])return FUN_WIFI_CRYPTO_INVALID;
            *key_id=p[6]&3u;fun_radio_move(gtk,p+8,16);
        }
        p+=length+2u;n-=length+2u;
    }
    return found==1u&&(!need_rsn||rsn_found==1u)?0:FUN_WIFI_CRYPTO_INVALID;
}
static inline void fun_wifi_wpa2_install_gtk(fun_wifi_wpa2 *security,unsigned key_id,
    const uint8_t gtk[16],uint64_t rsc)
{
    for(unsigned other=0;other<4u;++other){
        if(other!=key_id&&(security->gtk_valid&(1u<<other))){
            fun_wifi_secret_clear(security->gtk[other],sizeof(security->gtk[other]));
            fun_wifi_secret_clear(security->gtk_rx_pn[other],sizeof(security->gtk_rx_pn[other]));
            security->gtk_valid&=(uint8_t)~(1u<<other);
        }
    }
    if(!(security->gtk_valid&(1u<<key_id))||!fun_wifi_secret_equal(security->gtk[key_id],gtk,16)){
        fun_radio_move(security->gtk[key_id],gtk,16);
        for(unsigned i=0;i<17;++i)security->gtk_rx_pn[key_id][i]=rsc;
        ++security->gtk_installs;
    }else for(unsigned i=0;i<17;++i)if(security->gtk_rx_pn[key_id][i]<rsc)security->gtk_rx_pn[key_id][i]=rsc;
    security->gtk_valid|=(uint8_t)(1u<<key_id);
}
/* EAPOL-Key input, without Ethernet/LLC headers. Frames are never accepted
 * solely because a header says MIC: it is recomputed over the exact EAPOL
 * length with the MIC field zeroed. Unprotected EAPOL is rejected once a PTK
 * is installed. Invalid frames do not install keys or advance replay. */
static inline int fun_wifi_wpa2_receive_ex(fun_wifi_wpa2 *security,const uint8_t *packet,size_t bytes,
    int was_protected,uint32_t now)
{
    if(!security||!security->initialized||!packet)return FUN_WIFI_CRYPTO_INVALID;
    int error=fun_wifi_wpa2_poll(security,now);if(error)return error;
    if(bytes<99u||bytes>FUN_WIFI_WPA2_EAPOL_MAX||(packet[0]!=1u&&packet[0]!=2u)||packet[1]!=3u||
       fun_wifi_be16(packet+2)+4u!=bytes||packet[4]!=2u||fun_wifi_be16(packet+97)+99u!=bytes)return FUN_WIFI_CRYPTO_INVALID;
    unsigned info=fun_wifi_be16(packet+5),key_bytes=fun_wifi_be16(packet+97);uint64_t replay=fun_wifi_be64(packet+9);
    if(security->state==FUN_WIFI_WPA2_IDLE)return FUN_WIFI_CRYPTO_NOT_READY;
    if(security->tk_valid&&!was_protected)return FUN_WIFI_CRYPTO_NOT_READY;
    if(info==0x008au){
        if(fun_wifi_be16(packet+7)!=16u)return FUN_WIFI_CRYPTO_INVALID;
        uint8_t any=0;for(unsigned i=0;i<32;++i)any|=packet[17+i];if(!any)return FUN_WIFI_CRYPTO_INVALID;
        if(security->replay_valid&&replay<=security->replay)return FUN_WIFI_CRYPTO_REPLAY;
        unsigned same=security->candidate_valid&&!security->pending_install&&
                      fun_radio_equal(packet+17,security->anonce,32);
        if(same&&replay<security->candidate_replay)return FUN_WIFI_CRYPTO_REPLAY;
        if(!same){
            if(security->random(security->random_user,security->snonce,32))return FUN_WIFI_CRYPTO_ERROR;
            any=0;for(unsigned i=0;i<32;++i)any|=security->snonce[i];if(!any)return FUN_WIFI_CRYPTO_ERROR;
            fun_radio_move(security->anonce,packet+17,32);
            fun_wifi_wpa2_ptk(security->pmk,security->own,security->ap,security->snonce,security->anonce,security->candidate_ptk);
            security->candidate_valid=1;security->candidate_replay=replay;
            security->pending_install=0;fun_wifi_secret_clear(security->pending_gtk,sizeof(security->pending_gtk));
        }else security->candidate_replay=replay;
        /* IEEE 802.11-2016 12.7.6.2: do not update replay or leave ESTABLISHED
         * on an unauthenticated M1. */
        if(!security->tk_valid)security->state=FUN_WIFI_WPA2_WAIT_M3;
        return fun_wifi_wpa2_queue(security,2,replay,now);
    }
    unsigned pairwise=info==0x13cau,group=info==0x1382u;
    if((!pairwise&&!group)||!key_bytes||key_bytes>264u||(key_bytes&7u)||key_bytes<24u)return FUN_WIFI_CRYPTO_INVALID;
    if(pairwise&&(!security->candidate_valid||fun_wifi_be16(packet+7)!=16u||
        !fun_radio_equal(packet+17,security->anonce,32)))return FUN_WIFI_CRYPTO_NOT_READY;
    if(group&&(!security->tk_valid||security->state!=FUN_WIFI_WPA2_ESTABLISHED||security->pending_install))return FUN_WIFI_CRYPTO_NOT_READY;
    if(security->replay_valid&&replay<security->replay)return FUN_WIFI_CRYPTO_REPLAY;
    const uint8_t *ptk=group?security->ptk:security->candidate_ptk;
    uint8_t mic[20];fun_wifi_wpa2_mic(ptk,packet,bytes,mic);
    int valid=fun_wifi_secret_equal(mic,packet+81,16);fun_wifi_secret_clear(mic,sizeof(mic));
    if(!valid)return FUN_WIFI_CRYPTO_MIC;
    uint8_t digest[20];fun_wifi_sha1_digest(packet,bytes,digest);
    if(security->replay_valid&&replay==security->replay){
        if(!security->last_key_valid||security->last_key_pairwise!=pairwise||!fun_wifi_secret_equal(digest,security->last_key_digest,20))return FUN_WIFI_CRYPTO_REPLAY;
        return fun_wifi_wpa2_queue(security,pairwise?4u:6u,replay,now); /* no key/PN reinstallation */
    }
    uint8_t plain[256],gtk[16];unsigned key_id=0;
    int count=fun_wifi_aes_unwrap(&security->crypto,ptk+16,packet+99,key_bytes,plain,sizeof(plain));
    if(count<0)return count;
    error=fun_wifi_wpa2_key_data(security,plain,(unsigned)count,(int)pairwise,gtk,&key_id);
    fun_wifi_secret_clear(plain,sizeof(plain));if(error){fun_wifi_secret_clear(gtk,sizeof(gtk));return error;}
    if(packet[71]||packet[72]){fun_wifi_secret_clear(gtk,sizeof(gtk));return FUN_WIFI_CRYPTO_INVALID;}
    uint64_t rsc=0;for(unsigned i=0;i<6;++i)rsc|=(uint64_t)packet[65+i]<<(8u*i);
    fun_radio_move(security->last_key_digest,digest,20);security->last_key_pairwise=(uint8_t)pairwise;
    security->last_key_valid=1;security->replay=replay;security->replay_valid=1;
    if(pairwise){
        /* Defer PTK/GTK installation until M4 TX completes so M4 is sent under
         * the previous key state per IEEE 802.11-2016 12.7.6.5. */
        fun_radio_move(security->pending_gtk,gtk,16);fun_wifi_secret_clear(gtk,sizeof(gtk));
        security->pending_gtk_id=(uint8_t)key_id;security->pending_gtk_rsc=rsc;security->pending_install=1;
        if(!security->tk_valid)security->state=FUN_WIFI_WPA2_WAIT_M4_TX;
        return fun_wifi_wpa2_queue(security,4u,replay,now);
    }
    fun_wifi_wpa2_install_gtk(security,key_id,gtk,rsc);fun_wifi_secret_clear(gtk,sizeof(gtk));
    return fun_wifi_wpa2_queue(security,6u,replay,now);
}
static inline int fun_wifi_wpa2_receive(fun_wifi_wpa2 *security,const uint8_t *packet,size_t bytes,uint32_t now)
{return fun_wifi_wpa2_receive_ex(security,packet,bytes,0,now);}
static inline int fun_wifi_wpa2_tx(fun_wifi_wpa2 *security,uint32_t now,uint8_t *out,size_t capacity,uint32_t *token)
{
    if(!security||!out||!token)return FUN_WIFI_CRYPTO_INVALID;
    int error=fun_wifi_wpa2_poll(security,now);if(error)return error;
    if(!security->pending||security->inflight||!fun_wifi_wpa2_due(now,security->next_tx_ms))return 0;
    if(capacity<security->tx_bytes)return FUN_RADIO_CAPACITY;
    fun_radio_move(out,security->tx,security->tx_bytes);security->pending=0;security->inflight=1;
    security->tx_deadline_ms=now+500u;++security->attempts;
    if(!++security->token_counter)++security->token_counter;
    *token=security->tx_token=security->token_counter;return security->tx_bytes;
}
static inline int fun_wifi_wpa2_tx_done(fun_wifi_wpa2 *security,uint32_t token,int success,uint32_t now)
{
    if(!security||!security->initialized||(success!=0&&success!=1))return FUN_WIFI_CRYPTO_INVALID;
    if(!security->inflight||token!=security->tx_token)return FUN_WIFI_CRYPTO_REPLAY;
    int error=fun_wifi_wpa2_poll(security,now);if(error)return error;
    if(!security->inflight)return FUN_WIFI_CRYPTO_REPLAY;
    security->inflight=0;
    if(!success){
        if(security->attempts>=3u){fun_wifi_wpa2_failure(security,FUN_WIFI_CRYPTO_ERROR);return security->error;}
        security->pending=1;security->next_tx_ms=now+100u;return 0;
    }
    if(security->tx_kind==4u){
        if(security->pending_install){
            if(!security->tk_valid||!fun_wifi_secret_equal(security->ptk+32,security->candidate_ptk+32,16)){
                security->tx_pn=0;for(unsigned i=0;i<17;++i)security->rx_pn[i]=0;++security->pairwise_installs;
            }
            fun_radio_move(security->ptk,security->candidate_ptk,48);security->tk_valid=1;
            fun_wifi_wpa2_install_gtk(security,security->pending_gtk_id,security->pending_gtk,security->pending_gtk_rsc);
            fun_wifi_secret_clear(security->candidate_ptk,sizeof(security->candidate_ptk));
            fun_wifi_secret_clear(security->pending_gtk,sizeof(security->pending_gtk));
            security->candidate_valid=0;security->pending_install=0;security->pending_gtk_id=0;security->pending_gtk_rsc=0;
        }
        security->state=FUN_WIFI_WPA2_ESTABLISHED;
    }
    return 0;
}
static inline int fun_wifi_wpa2_seal(fun_wifi_wpa2 *security,const uint8_t *input,size_t bytes,uint8_t *out,size_t capacity)
{
    if(!fun_wifi_wpa2_ready(security))return FUN_WIFI_CRYPTO_NOT_READY;
    return fun_wifi_ccmp_seal(&security->crypto,security->ptk+32,&security->tx_pn,0,input,bytes,out,capacity);
}
static inline int fun_wifi_wpa2_open_with_pn(fun_wifi_wpa2 *security,const uint8_t *input,size_t bytes,
    uint8_t *out,size_t capacity,uint64_t *pn_override)
{
    if(!fun_wifi_wpa2_ready(security))return FUN_WIFI_CRYPTO_NOT_READY;
    fun_wifi_frame frame;int error=fun_wifi_frame_parse(input,bytes,&frame);if(error)return error;
    if((frame.control&0x300u)!=0x200u||!fun_radio_equal(frame.address2,security->ap,6)||frame.body_bytes<16u)return FUN_WIFI_CRYPTO_INVALID;
    unsigned h=(unsigned)frame.header_bytes,key_id=input[h+3]>>6,group=frame.address1[0]&1u;
    unsigned tid=(frame.control&0x80u)?input[24]&15u:16u;
    if(group){
        if(!(security->gtk_valid&(1u<<key_id)))return FUN_WIFI_CRYPTO_NOT_READY;
        uint64_t *pn=pn_override?pn_override:&security->gtk_rx_pn[key_id][tid];
        return fun_wifi_ccmp_open(&security->crypto,security->gtk[key_id],pn,key_id,input,bytes,out,capacity);
    }
    if(key_id||!fun_radio_equal(frame.address1,security->own,6))return FUN_WIFI_CRYPTO_INVALID;
    uint64_t *pn=pn_override?pn_override:&security->rx_pn[tid];
    return fun_wifi_ccmp_open(&security->crypto,security->ptk+32,pn,0,input,bytes,out,capacity);
}
static inline int fun_wifi_wpa2_open(fun_wifi_wpa2 *security,const uint8_t *input,size_t bytes,uint8_t *out,size_t capacity)
{return fun_wifi_wpa2_open_with_pn(security,input,bytes,out,capacity,NULL);}
#endif
