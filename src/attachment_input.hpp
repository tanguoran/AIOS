// Selection retains a local versioned reference. Only an explicit Send reads
// it, through Core. Never reuse an invisible attachment for a later question.
void Session::detach(){
    file.abandon();
    selectedAttachment={};
    ui.attachmentName.clear();
    ui.preparingAttachment=false;
    pendingQuestion.clear();
}
bool Session::attachmentTick(){
    auto notice=[&](const char* text){
        s.notice=text;noticeUntil=std::time(nullptr)+4;
    };
    auto entry=folders.takeAttachment();
    if(!entry.id.empty()){
        detach();
        const auto kind=ai::mediaFormat(ai::extension(entry.name));
        if(!chat.mediaAvailable())notice("请先连接 DeepSeek");
        else if(kind==ai::FileType::Unsupported)notice("请选择图片、PDF、Office 文件或文本");
        else if(entry.bytes<=0)notice("无法发送空附件");
        else if(uint64_t(entry.bytes)>(kind==ai::FileType::Image?ai::maxImageBytes:ai::maxDocumentBytes))
            notice("附件过大，图片上限 16 MiB，文档 32 MiB");
        else if(!ui.working&&ui.panel==Panel::None&&!entry.folder){
            folders.blur();
            ui.ime.reset();ui.focus.clear();ui.blurAnswers();
            ui.typing=true;
            ui.attachmentName=entry.name;
            selectedAttachment=std::move(entry);
        }
        return true;
    }
    if(!selectedAttachment.id.empty()&&(!ui.typing||ui.working||ui.panel!=Panel::None||
       !chat.mediaAvailable()||ui.attachmentName!=selectedAttachment.name))detach();
    string data,error;
    if(!file.receive(data,error))return false;
    if(ui.preparingAttachment){
        auto question=std::move(pendingQuestion);
        auto ext=ai::extension(selectedAttachment.name);
        detach();
        if(!error.empty()||data.empty())notice("附件无法读取或已改变，请重新选择，未发送");
        else submit(question,{ai::MediaInput::Prepare,std::move(data),std::move(ext)});
    }
    return true;
}
