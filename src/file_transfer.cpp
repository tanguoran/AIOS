#include "file_store.hpp"
#include "file_home.hpp"
#include "file_blocks.hpp"

namespace aios::files {
// All references to an immutable blob share its integrity state. Remember a
// detected bad block, including a non-leading block, for this worker lifetime.
// Never write to the catalog during a read, even on damaged read-only media.
string FileStore::read_checked(const string& blob, Number total, Number offset, Number length, string& bytes) {
    if (damaged.count(blob)) return "corrupt";
    auto err=read_blob(bytes_dir,blob,total,offset,length,bytes);
    if (err=="corrupt") damaged.insert(blob);
    return err;
}

Json FileStore::transfer(const Json& q,int buffer) {
    auto op = str(q,"op");
    if (op=="read.open" || op=="write.begin") {
        if (streams.size()>=16) return fail("busy");
        Stream s;
        Node n;
        Json response=ok();
        if (op=="read.open") {
            if (!fields(q,{"op","node_ref","version_ref"})) return fail("invalid");
            s.node=str(q,"node_ref");
            if (!live(s.node,n,&s.lineage) || n.dir) return fail("not_found");
            bool history=q.contains("version_ref");
            Statement current(db, history ?
                "SELECT blob,size,id,rev FROM versions WHERE node=? AND id=?" :
                "SELECT blob,size,id,rev FROM versions WHERE node=? AND rev=?");
            current.put(1,s.node);
            if (history) current.put(2,str(q,"version_ref")); else current.put(2,n.content);
            auto state=current.step();
            if (state==SQLITE_ROW) {
                s.blob=current.text(0);
                s.size=current.num(1);
                s.version=current.text(2);
                response["content_rev"]=current.num(3);
                string check;
                auto error=read_checked(s.blob,s.size,0,1,check);
                if (!error.empty()) return fail(error);
            } else if (home && state==SQLITE_DONE && (!history || key(str(q,"version_ref")))) {
                auto err=home->read(n,str(q,"version_ref"),s);
                if (!err.empty()) return fail(err);
                response["content_rev"]=n.content;
            } else return fail(history ? "not_found" : "corrupt");
            response["version_ref"]=s.version;
        } else {
            s.size=number(q,"bytes");
            if (s.size<0 || s.size>max_bytes) return fail("invalid_length");
            if (q.contains("node_ref")) {
                if (!fields(q,{"op","node_ref","base_rev","bytes"})) return fail("invalid");
                s.node=str(q,"node_ref");
                if (!live(s.node,n,&s.lineage) || n.dir) return fail("not_found");
                if (n.content!=number(q,"base_rev")) {
                    auto denied=fail("stale_content");
                    denied["current_rev"]=n.content;
                    return denied;
                }
                s.action={{"op","save_text"},{"node_ref",s.node},{"base_rev",n.content},{"text",""}};
            } else {
                if (!fields(q,{"op","parent_ref","name","bytes","on_conflict"}) ||
                    (q.contains("on_conflict") && str(q,"on_conflict")!="keep_both")) return fail("invalid");
                s.node=str(q,"parent_ref");
                string name=str(q,"name"), conflict;
                if (!valid_name(name)) return fail("invalid_name");
                if (!live(s.node,n,&s.lineage) || !n.dir) return fail("parent_missing");
                if (!q.contains("on_conflict") && child(s.node,name,conflict)) return fail("name_conflict");
                s.action={{"op","create_text"},{"parent_ref",s.node},{"name",name},{"text",""}};
            }
            s.operation=token();
            if (s.operation.empty()) return fail("unavailable");
            s.writer=std::make_unique<BlobWriter>(bytes_dir,s.size);
            if (s.writer->fd<0) return fail(file_error());
            s.writer->keep_both=q.contains("on_conflict");
            response["operation_ref"]=s.operation;
        }
        s.expires=monotonic()+300;
        string ref=token();
        if (ref.empty()) return fail("unavailable");
        response["stream_ref"]=ref;
        response["bytes"]=s.size;
        response["max_chunk"]=max_chunk;
        response["max_block"]=block_limit;
        streams.emplace(ref,std::move(s));
        return response;
    }
    auto at=streams.find(str(q,"stream_ref"));
    if (at==streams.end()) return fail("invalid_stream");
    auto& s=at->second;
    if ((op.rfind("write.",0)==0)!=bool(s.writer)) return fail("invalid_stream");
    if (op=="read.close" || op=="write.abort") {
        if (!fields(q,{"op","stream_ref"})) return fail("invalid");
        streams.erase(at);
        return ok();
    }
    Node n;
    string chain;
    if (!live(s.node,n,&chain) || chain!=s.lineage) {
        streams.erase(at);
        return fail("stale_target");
    }
    s.expires=monotonic()+300;
    auto range=[&](Number offset,Number length,string& bytes){
        return s.native?native_read(*s.native,s.stamp,s.size,offset,length,bytes):
                        read_checked(s.blob,s.size,offset,length,bytes);
    };
    if(op=="read.block"){
        if(!fields(q,{"op","stream_ref","offset","length"}))return fail("invalid");
        Number offset=number(q,"offset"),length=number(q,"length");
        if(length<1||length>Number(block_limit)||offset<0||offset>s.size-length)return fail("invalid_range");
        if(!block_buffer(buffer,s.size,false))return fail("invalid_buffer");
        string bytes;
        auto error=range(offset,length,bytes);
        if(!error.empty())return fail(error);
        if(Number(bytes.size())!=length||pwrite(buffer,bytes.data(),bytes.size(),offset)!=length)
            return fail("transfer");
        return {{"status","ok"},{"offset",offset},{"length",length},{"eof",offset+length==s.size}};
    }
    if (op=="read.range") {
        if (!fields(q,{"op","stream_ref","offset","length"})) return fail("invalid");
        auto offset=number(q,"offset");
        string bytes;
        if(number(q,"length")>max_chunk)return fail("invalid_range");
        auto error=range(offset,number(q,"length"),bytes);
        if (!error.empty()) return fail(error);
        return {{"status","ok"},{"offset",offset},{"hex",hex(bytes)},{"eof",offset+Number(bytes.size())==s.size}};
    }
    if (op=="write.chunk"||op=="write.block") {
        if (number(q,"offset")!=s.writer->received) return fail("invalid_offset");
        string bytes;
        if(op=="write.block"){
            if(!fields(q,{"op","stream_ref","offset","length"}))return fail("invalid");
            auto length=number(q,"length");
            if(length<1||length>Number(block_limit)||length>s.size-s.writer->received)return fail("invalid_length");
            if(!block_buffer(buffer,length,true))return fail("invalid_buffer");
            bytes.resize(length);
            if(pread(buffer,bytes.data(),length,0)!=length)return fail("transfer");
        }else{
            if (!fields(q,{"op","stream_ref","offset","hex"})) return fail("invalid");
            if (!decode(str(q,"hex"),bytes)) return fail("invalid_chunk");
        }
        auto error=s.writer->append(bytes);
        if (!error.empty()) {
            streams.erase(at);
            return fail(error);
        }
        return {{"status","ok"},{"received",s.writer->received}};
    }
    if (op!="write.commit" || !fields(q,{"op","stream_ref"})) return fail("invalid");
    if (s.writer->received!=s.size) return fail("incomplete");
    // Make the stream single-use before attempting publication. On a lost
    // reply the caller can still ask about the preallocated operation_ref.
    Stream sealed=std::move(s);
    streams.erase(at);
    return batch(Json::array({sealed.action}),sealed.operation,false,sealed.writer.get());
}
} // namespace aios::files
