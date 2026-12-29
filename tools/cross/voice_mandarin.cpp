// Standalone Ekho driver. The guest UI only supplies plain text on stdin.
// Built with Ekho 9.0 (GPL-2.0-or-later) and eSpeak NG (GPL-3.0-or-later).
// SPDX-License-Identifier: GPL-3.0-or-later
#include <ekho.h>
#include <cstdio>
#include <iostream>
#include <string>
#include <unistd.h>

namespace {
bool emitted=false;
int emit(short* samples,int frames,void*,ekho::OverlapType){
    if(!samples||frames<=0)return 0;
    if(std::fwrite(samples,sizeof(short),frames,stdout)!=size_t(frames))_exit(3);
    emitted=true;
    return 0;
}
}

int main(){
    // Output is mono, 22050 Hz S16_LE for the packaged Mandarin voice.
    // Never accept a path, SSML, phonetic directives or playback commands.
    std::setvbuf(stdout,nullptr,_IONBF,0);
    ekho::Ekho reader("Mandarin");
    reader.disableSsml();
    std::string phrase;
    auto speak=[&]{
        if(phrase.find_first_not_of(" \t\r\n")!=std::string::npos)
            reader.synth4(phrase,emit,nullptr);
        phrase.clear();
    };
    // Keep the cost of reading a long reply bounded per chunk, including
    // single lines of source code. Never split a UTF-8 character.
    char c;
    while(std::cin.get(c)){
        if(c=='\n'){speak();continue;}
        if(c=='<'||c=='>'||c=='['||c==']'||static_cast<unsigned char>(c)<32)c=' ';
        if((c&0xc0)!=0x80&&(phrase.size()>=768||(phrase.size()>=256&&c==' ')))speak();
        phrase+=c;
    }
    speak();
    return emitted?0:1;
}
