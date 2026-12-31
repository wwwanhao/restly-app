#pragma once
#include "application.hpp"
namespace restly::reading {
constexpr Color print=0x29251f,signature=0x795634,leaf=0xfffaf1;
struct Line {
    Str text;
    Face face;
    int size,width;
    size_t start;
};
// Measure the actual selected font. An unbundled character in a personal excerpt
// falls back with its line, without changing the font of the rest of the app.
inline std::vector<Line> typeset(Canvas& c,const Str& text,Face face,int size,int width){
    std::vector<Line> lines;
    int state=SaveDC(c.dc);
    auto font=c.art.font(c.px(size),400,face);
    SelectObject(c.dc,font);
    auto measure=[&](const Str& s){
        SIZE v{};
        GetTextExtentPoint32W(c.dc,s.c_str(),int(s.size()),&v);
        return int(std::ceil(v.cx/c.scale));
    };
    for(size_t from=0;from<text.size();){
        size_t end=text.find(L'\n',from);
        if(end==Str::npos)end=text.size();
        if(from==end)lines.push_back({L"",face,size,0,from});
        while(from<end){
            SelectObject(c.dc,font);
            Face used=face;
            int n=0;SIZE extent{};
            auto fit=[&](){
                GetTextExtentExPointW(c.dc,text.data()+from,int(end-from),c.px(width),&n,nullptr,&extent);
                n=std::max(1,n);
            };
            fit();
            std::vector<WORD> glyphs(n);
            if(GetGlyphIndicesW(c.dc,text.data()+from,n,glyphs.data(),GGI_MARK_NONEXISTING_GLYPHS)==GDI_ERROR||
               std::find(glyphs.begin(),glyphs.end(),0xffff)!=glyphs.end()){
                used=Face::title;
                SelectObject(c.dc,c.art.font(c.px(size),400,used));
                fit();
            }
            size_t to=std::min(end,from+n);
            if(to<end){
                if(to>from+1&&IS_HIGH_SURROGATE(text[to-1]))--to;
                if(to==from+1&&IS_HIGH_SURROGATE(text[from])&&IS_LOW_SURROGATE(text[to]))++to;
                if(to<end&&iswalnum(text[to])&&text[to]<128){
                    size_t space=text.rfind(L' ',to-1);
                    if(space!=Str::npos&&space>from&&space-from>size_t(n/2))to=space+1;
                }
                while(to<end&&to>from+1&&(wcschr(L"。，、；：？！》）】”’…,.!?;:)",text[to])||
                                          wcschr(L"《（【“‘(",text[to-1]))){
                    --to;
                    if(to>from+1&&IS_LOW_SURROGATE(text[to]))--to;
                }
            }
            auto s=text.substr(from,to-from);
            lines.push_back({s,used,size,measure(s),from});
            from=to;
        }
        from=end+1;
    }
    RestoreDC(c.dc,state);
    return lines;
}
struct Layout {
    std::vector<Line> body,credit;
    bool shortForm=false;
    int step=33;
    Layout(Canvas& c,const Passage& p,bool popup){
        int span=popup?334:393;
        if(p.text.size()<=24){
            int size=popup?30:34;
            body=typeset(c,p.text,Face::display,size,span);
            shortForm=body.size()<=2;
            if(shortForm)step=popup?46:51;
        }
        if(shortForm&&body.size()==2&&p.text.find(L'\n')==Str::npos&&body[1].text.size()<4){
            const auto pos=p.text.find_first_of(L"，。；？！、",p.text.size()/3);
            if(pos!=Str::npos&&pos+1<p.text.size()){
                auto balanced=typeset(c,p.text.substr(0,pos+1)+L"\n"+p.text.substr(pos+1),Face::display,popup?30:34,span);
                if(balanced.size()==2){
                    balanced[1].start=pos+1; // 排版用的换行符不计入原文
                    body=std::move(balanced);
                }
            }
            if(body[1].text.size()<4){shortForm=false;step=33;}
        }
        if(!shortForm)body=typeset(c,p.text,Face::book,18,span);
        credit=typeset(c,p.credit(),Face::credit,popup?16:17,span-35);
    }
    int creditHeight()const{return 26*int(credit.size());}
    int visible(int height)const{return std::max(1,(height-10-creditHeight())/step);}
    int rowAt(size_t offset)const{
        int row=0;
        while(row+1<int(body.size())&&body[row+1].start<=offset)++row;
        return row;
    }
};
inline void scrollMarks(Canvas& c,View& v,Box b,int rows){
    if(!v.limit)return;
    int x=b.x+b.w+11,span=b.h-44;
    int len=std::clamp(span*rows/(rows+v.limit),10,span);
    c.rounded({x,b.y+22+(span-len)*v.scroll/v.limit,3,len},2,0xb6c6ba);
    for(int d:{-1,1}){
        if(d<0?!v.scroll:v.scroll==v.limit)continue;
        int cy=d<0?b.y+9:b.y+b.h-9;
        auto a=d<0?Act::ScrollUp:Act::ScrollDown;
        v.add({x-10,cy-12,24,24},a);
        auto color=v.hot(a)?green:muted;
        c.line(x-3,cy-d*2,x+1,cy+d*2,color);c.line(x+1,cy+d*2,x+5,cy-d*2,color);
    }
}
inline void guideText(Canvas& c,View& v,const Passage& p,const Guide& g){
    constexpr Box area{393,176,394,182};
    constexpr int step=25,rows=7;
    c.text({392,115,82,26},L"小憩深读",15,green,700);
    const auto credit=p.credit();
    c.text({475,115,313,26},credit,c.textWidth(credit,13,400)>313?12:13,signature,400,right);
    auto excerpt=p.text;
    std::replace(excerpt.begin(),excerpt.end(),L'\n',L' ');
    c.fill({393,144,2,15},0xc6a785);
    c.text({404,138,383,27},excerpt,14,muted,400,left,Face::book);
    c.fill({393,169,394,1},0xe8dcc9);
    const wchar_t* labels[]={L"背景",L"细读"};
    const wchar_t* parts[]={g.context,g.analysis};
    std::vector<Line> blocks[2];
    int total=0;
    for(int i=0;i<2;++i){
        blocks[i]=typeset(c,parts[i],Face::book,16,area.w-48);
        total+=int(blocks[i].size());
    }
    v.limit=std::max(0,total-rows);
    v.scroll=std::clamp(v.scroll,0,v.limit);
    int row=-v.scroll;
    for(int i=0;i<2;++i){
        bool first=true;
        for(auto& line:blocks[i]){
            if(row>=0&&row<rows){
                int y=area.y+row*step+(i&&v.scroll<int(blocks[0].size())?8:0);
                if(first)c.text({area.x,y,42,step},labels[i],13,i==1?green:signature,700);
                c.text({area.x+48,y,area.w-48,step},line.text,line.size,print,400,left,line.face);
            }
            first=false;
            ++row;
        }
    }
    scrollMarks(c,v,area,rows);
}
inline void pageText(Canvas& c,View& v,const Layout& l,Box b){
    const bool centered=l.shortForm;
    int rows=l.visible(b.h);
    v.limit=std::max(0,int(l.body.size())-rows);
    v.scroll=std::clamp(v.scroll,0,v.limit);
    const int count=std::min(rows,int(l.body.size()));
    int y=b.y+(b.h-count*l.step-10-l.creditHeight())/2;
    for(int i=0;i<count;++i){
        const auto& line=l.body[i+v.scroll];
        c.text({b.x,y,b.w,l.step},line.text,line.size,print,400,centered?center:left,line.face);
        y+=l.step;
    }
    y+=10;
    for(size_t i=0;i<l.credit.size();++i){
        auto& line=l.credit[i];
        int x=b.x+(centered?std::max(0,(b.w-34-line.width)/2):0);
        if(!i)c.fill({x,y+13,23,1},0xbd9e7b);
        c.text({x+33,y,b.w-(x+33-b.x),26},line.text,line.size,signature,400,left,line.face);
        y+=26;
    }
    scrollMarks(c,v,b,rows);
}
inline void sea(Canvas& c,Box b){
    c.bitmap(c.art.images[BOOK_SEA].get(BOOK_SEA),b,{0,0,470,87},false,218);
}
inline void tool(Canvas& c,View& v,Box b,Act a,const Str& name,const Str& icon,bool highlighted=false,int id=0){
    const bool over=v.hot(a,id);
    v.add(b,a,id);
    if(over&&v.pressed==Action{a,id}&&v.app.motion())++b.y;
    bool primary=v.kind==Kind::Main&&a==Act::NextQuote;
    if(primary)c.rounded(b,b.h/2,over?0x155e4f:green);
    else if(over||a==Act::NextQuote)c.rounded(b,b.h/2,over?mistHover:0xe8efe5);
    const Color fg=primary?white:over||highlighted||a==Act::NextQuote?green:b.y>460&&v.kind==Kind::Main?muted:ink;
    const int size=v.kind==Kind::Main&&b.y>460?13:14;
    int offset=(b.w-24-int(name.size())*size)/2;
    c.text({b.x+offset,b.y,19,b.h},icon,size+2,fg,400,center,Face::symbol);
    c.text({b.x+offset+25,b.y,b.w-offset-23,b.h},name,size,fg);
}
inline void controls(Canvas& c,View& v,int y,int id){
    const bool big=v.kind==Kind::Main;
    const bool favorite=v.app.library.starred(id);
    const bool popupGuide=!big&&!v.app.comparingQuote()&&guideFor(id);
    int h=big?40:34;
    tool(c,v,{big?359:15,y,popupGuide?85:94,h},Act::Star,favorite?L"已收藏":L"收藏",favorite?L"\ueb52":L"\ueb51",favorite);
    if(big&&v.app.deepReading)tool(c,v,{453,y,94,h},Act::CopyQuote,L"复制原文",L"\ue8c8");
    else if(popupGuide){
        tool(c,v,{103,y,74,h},Act::CopyQuote,L"复制",L"\ue8c8");
        tool(c,v,{182,y,74,h},Act::DeepRead,L"深读",L"\ue82d");
    }
    else tool(c,v,{big?459:149,y,78,h},Act::CopyQuote,L"复制",L"\ue8c8");
    tool(c,v,{big?704:266,y,big?104:98,h},Act::NextQuote,L"换一句",L"\ue72c");
}
} // namespace restly::reading

namespace restly {
static void drawReadingPaper(Canvas& c,Buffer& cache){
    const auto box=c.rect({361,82,461,310});
    int w=box.right-box.left,h=box.bottom-box.top;
    if(cache.dc&&cache.w==w&&cache.h==h){
        BitBlt(c.dc,box.left,box.top,w,h,cache.dc,0,0,SRCCOPY);
        return;
    }
    const Box sheet{369,90,442,290};
    // 光线从窗边来。暖色投影留在纸外，背景动效只刷新左侧窗景。
    for(int i=6;i>0;--i)
        c.rounded({sheet.x+2-i,sheet.y+4-i,sheet.w+2*i,sheet.h+2*i},7+i,0x80552c,0,8-i);
    c.rounded(sheet,7,reading::leaf,0xeee0cc);
    c.fill({380,91,420,1},0xfffdf8);
    // 纤维只留在纸边。固定位置，翻页和重绘时不闪动。
    std::minstd_rand fibers(37);
    for(int i=0;i<240;i++){
        int depth=2+int(fibers()%6),len=1+int(fibers()%3);
        Color shade=i%3?0xfbf4e9:0xfffdf7;
        c.fill({380+int(fibers()%415),i%2?90+depth:379-depth,len,1},shade);
        c.fill({i%2?369+depth:810-depth,101+int(fibers()%265),1,len},shade);
    }
    if(cache.ensure(c.dc,w,h))BitBlt(cache.dc,0,0,w,h,c.dc,box.left,box.top,SRCCOPY);
}
void App::paintReading(Canvas& c){
    const auto& p=*library.find(shelf.active(library));
    drawReadingPaper(c,readingPaper);
    // 让纸胶带的斜边沿用样张形状，露出下方纸张的细描边。
    POINT tape[]={{c.px(546),c.px(87)},{c.px(625),c.px(76)},{c.px(628),c.px(96)},{c.px(550),c.px(107)}};
    auto cut=CreatePolygonRgn(tape,4,WINDING);
    if(cut){
        int state=SaveDC(c.dc);ExtSelectClipRgn(c.dc,cut,RGN_AND);
        c.bitmap(art.images[BOOK_TAPE].get(BOOK_TAPE),{527,71,126,39},{0,0,126,39},false,228);
        RestoreDC(c.dc,state);DeleteObject(cut);
    }
    auto guide=reading::guideFor(p.id);
    if(deepReading&&guide)reading::guideText(c,main,p,*guide);
    else{
        reading::Layout layout(c,p,false);
        const bool spacious=layout.creditHeight()+layout.step*int(layout.body.size())+10<=186;
        if(spacious)reading::sea(c,{371,296,438,81});
        reading::pageText(c,main,layout,{394,110,393,spacious?186:256});
    }
    if(!bookNotice.empty()&&bookNoticeTarget==Kind::Main)c.text({448,48,285,25},bookNotice,13,green,400,center);
    reading::controls(c,main,400,p.id);
    c.fill({370,460,438,1},0xe7ddcf);
    if(shelf.returnScroll>=0)reading::tool(c,main,{361,478,113,38},Act::Shelf,L"回摘录簿",L"\ue72b");
    else reading::tool(c,main,{361,478,113,38},Act::Shelf,L"摘录簿",L"\ue8fd");
    if(guide)reading::tool(c,main,{547,400,122,40},Act::DeepRead,
                           deepReading?L"返回原文":L"展开深读",deepReading?L"\ue72b":L"\ue82d",deepReading);
    if(p.id>=reading::firstPersonal)reading::tool(c,main,{613,478,84,38},Act::QuoteAdd,L"编辑",L"\ue70f",false,p.id);
    reading::tool(c,main,{706,478,110,38},Act::QuoteAdd,L"添加摘录",L"\ue710");
    if(!readingWritable)c.text({479,480,127,34},L"文件异常 · 只读",12,warning,400,center);
}
static void shelfLine(Canvas& c,Box b,const Str& source,int size,Color color,const reading::Shelf& shelf){
    // 按当前 DPI 的实际字宽估算一行容纳量，正文和署名共用相同的命中规则。
    int capacity=std::max(2,b.w/size);
    if(!shelf.words.empty()&&int(source.size())>capacity){
        auto old=SelectObject(c.dc,c.art.font(c.px(size),400));
        SIZE extent{};
        int fit=0;
        GetTextExtentExPointW(c.dc,source.data(),int(source.size()),c.px(b.w),&fit,nullptr,&extent);
        SelectObject(c.dc,old);
        if(fit>1)capacity=fit;
    }
    auto text=shelf.snippet(source,capacity);
    if(shelf.words.empty()){c.text(b,text,size,color);return;}
    // 完整绘制同一行并在命中处裁剪着色，保留原排版的字距和省略号。
    c.text(b,text,size,color);
    const int available=c.px(b.w)-(c.textWidth(text,size,400)>b.w?c.px(size):0);
    auto old=SelectObject(c.dc,c.art.font(c.px(size),400));
    std::vector<int> edges(text.size()+1);
    SIZE extent{};
    GetTextExtentExPointW(c.dc,text.data(),int(text.size()),INT_MAX,nullptr,edges.data()+1,&extent);
    SelectObject(c.dc,old);
    for(const auto& word:shelf.words){
        for(int pos=0;(pos=reading::Shelf::match(text,word,pos))>=0;pos+=int(word.size())){
            if(edges[pos]>=available)break;
            const int x=c.px(b.x);
            int saved=SaveDC(c.dc);
            IntersectClipRect(c.dc,x+edges[pos],c.px(b.y+3),x+std::min(available,edges[pos+word.size()]),c.px(b.y+b.h-3));
            c.fill(b,0xd9eee1);
            c.text(b,text,size,green);
            RestoreDC(c.dc,saved);
        }
    }
}
void App::paintShelf(Canvas& c){
    auto& v=main;
    c.text({371,75,102,36},L"摘录簿",22,ink,400,left,Face::title,false,2);
    c.rounded({480,74,328,37},12,surface);
    for(int i=0;i<reading::Shelf::TabCount;++i){
        Box b{484+i*80,77,80,31};
        const bool active=shelf.tab==i,over=v.hot(Act::Shelf,i);
        v.add(b,Act::Shelf,i);c.segment(b,active,over);
        c.text(b,reading::Shelf::tabs[i],13,active?green:over?ink:muted,active?700:400,center);
    }
    const bool personalShelf=shelf.tab==reading::Shelf::Own;
    const bool filtering=!shelf.words.empty();
    constexpr int rows=reading::Shelf::pageSize;
    int n=int(shelf.results.size());
    v.limit=std::max(0,n-rows);v.scroll=std::clamp(v.scroll,0,v.limit);
    if(!n){
        reading::sea(c,{395,204,380,70});
        c.text({371,286,435,35},filtering?(shelf.tab==reading::Shelf::All?
               L"没有找到匹配的摘录，试试其他关键词。":L"当前分组没有匹配的摘录，可切换到「全部」搜索。"):
               personalShelf?L"把读到的好段落，摘在这里。":shelf.tab==reading::Shelf::Recent?
               L"本次打开小憩后读过的摘录会出现在这里。":L"点击摘录下方的爱心，就能收藏。",15,muted,400,center);
    }
    for(int i=0;i<rows&&i+v.scroll<n;++i){
        int k=i+v.scroll,y=161+i*63;
        int id=shelf.results[k];
        const auto& p=*library.find(id);
        Box row{367,y,personalShelf?324:362,61};
        if(i)c.fill({371,y,436,1},rule);
        if(v.hot(Act::QuoteSelect,id))c.rounded(row,10,surface);
        v.add(row,Act::QuoteSelect,id);
        shelfLine(c,{376,y+4,row.w-16,28},p.text,15,ink,shelf);
        shelfLine(c,{376,y+31,row.w-16,24},p.credit(),12,muted,shelf);
        if(personalShelf){
            v.button(c,{694,y+16,55,34},Act::QuoteAdd,L"编辑",id);
            v.button(c,{752,y+16,55,34},Act::QuoteDelete,L"删除",id);
        }else{
            Box b{730,y+14,77,34};
            bool starred=library.starred(id),over=v.hot(Act::Star,id);
            v.add(b,Act::Star,id);
            if(over)c.rounded(b,controlRadius,foam);
            if(over&&starred)c.text(b,L"取消收藏",13,green,400,center);
            else{
                const Color shade=starred||over?green:muted;
                c.text({starred?737:750,b.y,18,b.h},starred?L"\ueb52":L"\ueb51",14,shade,400,center,Face::symbol);
                c.text({755,b.y,43,b.h},starred?L"已收藏":L"收藏",13,shade,400,right);
            }
        }
    }
    if(v.limit){
        const ShelfTrack bar(v.limit,v.scroll);
        v.add({807,161,17,314},Act::ShelfBar);
        c.rounded({814,bar.y,3,bar.length},1,0xe4ebe6);
        c.rounded({813,bar.top,5,bar.thumb},2,v.hot(Act::ShelfBar)||v.pressed.type==Act::ShelfBar?green:0x94b4aa);
    }
    c.fill({371,477,435,1},rule);
    Str range=n>rows?num(v.scroll+1)+L"–"+num(v.scroll+rows)+L" / "+num(n):num(n)+L" 则";
    Str prefix=filtering?L"找到 ":shelf.tab==reading::Shelf::Recent?L"本次打开 · ":n>rows?L"":L"共 ";
    c.text({373,482,166,43},prefix+range,13,muted);
    if(v.scroll>0)v.button(c,{540,487,65,34},Act::ScrollUp,L"上一页");
    if(v.scroll<v.limit)v.button(c,{612,487,65,34},Act::ScrollDown,L"下一页");
    v.button(c,{708,486,99,36},Act::QuoteAdd,L"＋ 添加",0,Button::Secondary);
}
void App::paintReadingPrefs(Canvas& c){
    auto& l=library;
    const auto scheduleInk=l.enabled?ink:subtle;
    const auto label=[&](int y,const Str& title,const Str& sub,bool enabled=true){
        c.text({371,y,347,24},title,14,enabled?ink:subtle,700);
        c.text({371,y+24,388,23},sub,12,enabled?muted:subtle);
    };
    label(125,L"自动展示拾句",l.enabled?L"主窗可见时不弹出，也会避开健康提醒前后 3 分钟":
        L"已关闭，开机首句和定时展示均已暂停");
    main.toggle(c,768,136,Act::AutoQuote,0,l.enabled);
    label(179,L"开机后展示一句",L"随系统启动时生效，每天最多一次，计入上限",l.enabled);
    main.toggle(c,768,190,Act::LoginQuote,0,l.login,!l.enabled);
    auto choice=[&](Box b,Act action,int id,const Str& name,bool on){
        if(!l.enabled&&action!=Act::QuoteDuration){
            c.rounded(b,9,on?0xe2e6e2:surface);
            c.text(b,name,13,on?muted:subtle,400,center);
            return;
        }
        main.add(b,action,id);
        c.rounded(b,9,on?green:main.hot(action,id)?mistHover:foam);
        c.text(b,name,13,on?white:ink,400,center);
    };
    c.fill({371,232,437,1},rule);
    c.text({371,240,130,34},L"弹出时间",14,scheduleInk,700);
    c.rounded({604,239,204,36},13,surface);
    for(int i=0;i<2;++i){
        Box b{607+99*i,242,99,30};
        bool on=l.fixed==bool(i);
        if(l.enabled){
            c.segment(b,on,main.hot(Act::QuoteMode,i));
            main.add(b,Act::QuoteMode,i);
        }else if(on)c.rounded(b,controlRadius,0xe2e6e2);
        c.text(b,i?L"固定时刻":L"自动安排",13,l.enabled?(on?green:ink):(on?muted:subtle),on?700:400,center);
    }
    if(l.fixed){
        int left=371;
        for(int at:l.daily){
            choice({left,283,81,31},Act::QuoteTime,at,hm(at),false);
            left+=89;
        }
        if(l.daily.size()<reading::maxDailyTimes)
            choice({left,283,81,31},Act::QuoteTime,-1,L"＋ 添加",false);
        if(l.daily.empty()&&l.enabled)c.text({463,283,345,31},L"还没有时刻，添加后每天按时展示。",12,muted);
    }else c.text({371,281,437,32},L"根据每日上限自动安排，尽量避开健康提醒。",12,l.enabled?muted:subtle);
    c.text({371,323,154,35},L"每日自动展示上限",14,scheduleInk,700);
    int x=538;
    for(int cap:reading::caps){
        choice({x,324,61,34},Act::QuoteLimit,cap,num(cap)+L" 次",cap==l.cap);x+=69;
    }
    int used=l.date==localFromUtc(wall)/day?l.count:0;
    const bool capped=l.fixed&&int(l.daily.size())+int(l.login)>l.cap;
    const Str summary=l.enabled?L"今天已展示 "+num(used)+(capped?L" 次，达到上限后会跳过余下时刻。":
        l.fixed?L" 次，点击时刻可修改或删除。":L" 次，手动查看和换一句不计入。"):
        L"已保留时间和上限，开启自动展示后生效。";
    c.text({371,360,438,24},summary,12,muted);
    c.fill({371,390,437,1},rule);
    c.text({371,395,115,26},L"弹窗停留时间",14,ink,700);
    c.text({489,395,319,26},L"自适应 30–120 秒，悬停暂停，换句重计",12,muted,400,right);
    x=371;
    for(int seconds:reading::times){
        int width=seconds==-1?77:seconds?62:82;
        choice({x,426,width,34},Act::QuoteDuration,seconds,seconds<0?L"自适应":seconds?num(seconds)+L" 秒":L"手动关闭",seconds==l.seconds);
        x+=width+6;
    }
    main.button(c,{371,480,113,36},Act::QuotePreview,card.previewingQuote()?L"收起预览":L"预览拾句",0,Button::Primary);
    if(l.enabled&&l.fixed){
        c.text({498,476,312,22},L"键鼠停下 3 秒后弹出，到点后最多等 30 秒。",12,muted);
        c.text({498,498,312,22},L"暂停、离座、全屏或免打扰时跳过，不补发。",12,muted);
    }else c.text({495,480,315,36},L"点击正文可回到主窗，不限时阅读。",13,muted);
}
int App::quoteHeight(int id,double scale){
    HDC dc=GetDC(nullptr);Canvas c{dc,art,scale};
    reading::Layout layout(c,*library.find(id),true);
    ReleaseDC(nullptr,dc);
    int lines=std::min<int>(layout.body.size(),8);
    return std::clamp(204+layout.creditHeight()+layout.step*lines,298,525);
}
// 对读时让原文靠近纸卡。窄屏借用左侧插画的空间，让出右侧文字和控件。
inline void fitQuotePair(RECT area,RECT& frame,RECT& original,int sceneWidth,int gap){
    const LONG width=frame.right-frame.left,span=original.right-original.left;
    // 主窗可能刚拖过两屏交界。横向位置先落在目标工作区内，再选择左右排列。
    OffsetRect(&frame,std::clamp(frame.left,area.left,std::max(area.left,area.right-width))-frame.left,0);
    if(width+span+2*gap<=area.right-area.left){
        const LONG left=std::min(frame.left,area.right-gap*2-span-width);
        OffsetRect(&frame,left-frame.left,0);
        OffsetRect(&original,frame.right+gap-original.left,0);
    }else{
        const LONG available=area.right-area.left-(width-sceneWidth)-2*gap;
        original.left=area.left+gap;
        original.right=original.left+std::min(span,std::max(1L,available));
        OffsetRect(&frame,std::max(0L,original.right+gap-sceneWidth-frame.left),0);
    }
}
void App::arrangeQuotePair(){
    RECT frame{};
    if(!toast.hwnd||!GetWindowRect(main.hwnd,&frame))return;
    const LONG oldLeft=frame.left;
    RECT original{card.pos.x,card.pos.y,card.pos.x+toast.px(toast.w),card.pos.y+toast.px(toast.h)};
    fitQuotePair(card.area,frame,original,main.px(337),main.px(12));
    if(frame.left!=oldLeft)
        SetWindowPos(main.hwnd,nullptr,frame.left,frame.top,0,0,SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOZORDER);
    if(original.right-original.left<toast.px(toast.w))
        toast.scale=double(original.right-original.left)/toast.w;
    const LONG height=toast.px(toast.h);
    const LONG top=frame.top+std::min<LONG>(main.px(90),(frame.bottom-frame.top-height)/2);
    card.pos={original.left,std::clamp(top,card.area.top,card.area.bottom-height)};
}
void App::paintQuoteCard(Canvas& c){
    int h=toast.h;
    const auto& p=*library.find(card.quote);
    const bool paired=comparingQuote();
    c.fill({0,0,toast.w,h},reading::leaf);
    // 上滚箭头从 y=36 开始，关闭按钮的命中范围止于它的上沿。
    constexpr Box close{345,4,38,32};
    if(toast.hot(Act::Close))c.rounded({346,5,34,30},10,0xf7ece2);
    c.closeIcon(363,20,0x71695c);toast.add(close,Act::Close);
    if(card.healthWaiting)c.text({26,9,309,28},L"提醒已到，稍后可从「最近一句」接着读",12,muted);
    else if(!bookNotice.empty()&&bookNoticeTarget==Kind::Toast)c.text({26,9,309,28},bookNotice,12,muted);
    else if(paired)c.text({26,9,309,28},L"原文对照",12,green);
    else if(card.preview)c.text({26,9,309,28},L"拾句预览",12,muted);
    else if(toast.hot(Act::Read))c.text({26,9,309,28},L"点击正文，不限时阅读",12,muted);
    // 对照时正文和插画只供阅读，滚动箭头与底栏仍独立响应。
    if(!paired)toast.add({15,42,345,h-115},Act::Read,p.id);
    reading::Layout layout(c,p,true);
    reading::pageText(c,toast,layout,{29,39,334,h-189});
    card.quoteStart=layout.body.empty()?0:layout.body[toast.scroll].start;
    reading::sea(c,{21,h-147,350,65});
    c.fill({28,h-76,336,1},0xe7ddcf);
    reading::controls(c,toast,h-64,p.id);
    if(card.total&&!paired){
        c.fill({16,h-10,360,3},0xe3e9dc);
        c.fill({16,h-10,int(360*std::clamp<Ms>(card.left,0,card.total)/card.total),3},0x438776);
    }
}
} // namespace restly
