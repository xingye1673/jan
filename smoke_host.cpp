#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <fstream>
#include <iostream>
#include <string>
#include "PluginInterface.h"
int wmain(int argc,wchar_t** argv){
 if(argc<2)return 1;
 HMODULE dll=LoadLibraryW(argv[1]);if(!dll){std::cerr<<"LoadLibrary error "<<GetLastError()<<"\n";return 2;}
 auto get=reinterpret_cast<ITMPlugin*(*)()>(GetProcAddress(dll,"TMPluginGetInstance"));if(!get)return 3;auto* p=get();if(!p||p->GetAPIVersion()!=7||p->GetItem(1))return 4;
 auto* item=p->GetItem(0);if(!item||!item->IsCustomDraw()||item->GetItemWidth()<240)return 5;
 p->DataRequired();
 bool found=false;
 for(int i=0;i<50;i++){std::wstring tip=p->GetTooltipInfo();if(tip.find(L"Mock-Qwen4-35B")!=std::wstring::npos&&tip.find(L"活跃 2")!=std::wstring::npos&&tip.find(L"50.0%")!=std::wstring::npos&&tip.find(L"120")!=std::wstring::npos&&tip.find(L"11.8/12.2K")!=std::wstring::npos&&tip.find(L"IN 12.2K")!=std::wstring::npos){found=true;break;}Sleep(200);}
 if(!found){std::wcerr<<L"Mock API snapshot missing: "<<p->GetTooltipInfo()<<L"\n";return 6;}
 int w=item->GetItemWidth(),h=36;HDC dc=CreateCompatibleDC(nullptr);BITMAPINFO bi{};bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);bi.bmiHeader.biWidth=w;bi.bmiHeader.biHeight=-h;bi.bmiHeader.biPlanes=1;bi.bmiHeader.biBitCount=32;bi.bmiHeader.biCompression=BI_RGB;
 void* pixels=nullptr;HBITMAP bmp=CreateDIBSection(dc,&bi,DIB_RGB_COLORS,&pixels,nullptr,0);
 if(!dc||!bmp||!pixels)return 7;
 auto old=SelectObject(dc,bmp);RECT r{0,0,w,h};auto brush=CreateSolidBrush(RGB(28,31,37));FillRect(dc,&r,brush);DeleteObject(brush);
 item->DrawItem(dc,0,0,w,h,true);GdiFlush();
 BITMAPFILEHEADER bf{};bf.bfType=0x4d42;bf.bfOffBits=sizeof(bf)+sizeof(BITMAPINFOHEADER);bf.bfSize=bf.bfOffBits+w*h*4;
 std::ofstream out("out/preview-prefill.bmp",std::ios::binary);out.write((char*)&bf,sizeof(bf));out.write((char*)&bi.bmiHeader,sizeof(bi.bmiHeader));out.write((char*)pixels,w*h*4);out.close();
 if(item->OnMouseEvent(IPluginItem::MT_WHEEL_DOWN,0,0,nullptr,0)!=1)return 8;
 FillRect(dc,&r,(HBRUSH)GetStockObject(BLACK_BRUSH));
 item->DrawItem(dc,0,0,w,h,true);GdiFlush();
 std::ofstream out2("out/preview-decode.bmp",std::ios::binary);out2.write((char*)&bf,sizeof(bf));out2.write((char*)&bi.bmiHeader,sizeof(bi.bmiHeader));out2.write((char*)pixels,w*h*4);out2.close();
 SelectObject(dc,old);DeleteObject(bmp);DeleteDC(dc);
 std::cout<<"DLL export/ABI, mock HTTP polling, tooltip and GDI drawing passed\n";return 0;
}
