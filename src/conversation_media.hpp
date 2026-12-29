// Included once in conversation.cpp. The event loop owns grants, tool IDs,
// prepared attachments and the transcript. Workers only perform I/O.
bool Conversation::mediaAvailable()const{
    return networkEnabled&&ui.enabled&&!compat&&!staged&&supportsCloudTools(cfg);
}
bool Conversation::searchAllowed()const{
    return mediaAvailable()&&direct&&context.covered()&&!context.restricted()&&!granted&&
           !recovery.applies&&!recovery.resumed&&ui.prefs.state.valid&&
           ui.prefs.state.values[aios::settings::Search];
}
bool Conversation::startMedia(MediaInput input){
    if(workerRunning)return false;
    media.task=std::move(input);
    media.reply={};
    media.running=true;
    ui.cleaningUpload=media.task.kind==MediaInput::Erase;
    switch(media.task.kind){
        case MediaInput::Search:ui.mediaStatus="正在联网搜索";break;
        case MediaInput::Transcribe:ui.mediaStatus="正在识别语音";break;
        case MediaInput::Prepare:ui.mediaStatus="正在处理附件";break;
        case MediaInput::Erase:ui.mediaStatus="正在清理云端附件";break;
    }
    if(startWorker())return true;
    media.task={};
    media.running=ui.cleaningUpload=false;
    ui.mediaStatus.clear();
    return false;
}
bool Conversation::transcribe(string wav){
    if(!mediaAvailable()||ui.working||workerRunning||wav.empty())return false;
    media={};
    cancel=false;
    turn=ui.model.turn;
    deadline=ms()+cfg.timeoutMs;
    ui.transcribing=startMedia({MediaInput::Transcribe,std::move(wav),{}});
    return ui.transcribing;
}
bool Conversation::mediaTick(){
    if(media.task.kind!=MediaInput::Erase)active();
    if(!done)return false;
    pthread_join(worker,nullptr);
    workerRunning=media.running=ui.cleaningUpload=false;
    auto kind=media.task.kind;
    media.task={};
    auto response=std::exchange(media.reply,Result{});
    ui.mediaStatus.clear();
    if(kind==MediaInput::Transcribe){
        ui.transcribing=ui.working=false;
        if(wipeAfterJoin){wipe(cfg.key);wipeAfterJoin=false;}
        if(!cancel&&mediaAvailable()){
            if(response.error.empty()&&response.message.contains("text")&&response.message["text"].is_string())
                ui.heard=response.message["text"].get<string>();
            else ui.answerStatus(response.error=="no_speech"?"没有听清，请重试":"语音识别失败，请检查云端连接");
        }
        return true;
    }
    if(kind==MediaInput::Erase){
        media.cleanupUnknown=!response.error.empty();
        const string status=std::move(media.finishing);
        finish(status);
        return true;
    }
    if(kind==MediaInput::Prepare){
        if(response.error.empty()&&response.message.is_object()){
            media.attachment=std::make_shared<Attachment>();
            auto& a=*media.attachment;
            if(response.message.contains("id")&&response.message["id"].is_string())
                a.fileId=response.message["id"].get<string>();
            if(response.message.contains("image")&&response.message["image"].is_string())
                a.image=std::move(response.message["image"].get_ref<string&>());
            if(a.fileId.empty()==a.image.empty())response.error="protocol";
        }else if(response.error.empty())response.error="protocol";
        if(!response.error.empty()){
            // An interrupted POST may have reached the service without
            // returning an ID. Never list or delete unrelated account files.
            media.cleanupUnknown=(response.status==0||response.error=="protocol"||response.status>=500)&&
                                 response.error!="image_format"&&response.error!="file_format";
            finish("AI error: attachment_"+response.error+" http="+std::to_string(response.status));
            return true;
        }
    }else{
        const size_t index=media.searches.front().first;
        media.searches.pop_front();
        if(index>=request.messages.size()||!searchAllowed()||cancel){
            cancel=true;finish(interrupted());return true;
        }
        auto& reply=response.message;
        if(response.error.empty()&&reply.contains("results")&&reply.at("results").is_array()){
            for(auto& item:reply.at("results")){
                const auto& url=item.at("url").get_ref<const string&>();
                auto it=std::find_if(media.sources.begin(),media.sources.end(),[&](const auto& s){return s.url==url;});
                if(it==media.sources.end()){
                    media.sources.push_back({url,item.at("title").get<string>()});
                    item["source"]=media.sources.size();
                }else item["source"]=1+(it-media.sources.begin());
            }
            reply["status"]="ok";
            reply["remaining_searches"]=maxLookups-media.queries.size();
        }else reply={{"status","unavailable"},{"error","search_failed"},{"http",response.status}};
        request.messages[index]["content"]=reply.dump();
        if(!sendPacket("+[web_search "+reply.at("status").get<string>()+"] ")){
            finish("AI error: terminal_write");return true;
        }
    }
    if(!active()||!ui.enabled||!context.covered()){cancel=true;finish(interrupted());}
    else if(!launch())finish(cancel?interrupted():"AI error: worker");
    return true;
}
string Conversation::citations()const{
    if(media.sources.empty())return {};
    string lines="\n\n搜索来源";
    int i=0;
    for(const auto& s:media.sources)
        lines+="\n["+std::to_string(++i)+"] "+s.title+"\n"+s.url;
    return lines;
}
