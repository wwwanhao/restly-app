#pragma once
#include "platform.hpp"
#include <wrl/client.h>
#include <shobjidl.h>
#include <winver.h>

namespace restly {
namespace login {
using Microsoft::WRL::ComPtr;
enum class State { Off,On,Other,Error };
inline Str shortcut(){
    PWSTR dir=nullptr;
    if(FAILED(SHGetKnownFolderPath(FOLDERID_Startup,KF_FLAG_DONT_VERIFY,nullptr,&dir)))return {};
    Str result=Str(dir)+L"\\小憩 Restly.lnk";
    CoTaskMemFree(dir);return result;
}
struct Link {
    ComPtr<IShellLinkW> link;
    ComPtr<IPersistFile> file;
    bool create(){
        return SUCCEEDED(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&link))) &&
            SUCCEEDED(link.As(&file));
    }
};
inline Str folderOf(const Str& file){
    size_t pos=file.find_last_of(L"\\/");
    if(pos==Str::npos)return {};
    return file.substr(0,pos==2&&file[1]==L':'?3:pos);
}
inline bool namedRestly(const Str& path){
    auto pos=path.find_last_of(L"\\/");
    return pos!=Str::npos&&!_wcsicmp(path.c_str()+pos+1,L"Restly.exe");
}
// 仅检查文件和产品标识，避免选错。读取版本资源不运行所选程序。
inline bool validTarget(const Str& file){
    if(!namedRestly(file))return false;
    DWORD attr=GetFileAttributesW(file.c_str());
    if(attr==INVALID_FILE_ATTRIBUTES||(attr&FILE_ATTRIBUTE_DIRECTORY))return false;
    DWORD unused=0,bytes=GetFileVersionInfoSizeW(file.c_str(),&unused);
    if(!bytes||bytes>4*1024*1024)return false;
    std::vector<BYTE> version(bytes);
    if(!GetFileVersionInfoW(file.c_str(),0,bytes,version.data()))return false;
    UINT size=0;void* name=nullptr;
    if(!VerQueryValueW(version.data(),L"\\StringFileInfo\\080404b0\\ProductName",&name,&size)||!size||!name)return false;
    return Str(static_cast<wchar_t*>(name),size-1)==L"小憩 Restly";
}
constexpr wchar_t description[]=L"小憩 Restly · 登录后在托盘启动";
struct Binding {
    State state;
    Str target{};
    bool operator==(const Binding& other)const{
        return state==other.state&&!_wcsicmp(target.c_str(),other.target.c_str());
    }
};
// 正式版和体验版共用一个启动项。只管理具有原有说明、参数、图标和工作目录的小憩链接。
inline Binding inspect(const Str& path){
    if(path.empty())return {State::Error};
    DWORD attr=GetFileAttributesW(path.c_str());
    if(attr==INVALID_FILE_ATTRIBUTES)return {GetLastError()==ERROR_FILE_NOT_FOUND?State::Off:State::Error};
    if(attr&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY))return {State::Other};
    Link s;
    std::vector<wchar_t> buf(32768);
    if(!s.create()||FAILED(s.file->Load(path.c_str(),STGM_READ))||
       s.link->GetPath(buf.data(),int(buf.size()),nullptr,SLGP_RAWPATH)!=S_OK)return {State::Other};
    Str target=buf.data();
    int index=0;
    const int length=int(buf.size());
    if(!namedRestly(target)||FAILED(s.link->GetArguments(buf.data(),length))||wcscmp(buf.data(),L"--tray")||
       FAILED(s.link->GetDescription(buf.data(),length))||wcscmp(buf.data(),description)||
       FAILED(s.link->GetIconLocation(buf.data(),length,&index))||index!=0||_wcsicmp(buf.data(),target.c_str())||
       FAILED(s.link->GetWorkingDirectory(buf.data(),length))||_wcsicmp(buf.data(),folderOf(target).c_str()))
        return {State::Other};
    return {State::On,target};
}
// 选择器只更新草稿。确认时核对原绑定，保存并读回临时文件，最后才替换。
inline bool change(const Str& path,const Binding& previous,const Str& target){
    if((previous.state!=State::Off&&previous.state!=State::On)||!(inspect(path)==previous))return false;
    if(target.empty())return previous.state==State::On&&DeleteFileW(path.c_str());
    if(!validTarget(target))return false;
    Link s;
    if(!s.create()||FAILED(s.link->SetPath(target.c_str()))||
       FAILED(s.link->SetWorkingDirectory(folderOf(target).c_str()))||FAILED(s.link->SetArguments(L"--tray"))||
       FAILED(s.link->SetDescription(description))||FAILED(s.link->SetIconLocation(target.c_str(),0)))return false;
    GUID guid{};wchar_t id[40]{};
    if(FAILED(CoCreateGuid(&guid))||!StringFromGUID2(guid,id,40))return false;
    const Str temp=path+L"."+id+L".tmp";
    if(FAILED(s.file->Save(temp.c_str(),FALSE)))return false;
    DWORD flags=MOVEFILE_WRITE_THROUGH|(previous.state==State::On?MOVEFILE_REPLACE_EXISTING:0);
    bool ok=inspect(temp)==Binding{State::On,target}&&inspect(path)==previous&&
        MoveFileExW(temp.c_str(),path.c_str(),flags);
    if(!ok)DeleteFileW(temp.c_str());
    return ok;
}
enum class Pick { Cancel,Selected,Error };
inline bool preparePicker(ComPtr<IFileOpenDialog>& picker){
    if(FAILED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&picker))))return false;
    FILEOPENDIALOGOPTIONS opts{};
    COMDLG_FILTERSPEC filter{L"小憩程序 (Restly.exe)",L"Restly.exe"};
    if(FAILED(picker->GetOptions(&opts))||FAILED(picker->SetOptions(opts|FOS_FORCEFILESYSTEM|FOS_NOCHANGEDIR|
        FOS_FILEMUSTEXIST|FOS_PATHMUSTEXIST|FOS_DONTADDTORECENT|FOS_NODEREFERENCELINKS))||
        FAILED(picker->SetFileTypes(1,&filter)))return false;
    return SUCCEEDED(picker->SetTitle(L"选择开机启动的小憩程序"));
}
inline Pick choose(HWND owner,Str& file){
    ComPtr<IFileOpenDialog> picker;
    if(!preparePicker(picker))return Pick::Error;
    ComPtr<IShellItem> dir;
    if(SUCCEEDED(SHCreateItemFromParsingName(folderOf(file).c_str(),nullptr,IID_PPV_ARGS(&dir))))
        picker->SetFolder(dir.Get());
    HRESULT hr=picker->Show(owner);
    if(hr==HRESULT_FROM_WIN32(ERROR_CANCELLED))return Pick::Cancel;
    ComPtr<IShellItem> item;
    PWSTR value=nullptr;
    if(FAILED(hr)||FAILED(picker->GetResult(&item))||FAILED(item->GetDisplayName(SIGDN_FILESYSPATH,&value)))return Pick::Error;
    file=value;CoTaskMemFree(value);return Pick::Selected;
}
inline bool reveal(HWND owner,const Str& file){
    auto dir=folderOf(file);
    DWORD attr=GetFileAttributesW(dir.c_str());
    if(dir.empty()||attr==INVALID_FILE_ATTRIBUTES||!(attr&FILE_ATTRIBUTE_DIRECTORY))return false;
    SHELLEXECUTEINFOW open{};
    open.cbSize=sizeof(open);open.fMask=SEE_MASK_FLAG_NO_UI;
    open.hwnd=owner;open.lpVerb=L"open";open.lpFile=dir.c_str();open.nShow=SW_SHOWNORMAL;
    return ShellExecuteExW(&open)!=FALSE;
}
} // namespace login
} // namespace restly
