#pragma once
#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ai {
// Only the trusted composer can produce a media input. Neither the MCP
// catalog nor the message history contains any input bytes or file handles.
constexpr size_t maxImageBytes=16*1024*1024, maxDocumentBytes=32*1024*1024;
enum class FileType { Unsupported, Image, Document, Text };
inline constexpr std::string_view imageExtensions[]={"png","jpeg","jpg","webp","gif"};
inline constexpr std::string_view layoutExtensions[]={"pdf","doc","docx","ppt","pptx"};
inline constexpr std::string_view textExtensions[]={
    "txt","md","csv","json","xlsx","xls","epub","py","cpp","c","h","js","ts","html","css","xml","log"
};
inline FileType mediaFormat(std::string_view ext){
    for(auto e:imageExtensions)if(ext==e)return FileType::Image;
    for(auto e:layoutExtensions)if(ext==e)return FileType::Document;
    for(auto e:textExtensions)if(ext==e)return FileType::Text;
    return FileType::Unsupported;
}
inline std::string extension(std::string_view name){
    const auto pos=name.rfind('.');
    if(pos==name.npos||pos==0||name.size()-pos>6)return {};
    auto ext=std::string(name.substr(pos+1));
    for(auto& c:ext)if(c>='A'&&c<='Z')c+=32;
    return ext;
}
struct MediaInput {
    enum Kind { Search, Transcribe, Prepare, Erase } kind=Search;
    std::string data,ext;
};
struct Evidence {
    std::string url,title;
};
struct Attachment {
    std::string fileId;
    std::string image; // validated, base64 image URL. Only used for inline images.
};
} // namespace ai
