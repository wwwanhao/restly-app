#include "media.hpp"
#include <cstdio>
#include <fstream>
#include <iterator>
#include <chrono>
using namespace restly;
#define CHECK(cond) do { if(!(cond)){std::printf("FAIL %s line %d HRESULT %08lx\n",name,__LINE__,(long)track.error);return 1;} }while(false)
int main(){
    CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    {
        Media media;
        const char* files[]={"idle","pet","water","eye","move","pose"};
        int sizes[]={600,144,186,168,204,156};
        for(int k=0;k<6;++k){
            auto name=files[k];
            auto begin=std::chrono::steady_clock::now();
            std::ifstream f(std::string("assets/windows/")+name+".rlv",std::ios::binary);
            std::vector<unsigned char> bytes{std::istreambuf_iterator<char>(f),{}};
            Video track;
            CHECK(!bytes.empty() && track.open(media,bytes.data(),bytes.size()));
            CHECK(track.frames==sizes[k]);
            CHECK(track.fps==(k?60:30));
            unsigned changes=0;
            std::vector<unsigned> first;
            for(int n=0;n<track.frames;n++){
                CHECK(track.seek(n));
                auto& pix=track.pixels;
                CHECK(pix.size()==size_t(track.width*track.height));
                if(n==0)first=pix;
                else changes+=first!=pix;
                if(k>=2){
                    CHECK(pix.front()==0 && pix.back()==0);
                    CHECK(std::count_if(pix.begin(),pix.end(),[](unsigned pixel){return (pixel>>24)>250;})>4000);
                }else CHECK(pix.front()>>24==255);
            }
            CHECK(changes>size_t(track.frames/2));
            CHECK(track.seek(0) && first==track.pixels);
            auto elapsed=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-begin).count();
            std::printf("PASS %s %d frames, %d x %d, %lld ms\n",name,track.frames,track.width,track.height,(long long)elapsed);
        }
    }
    CoUninitialize();
}
