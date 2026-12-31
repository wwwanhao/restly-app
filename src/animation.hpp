#pragma once
#include "application.hpp"
namespace restly {
void Animation::stop(){
    cat.close();clips.clear();index=0;finished=false;catTime=-1;
}
void Animation::release(){
    stop();idle.close();pet.close();media.close();
    last=idleTime=0;petTime=-1;decoding=false;
    previousScene.clear();std::vector<uint8_t>().swap(petMask);shown=-2;
}
void Animation::play(std::vector<int> actions){
    if(clips==actions)return;
    stop();
    clips=std::move(actions);
    if(!clips.empty()){
        catTime=0;petTime=-1;pet.close();
    }
}
void Animation::touch(){
    if((catTime<0||finished)&&petTime<0){petTime=0;last=GetTickCount64();}
}
static void featherPet(Video& v,int opacity,std::vector<uint8_t>& mask){
    if(mask.size()!=v.pixels.size()){
        mask.resize(v.pixels.size());
    // 对应原画中眼睛与近侧耳朵的两个局部蒙版。
        for(int j=0;j<v.height;++j){
            float y=(j+.5f)/v.height;
            for(int i=0;i<v.width;++i){
                float x=(i+.5f)/v.width;
                auto dist=[&](float a,float b,float w,float h){
                    return std::sqrt((x-a)*(x-a)/(w*w)+(y-b)*(y-b)/(h*h));
                };
                float d=std::min((dist(.59f,.40f,.40f,.38f)-.79f)/.21f,(dist(.22f,.81f,.21f,.15f)-.68f)/.32f);
                mask[j*v.width+i]=uint8_t(std::clamp(1.f-d,0.f,1.f)*255);
            }
        }
    }
    for(size_t i=0;i<mask.size();++i){
        int a=mask[i]*opacity/255;
        auto& p=v.pixels[i];
        if(!a){p=0;continue;}
        if(a==255)continue;
        auto scale=[&](int shift){return ((p>>shift)&255)*a/255;};
        p=(uint32_t(a)<<24)|(scale(16)<<16)|(scale(8)<<8)|scale(0);
    }
}
bool Animation::update(Ms clock,bool inWindow,bool inToast,bool ambient){
    if(failed)return false;
    Ms elapsed=last?std::clamp<Ms>(clock-last,0,95):0;
    last=clock;
    auto frame=[&](Video& film,int resource,Ms& position,bool loop)->bool{
        bool first=!film.frames;
        if(first){
            Blob b(resource);
            if(!film.open(media,b.data,b.bytes)){failed=true;return false;}
        }
        int prior=int(position*film.fps/1000);
        if(!first)position+=elapsed;
        else position=0;
        const auto length=Ms(film.frames)*1000/film.fps;
        if(position>=length && loop)position%=length;
        int frameIndex=std::min(film.frames-1,int(position*film.fps/1000));
        if(frameIndex==prior&&!first)return false;
        if(!film.seek(frameIndex)){failed=true;return false;}
        return true;
    };
    bool moved=false;
    if(!inWindow){petTime=-1;pet.close();}
    if(catTime>=0&&!finished){
        moved=frame(cat,FILM_WATER+clips[index],catTime,false);
        if(!failed&&catTime*cat.fps>=1000LL*cat.frames){
            if(index+1<int(clips.size())){
                ++index;cat.close();catTime=0;
                moved=frame(cat,FILM_WATER+clips[index],catTime,false);
            }else {finished=true;moved=true;}
        }
    }
    if(inWindow && ambient && (catTime<0||finished))moved|=frame(idle,FILM_IDLE,idleTime,true);
    if(!ambient||!inWindow)idle.close();
    if(petTime>=0 && inWindow){
        if(frame(pet,FILM_PET,petTime,false)){
            featherPet(pet,int(255*std::min({1.,petTime/160.,(2400-petTime)/160.})),petMask);
            moved=true;
        }
        if(petTime>=2400){petTime=-1;pet.close();moved=true;}
    }
    decoding=(inWindow&&ambient)||petTime>=0||(catTime>=0&&!finished&&(inWindow||inToast));
    if(failed){release();return true;}
    return moved||previousScene.dc;
}
void Animation::prepareScene(Canvas& c,bool smooth){
    const int next=catTime>=0&&!finished&&cat.frames?clips[index]:-1;
    if(!smooth)previousScene.clear();
    if(next==shown)return;
    if(smooth && shown!=-2){
        int w=c.px(337),y=c.px(225),height=c.px(540)-y;
        if(previousScene.ensure(c.dc,w,height)){
            BitBlt(previousScene.dc,0,0,w,height,c.dc,0,y,SRCCOPY);
            blendStart=GetTickCount64();blendLength=next<0?270:160;
        }
    }
    shown=next;
}
void Animation::paintSky(Canvas& c,bool partial){
    const bool acting=catTime>=0&&!finished&&cat.frames;
    const int image=acting?ART_LEDGE:ART_BASE;
    int w=c.px(337),h=c.px(540);
    // 静态天空和木窗台只在尺寸或插画改变时做一次高质量缩放。
    bool dirty=backdrop.w!=w||backdrop.h!=h||backdropId!=image;
    if(!partial||acting||!idle.frames){
        if(backdrop.ensure(c.dc,w,h)){
            if(dirty){
                Canvas bg{backdrop.dc,c.art,c.scale};
                bg.picture(image,{-12,0,360,540});
                backdropId=image;
            }
            BitBlt(c.dc,0,0,w,h,backdrop.dc,0,0,SRCCOPY);
        }else c.picture(image,{-12,0,360,540});
    }
    if(acting)c.frame(cat,{91,233,243,243});
    else{
        if(idle.frames){
            int state=c.clip({0,225,337,315});
            c.frame(idle,{-12,202,360,338},true);c.restore(state);
        }
        if(pet.frames)c.frame(pet,{98,339,90,84});
    }
    if(previousScene.dc){
        double f=double(GetTickCount64()-blendStart)/blendLength;
        if(f>=1)previousScene.clear();
        else{
            BYTE a=BYTE(255*(1-f*f*(3-2*f)));
            AlphaBlend(c.dc,0,c.px(225),previousScene.w,previousScene.h,previousScene.dc,0,0,previousScene.w,
                previousScene.h,{AC_SRC_OVER,0,a,0});
        }
    }
}
void Animation::paintPostcard(Canvas& c,Box box){if(cat.frames)c.frame(cat,box);}
void App::syncCat(){
    std::vector<int> kinds;
    if(motion()&&prefs.scene&&toast.hwnd&&!card.eyeUntil&&!card.leaving){
        for(auto& r:card.rows){
            auto t=tasks.find(r.id);
            if(r.result==Act::None && t && t->icon<4 && std::find(kinds.begin(),kinds.end(),t->icon)==kinds.end())
                kinds.push_back(t->icon);
            if(kinds.size()==4)break;
        }
    }
    animation.play(std::move(kinds));
}
void App::updateAnimation(){
    const bool enabled=sceneOn();
    const bool sceneVisible=enabled&&windowScene();
    const bool showCat=enabled&&!card.quote&&toast.visible()&&!card.leaving&&card.receipt.empty();
    if(!sceneVisible&&!showCat){
        if(animation.media.sample||animation.decoding||animation.catTime>=0)animation.release();
    }else{
        if(showCat){
            if(animation.clips.empty()&&!animation.failed)syncCat();
        }else if(animation.catTime>=0)animation.stop();
        if(!sceneVisible||!prefs.ambient){animation.idle.close();animation.idleTime=0;}
        if(!sceneVisible){animation.pet.close();animation.petTime=-1;}
    }
    bool actor=!animation.failed&&(animation.previousScene.dc||(showCat&&animation.catTime>=0&&!animation.finished)||animation.petTime>=0);
    bool sea=!animation.failed&&sceneVisible&&prefs.ambient;
    bool sliding=motion()&&toast.visible()&&(card.leaving||Ms(GetTickCount64())-card.born<330);
    bool controls=motion()&&windowScene()&&(main.switching||hintStart);
    UINT delay=(actor||sliding||controls)?15:sea?30:toast.visible()?(card.quote?(card.total?240:0):80):0;
    if(delay!=frameDelay){
        if(delay){
            if(!frameDelay)animation.last=GetTickCount64();
            SetTimer(host,frameTimer,delay,nullptr);
        }else KillTimer(host,frameTimer);
        frameDelay=delay;
    }
    if(!main.hwnd&&!toast.hwnd&&!editor.hwnd&&!menu.hwnd)art.clear();
}
void App::animate(){
    const Ms clock=GetTickCount64();
    if(toast.hwnd)cardFrame(clock);
    if(main.switching||hintStart){
        if(!motion()||clock-main.switchAt>=220)main.switching={};
        if(!motion()||clock-hintStart>=hintFade)hintStart=0;
        main.redraw();
    }
    const bool enabled=sceneOn();
    if(enabled&&(windowScene()||(!card.quote&&toast.visible()))){
        bool changed=animation.update(clock,windowScene(),!card.quote&&toast.visible(),prefs.ambient);
        if(changed){
            if(windowScene()){
                RECT dirty{0,main.px(225),main.px(337),main.px(540)};
                main.frameDirty=true;InvalidateRect(main.hwnd,&dirty,FALSE);
            }else if(toast.visible()&&animation.cat.frames&&card.receipt.empty()){
                int y=(card.body-162)/2;
                RECT dirty{toast.px(15),toast.px(y),toast.px(125),toast.px(y+110)};
                toast.frameDirty=true;InvalidateRect(toast.hwnd,&dirty,FALSE);
            }
        }
    }
    if(!animation.decoding||frameDelay==15)updateAnimation();
}
} // namespace restly
