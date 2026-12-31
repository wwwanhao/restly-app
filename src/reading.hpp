#pragma once
#include "reading_layout.hpp"
namespace restly {
inline bool copyPassage(HWND owner,const reading::Passage& passage){
    Str text;
    for(wchar_t ch:passage.text){
        if(ch==L'\n')text+=L'\r';
        text+=ch;
    }
    if(!passage.author.empty()||!passage.book.empty())text+=L"\r\n——"+passage.credit();
    const auto bytes=(text.size()+1)*sizeof(wchar_t);
    HGLOBAL memory=GlobalAlloc(GMEM_MOVEABLE,bytes);
    if(!memory)return false;
    void* dst=GlobalLock(memory);
    if(!dst){GlobalFree(memory);return false;}
    memcpy(dst,text.c_str(),bytes);GlobalUnlock(memory);
    bool copied=false;
    if(OpenClipboard(owner)){
        copied=EmptyClipboard()&&SetClipboardData(CF_UNICODETEXT,memory);
        CloseClipboard();
    }
    if(!copied)GlobalFree(memory);
    return copied;
}
bool App::storeLibrary(reading::Library next){
    constexpr auto retry=L"拾句未保存，请检查文件占用或目录权限";
    if(!readingWritable||!reading::save(readingPath,next)){
        Str message=readingWritable?retry:L"原拾句文件无法读取，已保留原件";
        if(panel.hwnd){dialog.error=message;panel.redraw();}
        else if(card.quote){
            bookNoticeTarget=Kind::Toast;bookNotice=message;bookNoticeUntil=GetTickCount64()+3000;
            main.redraw();toast.redraw();
        }
        else flash(message);
        return false;
    }
    if(notice==retry){notice.clear();noticeUntil=0;}
    if(bookNotice==retry){bookNotice.clear();bookNoticeUntil=0;}
    library=std::move(next);return true;
}
bool App::saveQuoteTime(int original,int replacement){
    auto next=library;
    if(original>=0)reading::eraseId(next.daily,original);
    if(replacement>=0){
        auto pos=std::lower_bound(next.daily.begin(),next.daily.end(),replacement);
        if(next.daily.size()>=reading::maxDailyTimes||(pos!=next.daily.end()&&*pos==replacement))return false;
        next.daily.insert(pos,replacement);
    }
    next.fixed=true;
    if(!storeLibrary(std::move(next)))return false;
    sample();
    readingClock.start(library,wall,localFromUtc(wall)/day,false);
    main.hits.clear();main.hover={};main.redraw();
    return true;
}
bool App::savePassage(){
    auto next=library;
    if(dialog.purpose==Act::QuoteDelete){
        if(dialog.original<reading::firstPersonal)return false;
        next.remove(dialog.original);
    }else{
        auto body=trim(panel.value(Excerpt)),author=trim(panel.value(Author)),book=trim(panel.value(Work));
        body.erase(std::remove(body.begin(),body.end(),L'\r'),body.end());
        for(auto s:{&body,&author,&book})std::replace(s->begin(),s->end(),L'\t',L' ');
        if(book.size()>1&&book.front()==L'《'&&book.back()==L'》')book=trim(book.substr(1,book.size()-2));
        if(body.empty())dialog.error=L"请填写摘录正文";
        else if(body.size()>reading::maxText)dialog.error=L"请将正文缩短至 800 字以内";
        else if(!next.put({std::max(0,dialog.original),body,author,book}))dialog.error=L"无法添加，请检查字数或个人摘录数量";
        else dialog.error.clear();
        if(!dialog.error.empty()){panel.redraw();return false;}
    }
    if(!storeLibrary(std::move(next)))return false;
    if(card.quote)hideCard(true);
    if(dialog.purpose==Act::QuoteAdd){shelf.viewed=0;shelf.returnScroll=-1;changePage({Page::Reading});}
    else{
        shelf.forget(dialog.original);
        shelf.filter(library);main.hits.clear();main.focus=main.hover={};
    }
    main.redraw();
    return true;
}
void App::resetQuoteTime(){
    card.total=reading::lifetime(library.seconds,library.find(card.quote)->text);
    card.renew(GetTickCount64());
}
void App::setDeepReading(bool active){
    const bool paired=comparingQuote();
    deepReading=active;
    // 只改位置与外观，保留弹窗、当前阅读行和剩余时间。
    if(paired!=comparingQuote())sizeCard();
}
bool App::showQuote(bool automatic){
    if(toast.hwnd){
        if(!card.quote){if(!automatic)flash(L"请先处理右下角的提醒");return false;}
        hideCard(true);
    }
    auto next=library;
    if(automatic){next.advance(true);next.shown(wall,localFromUtc(wall)/day);}
    card={};card.quote=automatic?next.current:shelf.active(next);card.preview=!automatic;
    bookNotice.clear();bookNoticeUntil=0;
    resetQuoteTime();card.born=card.last;
    toast.scroll=0;sizeCard(true);
    if(!toast.hwnd){card={};return false;}
    toast.show();
    if(!toast.visible()){hideCard(true);return false;}
    if(automatic&&!storeLibrary(std::move(next))){
        hideCard(true);return false;
    }
    if(automatic){shelf.viewed=0;shelf.returnScroll=-1;}
    shelf.remember(card.quote);
    updateAnimation();main.redraw();return true;
}
void App::quoteTick(){
    if(card.quote&&(locked||sleeping||time.stopped||
            (!card.preview&&(inFullscreen()||(!comparingQuote()&&idleFor()>=10*minute))))){
        hideCard(true);
    }
    if(!readingClock.due||wall<readingClock.due)return;
    auto state=reading::Opportunity::Skip;
    // 等待期间每次都复查免打扰。即使还在输入，遇到其他冲突也立即跳过。
    if(library.enabled&&readingWritable&&!toast.hwnd&&!editor.hwnd&&!panel.hwnd&&!menu.hwnd
       &&!main.visible()&&audioAllowed()){
        const auto upcoming=tasks.next();
        state=reading::opportunity(idleFor(),wall-lastHealth,upcoming.ids.empty()?day:upcoming.at-now());
    }
    if(readingClock.poll(library,wall,localFromUtc(wall)/day,state))showQuote(true);
}
void App::bookAction(View& v,Action a){
    const bool popup=v.kind==Kind::Toast;
    if(popup&&(!card.quote||card.leaving))return;
    if(!library.enabled&&(a.type==Act::LoginQuote||a.type==Act::QuoteMode||a.type==Act::QuoteTime||
                          a.type==Act::DropQuoteTime||a.type==Act::QuoteLimit))return;
    int id=popup?card.quote:shelf.active(library);
    auto next=library;
    switch(a.type){
        case Act::DeepRead:
            if(!reading::guideFor(id))return;
            if(!popup){
                if(v.kind!=Kind::Main||page!=Page::Reading)return;
                if(!deepReading)passageScroll=main.scroll;
                setDeepReading(!deepReading);
                main.scroll=deepReading?0:passageScroll;
                main.hover={};main.hits.clear();main.redraw();
                return;
            }
            if(comparingQuote())return;
            [[fallthrough]];
        case Act::Read:{
            if(v.kind==Kind::Menu)menu.close();
            if(editor.hwnd||panel.hwnd){openMain();return;}
            const size_t start=popup?card.quoteStart:0;
            if(popup)shelf.viewed=id;
            if(card.quote&&a.type!=Act::DeepRead)hideCard(true);
            openMain(a.type);
            // 原文和深读共用弹窗的阅读位置，后者在返回原文时再恢复。
            if(start&&main.hwnd&&main.buffer.dc){
                Canvas c{main.buffer.dc,art,main.scale};
                int row=reading::Layout(c,*library.find(id),false).rowAt(start);
                if(deepReading)passageScroll=row;
                else{main.scroll=row;main.redraw();}
            }
            return;
        }
        case Act::NextQuote:{
            // 提交新摘录后 active() 会变化，先记下此次操作是否来自对照中的任一窗口。
            const bool paired=comparingQuote();
            next.advance();
            if(next.current==id)next.advance();
            if(readingWritable){if(!storeLibrary(std::move(next)))return;}
            else library=std::move(next);
            shelf.viewed=0;shelf.returnScroll=-1;shelf.remember(library.current);
            bookNotice.clear();main.scroll=passageScroll=0;
            deepReading=paired&&reading::guideFor(library.current);
            // 个人摘录没有深读，保留主窗原文，避免重复显示或误配旧解析。
            if(paired?deepReading:popup){
                card.quote=library.current;card.quoteStart=0;toast.scroll=0;toast.hover={};toast.hits.clear();
                resetQuoteTime();sizeCard();
            }else if(card.quote)hideCard(true);
            break;
        }
        case Act::Star:{
            int target=a.id?a.id:id;
            if(!next.find(target))return;
            next.star(target);
            if(!storeLibrary(std::move(next)))return;
            if(page==Page::Shelf){
                auto& results=shelf.results;
                const auto index=std::find(results.begin(),results.end(),target)-results.begin();
                shelf.filter(library);main.hits.clear();main.hover={};
                if(main.focus.type==Act::Star&&shelf.tab==reading::Shelf::Stars){
                    main.focus=results.empty()?Action{Act::Shelf,shelf.tab}:
                        Action{Act::Star,results[std::min<size_t>(index,results.size()-1)]};
                }
            }
            if(popup)card.renew(GetTickCount64());
            break;
        }
        case Act::CopyQuote:
            bookNoticeTarget=v.kind;
            bookNotice=copyPassage(v.hwnd,*library.find(id))?
                (!popup&&deepReading?L"已复制原文和出处":L"已复制"):L"剪贴板正忙，请重试";
            bookNoticeUntil=GetTickCount64()+2000;
            if(popup)card.renew(GetTickCount64());
            main.redraw();toast.redraw();return;
        case Act::Shelf:
            if(card.quote)hideCard(true);
            if(page==Page::Reading&&shelf.returnScroll>=0){
                changePage({Page::Shelf,shelf.returnScroll});
                shelf.returnScroll=-1;return;
            }
            shelf.tab=reading::Shelf::Tab(a.id);
            if(page==Page::Shelf){
                shelf.filter(library);main.scroll=0;main.hover={};main.hits.clear();main.searchCue();
                if(main.focus)main.focus=a;
                break;
            }
            shelf.query.clear();
            changePage({Page::Shelf,0,main.focus?Action{Act::Shelf,a.id}:Action{}});break;
        case Act::ClearQuery:
            if(auto field=main.input(Search)){SetWindowTextW(field,L"");SetFocus(field);}
            return;
        case Act::QuoteSelect:
            if(!library.find(a.id))return;
            shelf.viewed=a.id;shelf.returnScroll=main.scroll;
            changePage({Page::Reading});break;
        case Act::QuoteAdd:case Act::QuoteDelete:
            if(!readingWritable){flash(L"原拾句文件无法读取，暂时不能修改");return;}
            if(card.quote)hideCard(true);
            openPanel(a.type,0,a.id);return;
        case Act::QuotePreview:
            if(card.previewingQuote()||comparingQuote()){hideCard();return;}
            if(locked||sleeping||time.stopped){flash(L"暂停期间暂不弹出拾句");return;}
            showQuote(false);return;
        case Act::QuoteTime:
            if(a.id<0&&library.daily.size()>=reading::maxDailyTimes)return;
            openPanel(Act::PickTime,QuoteTimes,a.id);return;
        case Act::DropQuoteTime:
            if(v.kind==Kind::Panel&&dialog.field==QuoteTimes&&dialog.original>=0&&saveQuoteTime(dialog.original,-1))
                closePanel();
            break;
        case Act::QuoteMode:case Act::AutoQuote:case Act::LoginQuote:case Act::QuoteLimit:case Act::QuoteDuration:{
            if(a.type==Act::QuoteMode){
                if(next.fixed==bool(a.id))return;
                if(a.id&&next.daily.empty()){openPanel(Act::PickTime,QuoteTimes);return;}
                next.fixed=a.id!=0;
            }
            if(a.type==Act::AutoQuote)next.enabled=!next.enabled;
            if(a.type==Act::LoginQuote)next.login=!next.login;
            if(a.type==Act::QuoteLimit)next.cap=a.id;
            if(a.type==Act::QuoteDuration)next.seconds=a.id;
            if(!storeLibrary(std::move(next)))return;
            if(a.type==Act::AutoQuote||a.type==Act::QuoteLimit||a.type==Act::QuoteMode){
                readingClock.start(library,wall,localFromUtc(wall)/day,false);
                if(!library.enabled&&card.quote)hideCard(true);
            }
            if(a.type==Act::QuoteDuration&&card.quote)resetQuoteTime();
            break;
        }
        default:return;
    }
    main.redraw();toast.redraw();tick();
}
} // namespace restly
