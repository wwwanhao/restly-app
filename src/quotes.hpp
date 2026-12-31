#pragma once
#include "config.hpp"
#include "anthology.hpp"
#include "reading_notes.hpp"
#include <random>
#include <set>
#include <sstream>

namespace restly::reading {
constexpr int firstPersonal=10000;
constexpr int openingId=37;
// 版本号沿用摘录文件首行的原字段。每一代只在末尾追加永久编号。
constexpr int catalogSizes[]={0,36,420,856};
constexpr int catalogVersion=int(std::size(catalogSizes))-1;
// 旧库中的诗词、对联、文言与译诗。个人摘录不按内容或署名分类。
constexpr int verseAndClassics[]={1,2,7,13,14,15,17,19,21,22,24,26,28,30,32,34,36};
constexpr int caps[]={1,2,3,5},times[]={-1,30,60,90,120,0};
constexpr size_t maxDailyTimes=5;
constexpr int maxText=800,maxAuthor=40,maxBook=64;
inline constexpr wchar_t filename[]=L"Restly-Quotes.ini";
template<size_t N> bool accepts(const int (&values)[N],int v){
    return std::find(values,values+N,v)!=values+N;
}
inline Ms interval(int cap){return (cap<=1?240:cap==2?180:cap==3?150:90)*minute;}
inline Ms lifetime(int seconds,const std::wstring& text){
    // 留出注意到卡片的时间。0 为手动关闭，-1 按篇幅计算。
    if(seconds>=0)return seconds*second;
    return std::clamp<Ms>(20+(text.size()+2)/3,30,120)*second;
}
enum class Opportunity { Skip,RecentInput,Ready };
inline Opportunity opportunity(Ms inactive,Ms sinceHealth,Ms untilHealth){
    if(inactive>=10*minute||sinceHealth<3*minute||untilHealth<=3*minute)return Opportunity::Skip;
    return inactive<3*second?Opportunity::RecentInput:Opportunity::Ready;
}
inline void eraseId(Ids& v,int id){v.erase(std::remove(v.begin(),v.end(),id),v.end());}
struct Library {
    bool enabled=true,login=true;
    bool fixed=false;
    Ids daily;
    int cap=3,seconds=-1,current=openingId,serial=firstPersonal;
    Ms date=0,lastAuto=0;
    int count=0;
    Ids stars,bag;
    std::vector<Passage> own;
    const Passage* find(int id)const{
        if(id<firstPersonal){
            const auto& list=anthology();
            return id>0&&size_t(id)<=list.size()&&list[id-1].id==id?&list[id-1]:nullptr;
        }
        for(const auto& p:own)if(p.id==id)return &p;
        return nullptr;
    }
    const Passage& active()const{return *find(current);}
    bool starred(int id)const{return std::find(stars.begin(),stars.end(),id)!=stars.end();}
    void star(int id){
        if(starred(id))eraseId(stars,id);
        else if(find(id))stars.insert(stars.begin(),id);
    }
    void select(int id){if(find(id)){current=id;eraseId(bag,id);}}
    bool pairsWell(int id)const{
        if(id>=firstPersonal||current>=firstPersonal)return true;
        if(accepts(verseAndClassics,current)&&accepts(verseAndClassics,id))return false;
        return active().author!=find(id)->author;
    }
    void deal(int previousSize=0){
        // 旧轮未结束时仅补入新增条目，不能把已经读过的旧句重新放回。
        auto pending=bag;
        for(const auto& p:anthology())
            if(p.id!=current&&(pending.empty()||p.id>previousSize))bag.push_back(p.id);
        if(pending.empty())for(const auto& p:own)if(p.id!=current)bag.push_back(p.id);
        std::minstd_rand rng(unsigned(GetTickCount64()^utcTime()^GetCurrentProcessId()));
        std::shuffle(bag.begin(),bag.end(),rng);
        if(!previousSize)return;
        auto first=std::find_if(bag.rbegin(),bag.rend(),[&](int id){
            return id>previousSize&&id<firstPersonal&&pairsWell(id);
        });
        if(first!=bag.rend())std::iter_swap(first,bag.rbegin());
        // 保留旧队列的相对次序，随机的只是它们与新增条目交错的位置。
        if(!pending.empty()){
            auto old=pending.begin();
            for(int& id:bag)if(id<=previousSize||id>=firstPersonal)id=*old++;
        }
    }
    void advance(bool automatic=false){
        // 手动翻读仍可取到只宜连同背景阅读的篇目。自动抽取不改变旧存档格式。
        if(automatic&&std::none_of(bag.begin(),bag.end(),autoEligible))bag.clear();
        if(bag.empty())deal();
        auto next=std::find_if(bag.rbegin(),bag.rend(),[&](int id){
            return (!automatic||autoEligible(id))&&pairsWell(id);
        });
        if(automatic&&next==bag.rend())next=std::find_if(bag.rbegin(),bag.rend(),autoEligible);
        if(next!=bag.rend())std::iter_swap(next,bag.rbegin());
        current=bag.back();bag.pop_back();
    }
    bool put(Passage p){
        if(trim(p.text).empty()||p.text.size()>maxText||p.author.size()>maxAuthor||p.book.size()>maxBook)return false;
        if(!p.id){
            if(own.size()>=1024||serial>=1000000000)return false;
            p.id=serial++;own.insert(own.begin(),p);star(p.id);
        }else{
            auto it=std::find_if(own.begin(),own.end(),[&](auto& x){return x.id==p.id;});
            if(it==own.end())return false;
            *it=p;
        }
        select(p.id);return true;
    }
    void remove(int id){
        if(id<firstPersonal)return;
        eraseId(stars,id);eraseId(bag,id);
        own.erase(std::remove_if(own.begin(),own.end(),[&](auto& p){return p.id==id;}),own.end());
        if(id==current)select(openingId);
    }
    bool mayShow(Ms now,Ms today)const{
        if(!enabled||today<date||(today==date&&count>=cap))return false;
        if(!lastAuto)return true;
        // 固定时刻不受自动安排的最小间隔限制。同一分钟内最多展示一次。
        return fixed?now/minute>lastAuto/minute:now-lastAuto>=interval(cap);
    }
    void shown(Ms now,Ms today){
        if(date!=today){date=today;count=0;}
        ++count;lastAuto=now;
    }
};
// 查询和最近阅读只保留在本次会话。打开搜索结果不从轮播袋取走条目。
struct Shelf {
    enum Tab { All,Recent,Stars,Own,TabCount };
    static constexpr int pageSize=5;
    static constexpr const wchar_t* tabs[]={L"全部",L"最近读过",L"我的收藏",L"我添加的"};
    Tab tab=All;
    int viewed=0,returnScroll=-1;
    std::wstring query;
    std::vector<std::wstring> words;
    Ids recent,results;
    void remember(int id){
        eraseId(recent,id);
        recent.insert(recent.begin(),id);
        if(recent.size()>20)recent.pop_back();
    }
    int active(const Library& l)const{return viewed&&l.find(viewed)?viewed:l.current;}
    void forget(int id){
        if(viewed==id)viewed=0;
        eraseId(recent,id);
    }
    static int match(const std::wstring& s,const std::wstring& word,int from=0){
        if(from>=int(s.size())||word.empty())return -1;
        int pos=FindStringOrdinal(FIND_FROMSTART,s.data()+from,int(s.size())-from,word.data(),int(word.size()),TRUE);
        return pos<0?-1:from+pos;
    }
    // 尾部命中时尽量向前补足一行。长关键词优先展示命中本身。
    std::wstring snippet(const std::wstring& source,int capacity)const{
        int first=-1,length=0;
        for(const auto& word:words){
            int pos=match(source,word);
            if(pos>=0&&(first<0||pos<first)){first=pos;length=int(word.size());}
        }
        int start=0;
        if(first>=0&&first+length>capacity-1&&int(source.size())>capacity){
            int before=std::clamp(capacity-length-2,0,6);
            start=std::clamp(first-before,0,int(source.size())-capacity+1);
            if(start&&IS_LOW_SURROGATE(source[start]))--start;
        }
        auto text=(start?L"…":L"")+source.substr(start);
        std::replace(text.begin(),text.end(),L'\n',L' ');
        return text;
    }
    void filter(const Library& l){
        std::wistringstream input(query);
        words.clear();
        for(std::wstring word;input>>word;)words.push_back(word);
        results.clear();
        auto add=[&](const Passage& p){
            for(const auto& word:words){
                if(match(p.text,word)<0&&match(p.author,word)<0&&match(p.book,word)<0)return;
            }
            results.push_back(p.id);
        };
        if(tab==Recent||tab==Stars){
            for(int id:tab==Recent?recent:l.stars)if(auto p=l.find(id))add(*p);
        }else{
            for(auto& p:l.own)add(p);
            if(tab==All)for(auto& p:anthology())add(p);
        }
    }
};
struct ScheduleWindow {
    Ms due=0;
    bool boot=false;
    void nextFixed(const Library& lib,Ms now){
        const Ms slot=lib.daily.empty()?0:nextDaily(lib.daily,now);
        // 开机首句与用户安排的时刻相遇时，只保留更早的一次。
        if(boot&&(!slot||now+minute<slot)){due=now+minute;return;}
        boot=false;due=slot;
    }
    void start(const Library& lib,Ms now,Ms today,bool tray){
        boot=tray&&lib.login&&lib.enabled&&lib.date!=today;
        if(lib.fixed){nextFixed(lib,now);return;}
        due=std::max(now+(boot?minute:40*minute),lib.lastAuto+interval(lib.cap));
    }
    // 仅固定时刻可等待键鼠停顿。保留原始到点时间，持续输入不能延长截止时间。
    static constexpr Ms grace=30*second;
    bool poll(const Library& lib,Ms now,Ms today,Opportunity state=Opportunity::Ready){
        if(!due||now<due)return false;
        const bool eligible=now-due<grace&&(!boot||(lib.login&&today!=lib.date))&&lib.mayShow(now,today);
        if(eligible&&lib.fixed&&!boot&&state==Opportunity::RecentInput)return false;
        boot=false;
        if(lib.fixed)nextFixed(lib,now);
        else due=now+interval(lib.cap)+7*minute; // 避开常见的整半点提醒周期
        return eligible&&state==Opportunity::Ready;
    }
};
// 使用原有版本位区分各代选本，避免每次重启都把新增条目补回未读队列。
inline std::string pack(const Library& l,int version=catalogVersion){
    std::ostringstream out;
    out<<"RestlyQuotes "<<version<<' '<<l.enabled<<' '<<l.login<<' '<<l.cap<<' '<<l.seconds<<' '
       <<l.current<<' '<<l.serial<<' '<<l.date<<' '<<l.lastAuto<<' '<<l.count<<'\n';
    if(l.fixed)out<<"M 1\n";
    for(int at:l.daily)out<<"T "<<at<<'\n';
    for(const auto& p:l.own)out<<"Q "<<p.id<<'\t'<<file::encode(p.text)<<'\t'<<file::encode(p.author)<<'\t'<<file::encode(p.book)<<'\n';
    for(int id:l.stars)out<<"F "<<id<<'\n';
    for(int id:l.bag)out<<"B "<<id<<'\n';
    return out.str();
}
inline bool unpack(const std::string& raw,Library& result){
    Library l;
    std::istringstream in(raw);
    std::string name;
    int ver;
    if(!(in>>name>>ver>>l.enabled>>l.login>>l.cap>>l.seconds>>l.current>>l.serial>>l.date>>l.lastAuto>>l.count)
       ||name!="RestlyQuotes"||ver<1||ver>catalogVersion||!accepts(caps,l.cap)||!accepts(times,l.seconds)
       ||l.date<0||l.date>10000000||l.lastAuto<0||l.lastAuto>900000000000000LL
       ||l.count<0||l.count>5||l.serial<firstPersonal||l.serial>1000000000)return false;
    auto validId=[&](int id){
        return (id<=catalogSizes[ver]||id>=firstPersonal)&&l.find(id);
    };
    std::set<int> favorites,remaining;
    char tag;
    int id;
    while(in>>tag){
        if(!(in>>id))return false;
        if(tag=='M'&&id==1)l.fixed=true;
        else if(tag=='T'){
            if(id<0||id>=1440||l.daily.size()>=maxDailyTimes||(!l.daily.empty()&&id<=l.daily.back()))return false;
            l.daily.push_back(id);
        }else if(tag=='Q'){
            if(id<firstPersonal||id>=l.serial||l.find(id)||l.own.size()>=1024||in.get()!='\t')return false;
            std::string body,author,work;
            if(!getline(in,body,'\t')||!getline(in,author,'\t')||!getline(in,work))return false;
            Passage p{id,file::decode(body),file::decode(author),file::decode(work)};
            if(trim(p.text).empty()||p.text.size()>maxText||p.author.size()>maxAuthor||p.book.size()>maxBook)return false;
            l.own.push_back(std::move(p));
        }else if(!validId(id))return false;
        else if(tag=='F'&&favorites.insert(id).second)l.stars.push_back(id);
        else if(tag=='B'&&id!=l.current&&remaining.insert(id).second)l.bag.push_back(id);
        else return false;
    }
    if(!validId(l.current)||raw.find('\0')!=std::string::npos||pack(l,ver)!=raw)return false;
    if(ver<catalogVersion)l.deal(catalogSizes[ver]);
    result=std::move(l);return true;
}
inline Load load(const std::wstring& path,Library& library){
    std::string data;
    auto status=readLocal(path,data);
    if(status!=Load::ok)return status;
    return unpack(data,library)?Load::ok:Load::invalid;
}
inline bool save(const std::wstring& path,const Library& library){
    auto bytes=pack(library);
    Library check;
    return bytes.size()<=1024*1024&&unpack(bytes,check)&&writeLocal(path,bytes);
}
} // namespace restly::reading
