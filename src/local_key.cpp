#include "local_key.hpp"
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <linux/fs.h>
#include <sys/syscall.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <sys/stat.h>
#include <unistd.h>

namespace ai {
namespace {
constexpr char filename[]="deepseek.v1";
constexpr char pending[]=".deepseek.new";
constexpr char home[]="credentials-1000";
constexpr unsigned char magic[8]={'A','I','O','S','K','0','0','1'};
constexpr uid_t owner=1000;
constexpr size_t prefix=8+16+12;
struct Record {
    unsigned char version[8],salt[16],nonce[12],cipher[LocalKey::limit],tag[16];
};
static_assert(sizeof(Record)==prefix+LocalKey::limit+16);
struct Derived {
    unsigned char bytes[32]{};
    ~Derived(){OPENSSL_cleanse(bytes,sizeof bytes);}
};
bool keyFormat(const unsigned char* bytes,size_t len){
    return len>3&&len<=LocalKey::limit&&!std::memcmp(bytes,"sk-",3)&&
           std::all_of(bytes,bytes+len,[](unsigned char c){return c>32&&c<127;});
}
bool validFile(const struct stat& st){
    return S_ISREG(st.st_mode)&&st.st_uid==owner&&st.st_nlink==1&&
        (st.st_mode&07777)==0600&&st.st_size==sizeof(Record);
}
bool load(int dir,Record& r){
    int f=openat(dir,filename,O_RDONLY|O_NONBLOCK|O_NOFOLLOW|O_CLOEXEC);
    if(f<0)return false;
    struct stat st{};
    bool ok=!fstat(f,&st)&&validFile(st)&&read(f,&r,sizeof r)==ssize_t(sizeof r)&&
            !std::memcmp(r.version,magic,sizeof magic);
    close(f);
    return ok;
}
bool store(int dir,const Record& r){
    // Only the ciphertext ever reaches the filesystem. Publish without
    // replacing another key, even if another save finished concurrently.
    if(unlinkat(dir,pending,0)&&errno!=ENOENT)return false;
    int f=openat(dir,pending,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
    if(f<0)return false;
    bool ok=write(f,&r,sizeof r)==ssize_t(sizeof r)&&!fsync(f);
    if(close(f))ok=false;
    if(ok)ok=!syscall(SYS_renameat2,dir,pending,dir,filename,RENAME_NOREPLACE);
    if(!ok)unlinkat(dir,pending,0);
    return ok&&!fsync(dir);
}
}

void LocalKey::openVolume(){
    if(dir>=0||geteuid()!=0||access("/run/aios-mounted",F_OK))return;
    struct stat root{},disk{},slot{};
    int volume=open("/data",O_DIRECTORY|O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
    if(volume<0)return;
    if(!stat("/",&root)&&!fstat(volume,&disk)&&disk.st_dev!=root.st_dev&&
       !disk.st_uid&&!(disk.st_mode&0022)){
        bool fresh=!mkdirat(volume,home,0700);
        if(fresh||errno==EEXIST){
            int fd=openat(volume,home,O_DIRECTORY|O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
            if(fd>=0){
                if((!fresh||!fchown(fd,owner,owner))&&!fstat(fd,&slot)&&
                   slot.st_dev==disk.st_dev&&slot.st_uid==owner&&slot.st_gid==owner&&
                   (slot.st_mode&07777)==0700)dir=fd;
                else close(fd);
            }
        }
    }
    close(volume);
}

LocalKey::State LocalKey::state()const{
    if(dir<0)return State::Unavailable;
    struct stat st{};
    if(fstatat(dir,filename,&st,AT_SYMLINK_NOFOLLOW))return errno==ENOENT?State::Empty:State::Unavailable;
    return validFile(st)?State::Saved:State::Invalid;
}

bool LocalKey::erase(){
    if(running||dir<0)return false;
    reset();
    return !unlinkat(dir,filename,0)&&!fsync(dir);
}

void LocalKey::Entry::wipe(){
    OPENSSL_cleanse(data.data(),data.size());
    used=0;
}
void LocalKey::reset(){
    if(running)return;
    for(auto& field:fields)field.wipe();
    result=Result::Idle;
}
LocalKey::~LocalKey(){
    if(running){pthread_join(worker,nullptr);running=false;}
    reset();
    if(dir>=0)close(dir);
}
size_t LocalKey::length(int i)const{
    return !running&&i>=0&&i<3?fields[i].used:0;
}
bool LocalKey::edit(int i,char c){
    if(running||i<0||i>=3)return false;
    auto& field=fields[i];
    if(!c)field.wipe();
    else if(c=='\b'){
        if(field.used)field.data[--field.used]=0;
    }else if(c>=(i?32:33)&&c<127&&field.used<(i?maxPass:limit)){
        field.data[field.used++]=static_cast<unsigned char>(c);
    }else return false;
    return true;
}

LocalKey::Result LocalKey::begin(bool create){
    if(running)return Result::Busy;
    if(dir<0)return Result::Failed;
    if(create&&state()!=State::Empty)return Result::Exists;
    if((create&&!keyFormat(fields[0].data.data(),fields[0].used))||
       fields[1].used<minPass||
       std::all_of(fields[1].data.begin(),fields[1].data.end(),[](unsigned char c){return !c||c==' ';}))
        return Result::InvalidInput;
    if(create&&CRYPTO_memcmp(fields[1].data.data(),fields[2].data.data(),limit))
        return Result::Mismatch;
    fields[2].wipe();
    creating=create;
    done=false;
    result=Result::Busy;
    if(pthread_create(&worker,nullptr,work,this)){
        reset();
        return Result::Failed;
    }
    running=true;
    return Result::Busy;
}
void* LocalKey::work(void* ptr){
    auto& self=*static_cast<LocalKey*>(ptr);
    self.result=self.process();
    self.fields[1].wipe();
    if(self.result!=Result::Ready)self.fields[0].wipe();
    self.done.store(true,std::memory_order_release);
    return nullptr;
}
LocalKey::Result LocalKey::poll(){
    if(running){
        if(!done.load(std::memory_order_acquire))return Result::Busy;
        pthread_join(worker,nullptr);
        running=false;
    }
    return result;
}
std::string_view LocalKey::secret()const{
    if(running||result!=Result::Ready)return {};
    return {reinterpret_cast<const char*>(fields[0].data.data()),fields[0].used};
}

LocalKey::Result LocalKey::process(){
    Record r{};
    if(creating){
        std::memcpy(r.version,magic,sizeof magic);
        if(RAND_bytes(r.salt,sizeof r.salt)!=1||RAND_bytes(r.nonce,sizeof r.nonce)!=1)return Result::Failed;
    }else if(!load(dir,r))return Result::Failed;
    // Fixed v1 parameters. Disk bytes never control memory or iteration costs.
    const auto& pass=fields[1];
    Derived key;
    if(EVP_PBE_scrypt(reinterpret_cast<const char*>(pass.data.data()),pass.used,r.salt,sizeof r.salt,
                      1U<<17,8,1,192U<<20,key.bytes,sizeof key.bytes)!=1)return Result::Failed;
    auto& api=fields[0];
    auto* ctx=EVP_CIPHER_CTX_new();
    if(!ctx)return Result::Failed;
    int count=0,tail=0;
    unsigned char end[EVP_MAX_BLOCK_LENGTH]{};
    bool ok=EVP_CipherInit_ex(ctx,EVP_aes_256_gcm(),nullptr,key.bytes,r.nonce,creating?1:0)==1&&
            EVP_CipherUpdate(ctx,nullptr,&count,reinterpret_cast<const unsigned char*>(&r),prefix)==1;
    if(creating){
        ok=ok&&EVP_CipherUpdate(ctx,r.cipher,&count,api.data.data(),limit)==1&&count==int(limit)&&
           EVP_CipherFinal_ex(ctx,end,&tail)==1&&!tail&&
           EVP_CIPHER_CTX_ctrl(ctx,EVP_CTRL_GCM_GET_TAG,sizeof r.tag,r.tag)==1;
    }else{
        api.wipe();
        ok=ok&&EVP_CipherUpdate(ctx,api.data.data(),&count,r.cipher,limit)==1&&count==int(limit)&&
           EVP_CIPHER_CTX_ctrl(ctx,EVP_CTRL_GCM_SET_TAG,sizeof r.tag,r.tag)==1&&
           EVP_CipherFinal_ex(ctx,end,&tail)==1&&!tail;
    }
    OPENSSL_cleanse(end,sizeof end);
    EVP_CIPHER_CTX_free(ctx);
    if(!ok)return creating?Result::Failed:Result::Wrong;
    if(creating)return store(dir,r)?Result::Ready:Result::Failed;
    api.used=std::find(api.data.begin(),api.data.end(),0)-api.data.begin();
    return keyFormat(api.data.data(),api.used)?Result::Ready:Result::Wrong;
}
} // namespace ai
