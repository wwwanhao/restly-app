#include "quotes.hpp"
#include <cstdio>
using namespace restly;
namespace q=restly::reading;
#define REQUIRE(x) do{ if(!(x)){std::fprintf(stderr,"Line %d: %s\n",__LINE__,#x);return 1;} }while(0)
int main(){
    {
        q::Library books;
        REQUIRE(books.put({0,L"Rain on the roof",L"测试作者",L"随笔集"}));
        books.bag={3,37,7};
        const auto saved=q::pack(books);
        q::Shelf s;
        s.filter(books);
        REQUIRE(s.results.size()==q::anthology().size()+1);
        s.query=L"  密尔   论自由  这一方 ";
        s.filter(books);REQUIRE(std::count(s.results.begin(),s.results.end(),37)==1);
        s.query=L"密尔 偏取其一";s.filter(books);
        auto preview=s.snippet(books.find(37)->text,21);
        REQUIRE(preview.front()==L'…'&&preview.find(L"偏取其一")!=std::wstring::npos);
        REQUIRE(preview.size()==21&&preview.back()==L'？');
        REQUIRE(q::Shelf::match(L"Rain rain",L"RAIN",1)==5);
        REQUIRE(q::Shelf::match(L"Rain rain",L"RAIN",9)==-1);
        s.query=L"rain 随笔";s.filter(books);REQUIRE(s.results==Ids{q::firstPersonal});
        s.query=L"未命中词组";s.filter(books);REQUIRE(s.results.empty());
        s.query.clear();s.tab=q::Shelf::Stars;s.filter(books);REQUIRE(s.results==books.stars);
        s.tab=q::Shelf::Own;s.filter(books);REQUIRE(s.results==Ids{q::firstPersonal});
        for(int id=1;id<=23;id++)s.remember(id);
        s.remember(18);s.viewed=37;s.tab=q::Shelf::Recent;s.filter(books);
        REQUIRE(s.results.front()==18&&s.results.size()==20&&s.results.back()==4);
        REQUIRE(s.active(books)==37&&q::pack(books)==saved);
        s.forget(37);s.forget(18);s.filter(books);
        REQUIRE(s.active(books)==books.current&&s.results.size()==19);
    }
    q::Library l,read;
    std::set<int> ids;
    std::set<std::wstring> texts;
    std::set<std::wstring> notes;
    size_t automaticCount=0;
    for(auto& p:q::anthology()){
        auto g=q::guideFor(p.id);
        REQUIRE(g&&*g->context&&*g->analysis&&*g->other&&notes.insert(g->analysis).second);
        if(q::autoEligible(p.id))++automaticCount;
        REQUIRE(!p.text.empty()&&p.text.size()<=q::maxText&&!p.book.empty()&&texts.insert(p.text).second);
        REQUIRE(p.id==int(ids.size())+1&&p.id<q::firstPersonal&&ids.insert(p.id).second&&l.find(p.id)==&p);
    }
    REQUIRE(ids.size()==q::catalogSizes[q::catalogVersion]&&l.current==q::openingId&&l.login&&l.enabled&&l.cap==3);
    REQUIRE(ids.size()==std::size(q::guides)&&automaticCount>=800);
    REQUIRE(!q::guideFor(0)&&!q::guideFor(-1)&&!q::guideFor(q::firstPersonal)&&q::autoEligible(q::firstPersonal));
    REQUIRE(l.find(723)->author==L"冬芬"&&l.find(720)->author==L"丁文江");
    REQUIRE(l.find(412)->text.find(L"社会环境")!=std::wstring::npos);
    REQUIRE(l.find(726)->text.find(L"第二，")!=std::wstring::npos);
    q::Library curated;
    curated.star(729);curated.bag={3,729};curated.advance(true);
    REQUIRE(curated.current==3&&curated.bag==Ids{729}&&curated.starred(729));
    REQUIRE(q::unpack(q::pack(curated),read)&&read.starred(729));
    read.advance();REQUIRE(read.current==729);
    curated.advance(true);REQUIRE(q::autoEligible(curated.current)&&curated.starred(729));
    std::set<int> round;
    q::Library daily;
    for(size_t i=1;i<automaticCount;++i){
        daily.advance(true);REQUIRE(q::autoEligible(daily.current)&&round.insert(daily.current).second);
    }
    daily.advance(true);REQUIRE(q::autoEligible(daily.current));
    REQUIRE(l.find(1)->author==L"王维"&&l.find(36)->book==L"论语·子路"&&!l.find(0)&&!l.find(-1));
    REQUIRE(!q::unpack("RestlyQuotes 1 1 1 3 -1 37 10000 0 0 0\n",read));
    REQUIRE(!q::unpack("RestlyQuotes 1 1 1 3 -1 1 10000 0 0 0\nB 37\n",read));
    REQUIRE(!q::unpack("RestlyQuotes 2 1 1 3 -1 420 10000 0 0 0\nF 421\n",read));
    REQUIRE(!q::unpack(q::pack(l,q::catalogVersion+1),read));
    REQUIRE(!q::accepts(q::verseAndClassics,q::openingId));
    for(int version=1;version<q::catalogVersion;++version){
        int old=q::catalogSizes[version];
        for(int current:{1,3,6,old,q::firstPersonal}){
            q::Library prior;
            REQUIRE(prior.put({0,L"自存段落",L"苏轼",L"手记"}));
            prior.select(current);prior.star(1);prior.star(36);
            prior.shown(56789,23);prior.seconds=90;prior.cap=5;
            prior.bag={7,2,19};
            if(current!=q::firstPersonal)prior.bag.push_back(q::firstPersonal);
            q::Library next;
            REQUIRE(q::unpack(q::pack(prior,version),next));
            REQUIRE(next.current==current&&next.stars==prior.stars&&next.own.front().text==L"自存段落");
            REQUIRE(next.date==23&&next.lastAuto==56789&&next.count==1&&next.cap==5&&next.seconds==90);
            Ids retained;
            for(int id:next.bag)if(id<=old||id>=q::firstPersonal)retained.push_back(id);
            REQUIRE(retained==prior.bag&&next.bag.size()==ids.size()-old+retained.size());
            REQUIRE(std::set<int>(next.bag.begin(),next.bag.end()).size()==next.bag.size());
            REQUIRE(q::unpack(q::pack(next),read)&&read.bag==next.bag);
            next.advance();
            REQUIRE(next.current>old&&next.current<q::firstPersonal&&prior.pairsWell(next.current));
            REQUIRE(q::unpack(q::pack(next),read)&&read.bag==next.bag&&read.current==next.current);
            prior.bag.clear();
            REQUIRE(q::unpack(q::pack(prior,version),next)&&next.bag.size()==ids.size());
            next.advance();REQUIRE(next.current>old&&next.current<q::firstPersonal);
        }
    }
    q::Library mix;
    mix.current=1;mix.bag={3,7};mix.advance();REQUIRE(mix.current==3&&mix.bag==Ids{7});
    mix.bag={5,11};mix.advance();REQUIRE(mix.current==5&&mix.bag==Ids{11});
    mix.current=1;mix.bag={2,7};mix.advance();REQUIRE(mix.current==7);
    REQUIRE(mix.put({0,L"自存",L"鲁迅",L"手记"}));
    mix.select(3);mix.bag={5,q::firstPersonal};mix.advance();REQUIRE(mix.current==q::firstPersonal);
    std::set<int> seen={l.current};
    for(size_t i=1;i<ids.size();++i){
        bool canAvoid=std::any_of(l.bag.begin(),l.bag.end(),[&](int id){return l.pairsWell(id);});
        auto previous=l.current;
        l.advance();REQUIRE(seen.insert(l.current).second);
        REQUIRE(!canAvoid||l.pairsWell(previous));
        REQUIRE(q::unpack(q::pack(l),read)&&l.current==read.current&&read.bag==l.bag);
    }
    int prev=l.current;l.advance();REQUIRE(l.current!=prev);
    l.star(2);l.star(1);l.star(2);REQUIRE(l.stars==Ids{1});
    REQUIRE(!l.put({0,L" \n ",L"",L""}));
    REQUIRE(l.put({0,L"段落\n第二行\\n=α😀",L"甲",L"作品"}));
    int custom=l.current;
    REQUIRE(l.starred(custom)&&l.stars.front()==custom);
    REQUIRE(q::unpack(q::pack(l),read)&&read.active().text==l.active().text);
    REQUIRE(!q::unpack(q::pack(l)+"broken",read)&&read.current==custom);
    REQUIRE(!q::unpack(q::pack(l)+"F 1\n",read));
    REQUIRE(l.put({custom,L"修改",L"",L""})&&l.active().text==L"修改");
    l.remove(custom);REQUIRE(!l.find(custom)&&!l.starred(custom)&&l.current==q::openingId);
    REQUIRE(l.put({0,L"新增",L"",L""})&&l.current>custom);
    REQUIRE(q::lifetime(-1,L"短句")==30000&&q::lifetime(0,L"")==0&&q::lifetime(60,L"")==60000);
    REQUIRE(q::lifetime(-1,std::wstring(200,L'字'))==87000&&q::lifetime(-1,std::wstring(800,L'字'))==120000);
    using q::Opportunity;
    REQUIRE(q::opportunity(2999,day,day)==Opportunity::RecentInput);
    REQUIRE(q::opportunity(3000,3*minute,3*minute+1)==Opportunity::Ready);
    REQUIRE(q::opportunity(10*minute,day,day)==Opportunity::Skip);
    REQUIRE(q::opportunity(4000,minute,day)==Opportunity::Skip);
    REQUIRE(q::opportunity(0,day,3*minute)==Opportunity::Skip);
    Ms now=utcTime(),today=localFromUtc(now)/day;
    {
        q::Library data;
        data.fixed=true;data.daily={630,645,900,1260};
        REQUIRE(q::unpack(q::pack(data),read)&&read.fixed&&read.daily==data.daily);
        data.fixed=false;
        REQUIRE(q::unpack(q::pack(data),read)&&!read.fixed&&read.daily==data.daily);
        REQUIRE(q::unpack(q::pack(l),read)&&!read.fixed&&read.daily.empty()&&read.current==l.current);
        for(auto invalid:{"T -1\n","T 1440\n","T 3\nT 3\n","T 4\nT 2\n","M 2\n","T 1\nT 2\nT 3\nT 4\nT 5\nT 6\n"})
            REQUIRE(!q::unpack(q::pack(l)+invalid,read));
        data.fixed=true;
        const Ms morning=localEnd(now,600),date=localFromUtc(morning)/day;
        const Ms first=localEnd(morning,630),secondSlot=localEnd(morning,645),third=localEnd(morning,900);
        q::ScheduleWindow s;
        s.start(data,morning,date,false);
        REQUIRE(!s.poll(data,first,date,Opportunity::RecentInput)&&s.due==first);
        REQUIRE(!s.poll(data,first+2800,date,Opportunity::RecentInput)&&s.due==first);
        REQUIRE(s.poll(data,first+3000,date,Opportunity::Ready)&&s.due==secondSlot);
        REQUIRE(!s.poll(data,first+3500,date,Opportunity::Ready));
        s.start(data,morning,date,false);
        REQUIRE(!s.poll(data,first,date,Opportunity::RecentInput));
        REQUIRE(!s.poll(data,first+29999,date,Opportunity::RecentInput)&&s.due==first);
        REQUIRE(!s.poll(data,first+30000,date,Opportunity::Ready)&&s.due==secondSlot);
        s.start(data,morning,date,false);
        REQUIRE(!s.poll(data,first,date,Opportunity::RecentInput));
        REQUIRE(!s.poll(data,first+second,date,Opportunity::Skip)&&s.due==secondSlot);
        REQUIRE(!s.poll(data,first+4*second,date,Opportunity::Ready)&&data.count==0);
        s.start(data,morning,date,true);
        REQUIRE(!s.poll(data,s.due,date,Opportunity::RecentInput)&&s.due==first);
        data.fixed=false;s.start(data,morning,date,false);
        const Ms autoDue=s.due;
        REQUIRE(!s.poll(data,autoDue,date,Opportunity::RecentInput)&&s.due>autoDue);
        data.fixed=true;data.enabled=false;s.start(data,morning,date,false);
        REQUIRE(!s.poll(data,first,date,Opportunity::RecentInput)&&s.due==secondSlot);
        data.enabled=true;
        puts("PASS fixed-only input grace, 3s quiet, hard 30s deadline, interruption and no replay");
        s.start(data,morning,date,false);
        REQUIRE(s.due==first&&!s.poll(data,first-1,date)&&s.poll(data,first,date));
        data.shown(first,date);
        REQUIRE(!s.poll(data,first+second,date)&&s.due==secondSlot);
        s.start(data,first+second,date,true);
        REQUIRE(!s.boot&&s.due==secondSlot&&s.poll(data,secondSlot,date));
        data.shown(secondSlot,date);
        REQUIRE(s.due==third&&!s.poll(data,third+minute,date)&&s.due==localEnd(third,1260));
        const Ms evening=s.due;
        REQUIRE(s.poll(data,evening,date)&&s.due==localEnd(evening,630));
        data.shown(evening,date);
        REQUIRE(!data.mayShow(evening+minute,date)&&s.poll(data,s.due,date+1));
        data.count=0;data.lastAuto=0;data.date=0;data.cap=1;
        s.start(data,morning,date,true);
        REQUIRE(s.boot&&s.poll(data,morning+minute,date)&&s.due==first);
        data.shown(morning+minute,date);
        REQUIRE(!s.poll(data,first,date));
        data.date=0;data.lastAuto=0;data.count=0;
        s.start(data,first-20*second,date,true);
        REQUIRE(!s.boot&&s.due==first&&s.poll(data,first,date)&&s.due==secondSlot);
        data.daily.clear();s.start(data,morning,date,false);
        REQUIRE(!s.due&&!s.poll(data,first,date));
        puts("PASS fixed quote times, saved modes, missed slots, rollover, login and daily cap");
    }
    for(int cap:q::caps){
        q::Library data;
        data.cap=cap;
        q::ScheduleWindow s;
        s.start(data,now,today,true);REQUIRE(s.boot&&s.due==now+minute);
        REQUIRE(!s.poll(data,now,today)&&s.poll(data,now+minute,today));
        REQUIRE(data.count==0&&!s.poll(data,now+2*minute,today));
        REQUIRE(!s.poll(data,s.due+minute,today)&&!data.count);
        for(int i=0;i<cap;++i){
            Ms stamp=now+i*q::interval(cap);
            REQUIRE(data.mayShow(stamp,today));
            data.shown(stamp,today);
            data.advance();REQUIRE(data.count==i+1);
            REQUIRE(!data.mayShow(stamp+minute,today));
            REQUIRE(q::unpack(q::pack(data),read));
            s.start(read,stamp,today,true);REQUIRE(!s.boot);
        }
        REQUIRE(!data.mayShow(now+day,today)&&data.mayShow(now+day,today+1));
        data.enabled=false;REQUIRE(!data.mayShow(now+day,today+1));
    }
    puts("PASS reading: shuffle, stable IDs, roundtrip, timing, restart, quota and conflicts");
}
