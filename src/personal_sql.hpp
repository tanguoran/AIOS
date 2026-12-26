#pragma once
#include <sqlite3.h>
#include <cstdint>
#include <string>
#include <sys/types.h>

namespace aios::personal::sql {
using std::string;
using Millis=int64_t;
struct Statement {
    sqlite3_stmt* s=nullptr;
    bool valid=false;
    Statement(sqlite3* db,const char* sql){
        valid=sqlite3_prepare_v2(db,sql,-1,&s,nullptr)==SQLITE_OK;
    }
    ~Statement(){sqlite3_finalize(s);}
    Statement(const Statement&)=delete;
    Statement& operator=(const Statement&)=delete;
    Statement& put(int i,const string& a){
        if(valid)valid=sqlite3_bind_text(s,i,a.c_str(),int(a.size()),SQLITE_TRANSIENT)==SQLITE_OK;
        return *this;
    }
    Statement& put(int i,Millis n){
        if(valid)valid=sqlite3_bind_int64(s,i,n)==SQLITE_OK;
        return *this;
    }
    Statement& object(uid_t uid,const string& key){return put(1,uid).put(2,key);}
    int step(){return valid?sqlite3_step(s):SQLITE_ERROR;}
    bool done(){return step()==SQLITE_DONE;}
    Millis num(int n)const{return sqlite3_column_int64(s,n);}
    bool isNull(int n)const{return sqlite3_column_type(s,n)==SQLITE_NULL;}
    string text(int n)const{
        auto* t=sqlite3_column_text(s,n);
        return t?string(reinterpret_cast<const char*>(t),size_t(sqlite3_column_bytes(s,n))):string{};
    }
};
inline bool run(sqlite3* db,const char* sql){return sqlite3_exec(db,sql,nullptr,nullptr,nullptr)==SQLITE_OK;}
struct Transaction {
    sqlite3* db;
    bool active;
    explicit Transaction(sqlite3* d):db(d),active(run(db,"BEGIN IMMEDIATE")){}
    bool finish(){
        if(active&&run(db,"COMMIT")){active=false;return true;}
        return false;
    }
    ~Transaction(){if(active)run(db,"ROLLBACK");}
};
} // namespace aios::personal::sql
