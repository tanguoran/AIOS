// Pre-render labels and common Chinese characters for local development. The guest gets coverage
// masks, not font files, CoreText, or a precomposed UI.
#import <Foundation/Foundation.h>
#import <CoreText/CoreText.h>
#import <CoreGraphics/CoreGraphics.h>
#include <cstdio>
#include <set>
#include <vector>
#include <cstdint>
int main(int argc,char** argv) {
    if (argc!=2) return 1;
    @autoreleasepool {
        NSString *labels=@"重组画布体素调节颗粒大小浮雕高度离散程度恢复默认重新聚合全部相册照片视频时钟清单"
        @"拍摄雪山上的第一束光海浪拍打礁石日落时长镜头珠穆朗玛峰玉龙雪马特洪峰"
        @"星期一二三四五六日月年东京本地时间世界操作说明使用帮助拖动对象双击放大缩小点选切换"
        @"播放暂停上一张下一张滚轮或调整按键空格关闭退出聚焦重置居中移动左右箭头单击保存"
        @"关机取消确认是否安全返回再见正在请稍候重新启动系统清空收起显示全部内容数据保留"
        @"自由摆放任意位置改变尺寸从核心读取离线请检查磁盘无法存储状态已连接当前会话"
        @"原生图形交互模式分辨率屏幕边缘动态深度鼠标键盘提示和修改勾选还原顺序"
        @"。，、：？（）·—–‑−•‧…／｜・※〒〜～"
        @"↖↗↘↙⇧⇩⇦⇨↔↕↑↓←→➜▶▷◀◁▲△▼▽◆◇■□●○◎◉◯⬤★☆✓✗×±≈≠≤≥℃°µ";
        std::set<uint16_t> chars;
        // Keep both weights for static labels and dynamic cards.
        for (NSString *source in @[@"src/protocol_scenes.hpp",@"src/protocol_scenes.cpp",@"src/protocol_ui.cpp",
                                    @"src/protocol_main.cpp",@"src/result_verification.hpp",
                                    @"src/folder_view.hpp",@"src/folder_cards.cpp",@"src/folder_paint.hpp",
                                    @"src/folder_jobs.cpp",@"src/window_manager.hpp",
                                    @"build/native-assets/han.txt"]) {
            NSString *s=[NSString stringWithContentsOfFile:source encoding:NSUTF8StringEncoding error:nullptr];
            if (!s) return 3;
            for (NSUInteger i=0;i<s.length;i++){
                unichar c=[s characterAtIndex:i];
                if (c>127) chars.insert(c);
            }
        }
        for(int c=32;c<127;c++)chars.insert(c);
        for(NSUInteger i=0;i<labels.length;i++)chars.insert([labels characterAtIndex:i]);
        FILE* f=fopen(argv[1],"wb");
        if(!f)return 2;
        auto gray=CGColorSpaceCreateDeviceGray();
        auto white=CGColorCreateGenericGray(1,1);
        for(int weight=0;weight<2;weight++){
            for(uint16_t code:chars) @autoreleasepool {
                const bool cjk=code>127;
                auto font=CTFontCreateWithName(cjk?(weight?CFSTR("PingFangSC-Semibold"):CFSTR("PingFangSC-Regular")):
                    (weight?CFSTR("HelveticaNeue-Bold"):CFSTR("HelveticaNeue-Medium")),48,nullptr);
                auto text=[NSString stringWithCharacters:&code length:1];
                NSDictionary* attrs=@{(id)kCTFontAttributeName:(id)font,(id)kCTForegroundColorAttributeName:(id)white};
                auto attributed=[[NSAttributedString alloc] initWithString:text attributes:attrs];
                auto line=CTLineCreateWithAttributedString((CFAttributedStringRef)attributed);
                uint16_t meta[3]={code,uint16_t(weight),uint16_t(CTLineGetTypographicBounds(line,nullptr,nullptr,nullptr)*64+.5)};
                unsigned char mask[64*64]={};
                auto ctx=CGBitmapContextCreate(mask,64,64,8,64,gray,kCGImageAlphaNone);
                CGContextSetShouldSmoothFonts(ctx,false);
                CGContextSetShouldAntialias(ctx,true);
                CGContextSetTextPosition(ctx,6,14);
                CTLineDraw(line,ctx);
                CGContextRelease(ctx);
                CFRelease(font);CFRelease(line);[attributed release];
                fwrite(meta,1,sizeof(meta),f);fwrite(mask,1,sizeof(mask),f);
            }
        }
        CGColorSpaceRelease(gray);CGColorRelease(white);
        return fclose(f)!=0;
    }
}
