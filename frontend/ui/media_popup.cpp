#include "common/capture/media_names.h"
#include "frontend/ui/media_popup.h"
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <objidl.h>
#include <algorithm>
#include <string>
#include <memory>
#include <cmath>
#include <fstream>
#include <vector>
extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
}
namespace Gdiplus { using std::min; using std::max; }
#include <gdiplus.h>
#pragma comment(lib,"gdiplus.lib")

namespace ce::ui {
namespace {
namespace fs=std::filesystem;
HWND current{};
constexpr int bar=48;
using Handle=void*;
std::string Utf8(const fs::path& path) {
    auto u=path.u8string();
    return {u.begin(),u.end()};
}

// VLC 2.2 or 3 is loaded only for video playback, from the installed x64 application.
struct Playback {
    HMODULE dll{};
    Handle engine{},player{};
#define API(name, result, ...) result (*name)(__VA_ARGS__) = nullptr
    API(new_instance,Handle,int,const char* const*);
    API(release,void,Handle);
    API(media_new_path,Handle,Handle,const char*);
    API(media_release,void,Handle);
    API(media_player_new_from_media,Handle,Handle);
    API(media_player_release,void,Handle);
    API(media_player_set_hwnd,void,Handle,HWND);
    API(media_player_play,int,Handle);
    API(media_player_pause,void,Handle);
    API(media_player_stop,void,Handle);
    API(media_player_get_state,int,Handle);
    API(media_player_get_time,long long,Handle);
    API(media_player_get_length,long long,Handle);
    API(media_player_set_time,void,Handle,long long);
    API(audio_set_volume,int,Handle,int);
    API(video_take_snapshot,int,Handle,unsigned,const char*,unsigned,unsigned);
    API(video_set_mouse_input,void,Handle,unsigned);
    API(video_set_key_input,void,Handle,unsigned);
#undef API
    bool Open(HWND surface,const fs::path& path) {
        wchar_t folder[MAX_PATH]{};
        if(!GetEnvironmentVariableW(L"ProgramFiles",folder,MAX_PATH)) return false;
        auto file=fs::path(folder)/L"VideoLAN/VLC/libvlc.dll";
        file.make_preferred();
        dll=LoadLibraryExW(file.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if(!dll)return false;
        auto version=reinterpret_cast<const char*(*)()>(GetProcAddress(dll,"libvlc_get_version"));
        if(!version || (version()[0]!='3' && std::string_view(version()).substr(0,4)!="2.2.")) return false;
#define LOAD_AS(name,symbol) if(!(name=reinterpret_cast<decltype(name)>(GetProcAddress(dll,"libvlc_" #symbol))))return false
#define LOAD(name) LOAD_AS(name,name)
        LOAD_AS(new_instance,new);
        LOAD(release); LOAD(media_new_path); LOAD(media_release); LOAD(media_player_new_from_media);
        LOAD(media_player_release); LOAD(media_player_set_hwnd); LOAD(media_player_play);
        LOAD(media_player_pause); LOAD(media_player_stop); LOAD(media_player_get_state);
        LOAD(media_player_get_time); LOAD(media_player_get_length); LOAD(media_player_set_time);
        LOAD(audio_set_volume); LOAD(video_take_snapshot); LOAD(video_set_mouse_input); LOAD(video_set_key_input);
#undef LOAD
#undef LOAD_AS
        const char* args[]={"--no-video-title-show","--no-osd","--no-snapshot-preview","--quiet","--no-sub-autodetect-file"};
        engine=new_instance(int(std::size(args)),args);
        if(!engine)return false;
        Handle media=media_new_path(engine,Utf8(path).c_str());
        if(!media)return false;
        player=media_player_new_from_media(media);
        media_release(media);
        if(!player)return false;
        media_player_set_hwnd(player,surface);
        video_set_mouse_input(player,0);
        video_set_key_input(player,0);
        return media_player_play(player)==0;
    }
    ~Playback(){
        if(player){media_player_stop(player);media_player_release(player);}
        if(engine)release(engine);
        if(dll)FreeLibrary(dll);
    }
};

// A paused or occluded VLC output can have no snapshot surface immediately
// after a seek. Decode from the preceding keyframe only on this error path.
struct FrameReader {
    AVFormatContext* in{};
    AVCodecContext* decoder{};
    AVPacket* packet=av_packet_alloc();
    AVFrame* frame=av_frame_alloc();
    ~FrameReader(){
        av_frame_free(&frame);
        av_packet_free(&packet);
        avcodec_free_context(&decoder);
        avformat_close_input(&in);
    }
    bool Save(const fs::path& source,long long ms,const fs::path& path){
        AVDictionary* opts=nullptr;
        av_dict_set(&opts,"protocol_whitelist","file",0);
        int opened=avformat_open_input(&in,Utf8(source).c_str(),nullptr,&opts);
        av_dict_free(&opts);
        if(opened<0 || !packet || !frame || avformat_find_stream_info(in,nullptr)<0)return false;
        const AVCodec* codec=nullptr;
        int idx=av_find_best_stream(in,AVMEDIA_TYPE_VIDEO,-1,-1,&codec,0);
        if(idx<0 || !codec)return false;
        auto* stream=in->streams[idx];
        decoder=avcodec_alloc_context3(codec);
        if(!decoder || avcodec_parameters_to_context(decoder,stream->codecpar)<0)return false;
        decoder->thread_count=2;
        if(avcodec_open2(decoder,codec,nullptr)<0)return false;
        auto target=av_rescale_q((std::max)(0LL,ms),{1,1000},stream->time_base);
        if(in->start_time!=AV_NOPTS_VALUE)target+=av_rescale_q(in->start_time,{1,AV_TIME_BASE},stream->time_base);
        av_seek_frame(in,idx,target,AVSEEK_FLAG_BACKWARD);
        auto deadline=GetTickCount64()+2500;
        bool draining=false;
        while(!draining && GetTickCount64()<deadline){
            av_packet_unref(packet);
            draining=av_read_frame(in,packet)<0;
            if(!draining && packet->stream_index!=idx)continue;
            if(avcodec_send_packet(decoder,draining?nullptr:packet)<0)break;
            while(avcodec_receive_frame(decoder,frame)==0){
                auto pts=frame->best_effort_timestamp;
                if(pts!=AV_NOPTS_VALUE && pts+(std::max)(int64_t(1),frame->duration)<=target)continue;
                int w=frame->width,h=frame->height;
                if(w<=0 || h<=0 || w>8192 || h>8192)return false;
                auto* scaler=sws_getContext(w,h,static_cast<AVPixelFormat>(frame->format),w,h,
                                            AV_PIX_FMT_BGRA,SWS_BILINEAR,nullptr,nullptr,nullptr);
                if(!scaler)return false;
                int stride[4]={(w*4+31)&~31};
                std::vector<unsigned char> data(stride[0]*h+64);
                uint8_t* out[4]={data.data()};
                int rows=sws_scale(scaler,frame->data,frame->linesize,0,h,out,stride);
                sws_freeContext(scaler);
                if(rows!=h)return false;
                Gdiplus::Bitmap bmp(w,h,stride[0],PixelFormat32bppRGB,data.data());
                const CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
                return bmp.Save(path.c_str(),&png,nullptr)==Gdiplus::Ok;
            }
        }
        return false;
    }
};

bool CopyImage(HWND hwnd,const fs::path& path) {
    Gdiplus::Bitmap image(path.c_str());
    const UINT w=image.GetWidth(),h=image.GetHeight();
    if(!hwnd || !w || !h || w>32768 || h>32768)return false;
    // A positive-height CF_DIB is bottom-up, with DWORD-aligned BGR rows.
    const size_t stride=(size_t(w)*3+3)&~size_t(3);
    const size_t bytes=stride*h;
    HGLOBAL dib=GlobalAlloc(GHND,sizeof(BITMAPINFOHEADER)+bytes);
    auto header=static_cast<BITMAPINFOHEADER*>(GlobalLock(dib));
    if(!header){GlobalFree(dib);return false;}
    header->biSize=sizeof(*header);
    header->biWidth=w;
    header->biHeight=h;
    header->biPlanes=1;
    header->biBitCount=24;
    header->biCompression=BI_RGB;
    header->biSizeImage=static_cast<DWORD>(bytes);
    Gdiplus::BitmapData pixels{};
    Gdiplus::Rect rect(0,0,w,h);
    if(image.LockBits(&rect,Gdiplus::ImageLockModeRead,PixelFormat24bppRGB,&pixels)!=Gdiplus::Ok){
        GlobalUnlock(dib);GlobalFree(dib);return false;
    }
    auto dst=reinterpret_cast<BYTE*>(header+1);
    for(UINT y=0;y<h;++y)
        memcpy(dst+(h-1-y)*stride,static_cast<BYTE*>(pixels.Scan0)+ptrdiff_t(y)*pixels.Stride,w*3);
    image.UnlockBits(&pixels);
    GlobalUnlock(dib);

    // Offer the actual PNG bytes too, independent of the temporary file's lifetime.
    HGLOBAL png=nullptr;
    GUID pixelsFormat{};
    UINT format=RegisterClipboardFormatW(L"PNG");
    if(format && image.GetRawFormat(&pixelsFormat)==Gdiplus::Ok && pixelsFormat==Gdiplus::ImageFormatPNG){
        std::ifstream file(path,std::ios::binary|std::ios::ate);
        const auto n=static_cast<std::streamoff>(file.tellg());
        if(n>0 && n<=64*1024*1024){
            png=GlobalAlloc(GMEM_MOVEABLE,static_cast<SIZE_T>(n));
            auto data=static_cast<char*>(GlobalLock(png));
            bool read=data && file.seekg(0).read(data,n);
            if(data)GlobalUnlock(png);
            if(!read){GlobalFree(png);png=nullptr;}
        }
    }
    bool ok=false;
    for(int i=0;i<8;++i){
        if(!OpenClipboard(hwnd)){Sleep(10);continue;}
        if(EmptyClipboard()){
            if(SetClipboardData(CF_DIB,dib)){dib=nullptr;ok=true;}
            if(png && SetClipboardData(format,png)){png=nullptr;ok=true;}
        }
        CloseClipboard();
        break;
    }
    if(dib)GlobalFree(dib);
    if(png)GlobalFree(png);
    return ok;
}

std::wstring Stamp(long long ms) {
    wchar_t value[32];
    auto seconds=(std::max)(0LL,ms)/1000;
    swprintf_s(value,L"%02lld:%02lld",seconds/60,seconds%60);
    return value;
}

struct Popup {
    HWND hwnd{},surface{},close{};
    fs::path file,shots;
    ULONG_PTR token{};
    std::unique_ptr<Gdiplus::Image> image;
    Playback vlc;
    RECT restore{},screen{};
    long long paintedTime=-1;
    int paintedState=-1;
    bool showingNotice=false;
    void RefreshBar(){RECT r{0,h-bar,w,h};InvalidateRect(hwnd,&r,FALSE);}
    bool full=false,drag=false,volumeDrag=false;
    int volume=80,hover=-1;
    ULONGLONG lastMove=0,noticeUntil=0;
    std::wstring notice;
    int w=900,h=550;
    bool controls=true;
    int Right()const{return w-322;}
    int Bottom()const{return h-(controls?bar:0);}
    ~Popup(){image.reset();if(token)Gdiplus::GdiplusShutdown(token);}
    void Layout(){
        if(surface)MoveWindow(surface,0,0,w,Bottom(),TRUE);
        if(close)SetWindowPos(close,HWND_TOP,w-42,6,34,32,SWP_NOACTIVATE|(controls?SWP_SHOWWINDOW:SWP_HIDEWINDOW));
        InvalidateRect(hwnd,nullptr,FALSE);
    }
    void Toggle(){
        if(!vlc.player)return;
        if(vlc.media_player_get_state(vlc.player)==6){
            vlc.media_player_stop(vlc.player);vlc.media_player_play(vlc.player);
        }else vlc.media_player_pause(vlc.player);
    }
    void Full(){
        controls=true;lastMove=GetTickCount64();hover=-1;
        full=!full;
        if(full)GetWindowRect(hwnd,&restore);
        SetWindowLongPtrW(hwnd,GWL_STYLE,WS_POPUP|WS_VISIBLE|WS_CLIPCHILDREN);
        RECT rect=full?screen:restore;
        SetWindowPos(hwnd,HWND_TOPMOST,rect.left,rect.top,rect.right-rect.left,rect.bottom-rect.top,SWP_FRAMECHANGED);
    }
    void Frame(bool copy){
        std::error_code ec;
        auto dir=copy?fs::temp_directory_path(ec):shots;
        if(!ec && !copy && !ce::media_names::Prepare(dir)) ec=std::make_error_code(std::errc::io_error);
        auto path=dir/(L".staging_Frame_"+std::to_wstring(GetSystemTimeAsFileTimeValue())+L".png");
        bool available=bool(image);
        bool ok=false;
        if(image) ok=copy && CopyImage(hwnd,file);
        else if(!ec && vlc.player){
            const auto time=vlc.media_player_get_time(vlc.player);
            bool saved=!vlc.video_take_snapshot(vlc.player,0,Utf8(path).c_str(),0,0) &&
                       fs::is_regular_file(path,ec);
            if(!saved && time>=0)saved=FrameReader{}.Save(file,time,path);
            available=saved;
            ok=saved && (!copy || CopyImage(hwnd,path));
            if(ok && !copy) {
                fs::path published;
                ok=ce::media_names::Publish(path,dir,ce::media_names::Now(dir.filename().wstring(),L" Frame"),L"png",published);
            }
            if(copy || !ok) fs::remove(path,ec);
        }
        notice=ok?(copy?L"Frame copied":L"Frame saved"):copy && available?L"Clipboard unavailable. Retry":L"Frame unavailable";
        noticeUntil=GetTickCount64()+1600;
    }
    static unsigned long long GetSystemTimeAsFileTimeValue(){
        FILETIME t;GetSystemTimeAsFileTime(&t);
        return (static_cast<unsigned long long>(t.dwHighDateTime)<<32)|t.dwLowDateTime;
    }
    void Folder(){
        auto arg=L"/select,\""+file.wstring()+L"\"";
        ShellExecuteW(hwnd,L"open",L"explorer.exe",arg.c_str(),nullptr,SW_SHOWNORMAL);
    }
    void Scrub(int x){
        if(volumeDrag) {
            volume=std::clamp((x-(w-244))*100/62,0,100);
            vlc.audio_set_volume(vlc.player,volume);
        } else {
            auto len=vlc.media_player_get_length(vlc.player);
            if(len>0)vlc.media_player_set_time(vlc.player,len*std::clamp(x-100,0,Right()-100)/(Right()-100));
        }
    }
    int Hit(int x,int y)const{
        if(controls && y<44 && x>w-44)return 8;
        if(!controls || y<h-bar)return -1;
        if(x>=w-168)return 4+std::clamp((x-w+168)/42,0,3);
        if(image)return -1;
        if(x>=w-250)return 3;
        if(x>=w-280)return 2;
        if(x>=90 && x<=Right()+10)return 1;
        return x<50?0:-1;
    }
    void Click(int x,int y){
        switch(Hit(x,y)){
        case 0:Toggle();break;
        case 1:case 3:
            volumeDrag=Hit(x,y)==3;drag=true;SetCapture(hwnd);Scrub(x);break;
        case 2:volume=volume?0:80;vlc.audio_set_volume(vlc.player,volume);break;
        case 4:Frame(true);break;
        case 5:if(!image)Frame(false);break;
        case 6:Folder();break;
        case 7:Full();break;
        case 8:PostMessageW(hwnd,WM_CLOSE,0,0);break;
        default:if(y<h-bar)SetTimer(hwnd,2,GetDoubleClickTime(),nullptr);break;
        }
    }
    void Paint(){
        using namespace Gdiplus;
        PAINTSTRUCT ps;HDC dc=BeginPaint(hwnd,&ps);
        {
            Graphics canvas(dc);
            SolidBrush bg(Color(15,16,21)),white(Color(228,230,239)),accent(Color(255,65,91)),track(Color(62,65,77));
            if(image && ps.rcPaint.top<Bottom()){
                canvas.FillRectangle(&bg,0,0,w,Bottom());
                float scale=(std::min)(w/float(image->GetWidth()),Bottom()/float(image->GetHeight()));
                int iw=int(scale*image->GetWidth()),ih=int(scale*image->GetHeight());
                canvas.DrawImage(image.get(),(w-iw)/2,(Bottom()-ih)/2,iw,ih);
            }
            if(controls && ps.rcPaint.bottom>h-bar && w>0){
                // One opaque blit. No intermediate background or partially drawn controls.
                Bitmap strip(w,bar,PixelFormat32bppPARGB);
                {
                Graphics g(&strip);
                g.Clear(Color(15,16,21));
                g.SetSmoothingMode(SmoothingModeAntiAlias);
                g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
                int mid=bar/2;
                Font text(L"Segoe UI",12,FontStyleRegular,UnitPixel);
                SolidBrush muted(Color(167,171,185)),highlight(Color(43,45,56));
                StringFormat center;center.SetAlignment(StringAlignmentCenter);center.SetLineAlignment(StringAlignmentCenter);
                auto label=[&](int x,const std::wstring& str){
                    g.DrawString(str.c_str(),-1,&text,PointF(float(x),float(mid)),&center,&muted);
                };
                auto icon=[&](int x,int id){
                    const auto origin=g.Save();
                    g.TranslateTransform(float(x),float(mid));
                    if(id==hover)g.FillEllipse(&highlight,-16,-16,32,32);
                    Pen stroke(id==hover?&accent:&white,1.55f);
                    stroke.SetLineJoin(LineJoinRound);
                    stroke.SetLineCap(LineCapRound,LineCapRound,DashCapRound);
                    auto line=[&](int x1,int y1,int x2,int y2){g.DrawLine(&stroke,x1,y1,x2,y2);};
                    if(id==0){
                        if(paintedState==3){
                            g.FillRectangle(&white,-5,-7,3,14);g.FillRectangle(&white,2,-7,3,14);
                        }else{
                            Point tri[]={{-5,-7},{7,0},{-5,7}};g.FillPolygon(&white,tri,3);
                        }
                    }else if(id==2){
                        Point speaker[]={{-8,-3},{-5,-3},{-1,-7},{-1,7},{-5,3},{-8,3}};
                        g.DrawPolygon(&stroke,speaker,6);
                        if(volume){g.DrawArc(&stroke,-4,-5,8,10,-48,96);g.DrawArc(&stroke,-7,-8,15,16,-47,94);}
                        else{line(3,-2,7,2);line(3,2,7,-2);}
                    }else if(id==4){
                        g.DrawRectangle(&stroke,-3,-3,10,10);
                        line(-7,3,-7,-7);line(-7,-7,3,-7);
                    }else if(id==5){
                        line(0,-7,0,3);line(-4,-1,0,3);line(4,-1,0,3);
                        line(-7,3,-7,7);line(-7,7,7,7);line(7,7,7,3);
                    }else if(id==6){
                        Point folder[]={{-8,-6},{-2,-6},{0,-4},{8,-4},{8,6},{-8,6}};
                        g.DrawPolygon(&stroke,folder,6);line(-8,-1,8,-1);
                    }else{
                        int a=full?3:7,b=10-a;
                        for(int dx:{-1,1})for(int dy:{-1,1}){
                            line(dx*a,dy*a,dx*b,dy*a);line(dx*a,dy*a,dx*a,dy*b);
                        }
                    }
                    g.Restore(origin);
                };
                auto slider=[&](int x,int end,float fraction){
                    int edge=x+int(std::clamp(fraction,0.f,1.f)*(end-x));
                    const bool seek=x==100;
                    const int radius=hover==(seek?1:3)?5:3;
                    g.FillRectangle(&track,x,mid-1,end-x,2);
                    g.FillRectangle(seek?&accent:&white,x,mid-1,edge-x,2);
                    g.FillEllipse(&white,edge-radius,mid-radius,radius*2,radius*2);
                };
                if(vlc.player){
                    auto t=vlc.media_player_get_time(vlc.player),len=vlc.media_player_get_length(vlc.player);
                    paintedTime=t;
                    paintedState=vlc.media_player_get_state(vlc.player);
                    icon(25,0);
                    label(68,Stamp(t));
                    slider(100,Right(),len>0?t/float(len):0);
                    label(Right()+32,Stamp(len));
                    icon(w-265,2);
                    slider(w-244,w-182,volume/100.f);
                }
                icon(w-147,4);
                if(!image)icon(w-105,5);
                icon(w-63,6);
                icon(w-21,7);
                showingNotice=GetTickCount64()<noticeUntil;
                if(showingNotice){
                    int cx=(Right()+100)/2;
                    g.FillRectangle(&bg,cx-72,mid-11,144,22);
                    label(cx,notice);
                }
                }
                canvas.DrawImage(&strip,0,h-bar,w,bar);
            }
        }
        EndPaint(hwnd,&ps);
    }
};

LRESULT CALLBACK Procedure(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp){
    auto* p=reinterpret_cast<Popup*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    if(!p)return DefWindowProcW(hwnd,msg,wp,lp);
    auto& v=*p;
    const int x=GET_X_LPARAM(lp),y=GET_Y_LPARAM(lp);
    switch(msg){
    case WM_SIZE:
        if(wp!=SIZE_MINIMIZED){v.w=LOWORD(lp);v.h=HIWORD(lp);v.Layout();}
        return 0;
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:v.Paint();return 0;
    case WM_MOUSEMOVE:
        v.lastMove=GetTickCount64();
        if(v.hover!=v.Hit(x,y)){
            v.hover=v.Hit(x,y); v.RefreshBar();
            TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,hwnd,0};
            TrackMouseEvent(&track);
        }
        if(!v.controls){v.controls=true;v.Layout();}
        if(v.drag){v.Scrub(x);v.RefreshBar();}
        return 0;
    case WM_MOUSELEAVE:v.hover=-1;v.RefreshBar();return 0;
    case WM_CAPTURECHANGED:v.drag=false;return 0;
    case WM_LBUTTONDOWN:v.Click(x,y);v.RefreshBar();return 0;
    case WM_LBUTTONUP:if(v.drag){v.drag=false;ReleaseCapture();}return 0;
    case WM_LBUTTONDBLCLK:
        KillTimer(hwnd,2);
        if(y<v.Bottom())v.Full();
        return 0;
    case WM_TIMER:
        if(wp==2){KillTimer(hwnd,2);v.Toggle();return 0;}
        if(v.vlc.player && v.vlc.media_player_get_state(v.vlc.player)==7) {
            v.notice=L"Could not play media";v.noticeUntil=GetTickCount64()+2000;
            v.lastMove=GetTickCount64();
        }
        if(v.full && !v.drag && v.controls && GetTickCount64()>v.lastMove+2600 && v.hover<0 && !v.image){
            v.controls=false;v.Layout();
        }
        if(v.controls && (v.showingNotice!=(GetTickCount64()<v.noticeUntil) ||
           (v.vlc.player && (v.paintedTime!=v.vlc.media_player_get_time(v.vlc.player) ||
                             v.paintedState!=v.vlc.media_player_get_state(v.vlc.player)))))
            v.RefreshBar();
        return 0;
    case WM_KEYDOWN:
        switch(wp){
        case VK_ESCAPE:if(v.full)v.Full();else DestroyWindow(hwnd);break;
        case VK_SPACE:v.Toggle();break;
        case 'F':v.Full();break;
        case 'C':if(GetKeyState(VK_CONTROL)<0)v.Frame(true);break;
        case 'S':if(GetKeyState(VK_CONTROL)<0 && !v.image)v.Frame(false);break;
        case VK_LEFT:case VK_RIGHT:
            if(v.vlc.player)v.vlc.media_player_set_time(v.vlc.player,(std::max)(0LL,
                v.vlc.media_player_get_time(v.vlc.player)+(wp==VK_LEFT?-5000:5000)));
            break;
        }
        return 0;
    case WM_DRAWITEM:{
        auto* d=reinterpret_cast<DRAWITEMSTRUCT*>(lp);
        Gdiplus::Graphics g(d->hDC);
        g.Clear(Gdiplus::Color(22,23,30));
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        Gdiplus::Pen pen(Gdiplus::Color(239,240,247),1.6f);
        g.DrawLine(&pen,12,11,22,21);g.DrawLine(&pen,22,11,12,21);
        return TRUE;
    }
    case WM_COMMAND:if(LOWORD(wp)==1)DestroyWindow(hwnd);return 0;
    case WM_DESTROY:
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,0);
        current=nullptr;
        delete p;
        return 0;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
}

bool MediaPopupOpen(){return current!=nullptr;}
bool MediaPopupContains(POINT point){
    RECT r{};
    return current && GetWindowRect(current,&r) && PtInRect(&r,point);
}
void CloseMediaPopup(){if(current)DestroyWindow(current);}
bool OpenMediaPopup(const fs::path& file,const fs::path& shots,bool image,HWND drawer){
    CloseMediaPopup();
    auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.style=CS_DBLCLKS;wc.hInstance=instance;wc.lpszClassName=L"ReplayByteMediaPopup";
    wc.lpfnWndProc=Procedure;wc.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));
    RegisterClassW(&wc);
    auto p=std::make_unique<Popup>();
    Gdiplus::GdiplusStartupInput input;
    if(Gdiplus::GdiplusStartup(&p->token,&input,nullptr)!=Gdiplus::Ok)return false;
    p->file=file;p->shots=shots;
    if(image){
        p->image.reset(Gdiplus::Image::FromFile(file.c_str()));
        if(!p->image || !p->image->GetWidth() || !p->image->GetHeight())return false;
    }
    MONITORINFO monitor{sizeof(monitor)};
    if(!GetMonitorInfoW(MonitorFromWindow(drawer,MONITOR_DEFAULTTOPRIMARY),&monitor))return false;
    p->screen=monitor.rcMonitor;
    RECT area=monitor.rcWork,side{};
    if(drawer && GetWindowRect(drawer,&side)) area.left=(std::max)(area.left,side.right);
    int sw=area.right-area.left,sh=area.bottom-area.top;
    const int margin=sw>=800?20:6;
    int w=(std::min)(sw-2*margin,(sh-2*margin-bar)*16/9);
    if(w<460)return false;
    int h=w*9/16+bar;
    current=CreateWindowExW(WS_EX_TOPMOST,wc.lpszClassName,file.filename().c_str(),WS_POPUP|WS_CLIPCHILDREN,
                            area.left+(sw-w)/2,area.top+(sh-h)/2,w,h,nullptr,nullptr,instance,nullptr);
    if(!current)return false;
    p->hwnd=current;p->w=w;p->h=h;
    SetWindowDisplayAffinity(current,WDA_EXCLUDEFROMCAPTURE);
    if(!image){
        p->surface=CreateWindowExW(0,L"STATIC",L"",WS_CHILD|WS_VISIBLE|WS_DISABLED|SS_BLACKRECT|WS_CLIPSIBLINGS,
                                    0,0,w,h-bar,current,nullptr,instance,nullptr);
        if(!p->surface || !p->vlc.Open(p->surface,file)){
            p.reset();DestroyWindow(current);current=nullptr;return false;
        }
        p->vlc.audio_set_volume(p->vlc.player,p->volume);
    }
    p->close=CreateWindowExW(0,L"BUTTON",L"\u00D7",WS_VISIBLE|WS_CHILD|BS_OWNERDRAW,
                              w-42,6,34,32,current,reinterpret_cast<HMENU>(1),instance,nullptr);
    p->Layout();
    p->lastMove=GetTickCount64();
    SetWindowLongPtrW(current,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(p.release()));
    SetTimer(current,1,120,nullptr);
    ShowWindow(current,SW_SHOW);
    SetForegroundWindow(current);
    return true;
}
}
