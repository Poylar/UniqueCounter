// Renders the plugin's real views (src/ui) off screen, without the host or the game, and drives
// the HUD with a fake mouse. harness.exe <out dir>
#include "../../POEFixer/plugin_sdk/PluginSDK.h"
#include "lang_preview.generated.h"
#include "../../Plugins/UniqueCounter/src/ui/Ui.h"
#include "../../Plugins/UniqueCounter/src/ui/IconCache.h"
#include "../../POEFixer/imgui/imgui_internal.h"
#include <d3d11.h>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <map>
#pragma comment(lib,"d3d11.lib")
#pragma comment(lib,"user32.lib")
namespace UC=UniqueCounter;
static ID3D11Device* g_dev; static ID3D11DeviceContext* g_dc;
struct Img{int w=0,h=0;std::vector<unsigned char> px;bool alpha8=false;};
static std::map<ImTextureID,Img> g_srv;
static const Img& Srv(ImTextureID id){auto&i=g_srv[id];if(i.w)return i;auto*s=reinterpret_cast<ID3D11ShaderResourceView*>((uintptr_t)id);ID3D11Resource*r;s->GetResource(&r);ID3D11Texture2D*t=(ID3D11Texture2D*)r;D3D11_TEXTURE2D_DESC d;t->GetDesc(&d);d.Usage=D3D11_USAGE_STAGING;d.BindFlags=0;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;ID3D11Texture2D*c;g_dev->CreateTexture2D(&d,0,&c);g_dc->CopyResource(c,t);D3D11_MAPPED_SUBRESOURCE m;g_dc->Map(c,0,D3D11_MAP_READ,0,&m);i.w=d.Width;i.h=d.Height;i.px.resize(i.w*i.h*4);for(int y=0;y<i.h;++y)memcpy(&i.px[y*i.w*4],(char*)m.pData+y*m.RowPitch,i.w*4);g_dc->Unmap(c,0);c->Release();r->Release();return i;}
struct Canvas{int w,h;std::vector<float> c;Canvas(int W,int H):w(W),h(H),c(W*H*3){for(int y=0;y<H;++y)for(int x=0;x<W;++x){float n=((x*7919^y*104729)>>3&31)/255.f;float*p=&c[(y*W+x)*3];p[0]=.16f+n+.05f*y/H;p[1]=.15f+n;p[2]=.13f+n;}}};
static void Raster(Canvas&cv,ImDrawData*dd){
 if(dd->Textures)for(ImTextureData*t:*dd->Textures){if(t->Status==ImTextureStatus_WantCreate){t->SetTexID((ImTextureID)(1000+t->UniqueID));t->SetStatus(ImTextureStatus_OK);}else if(t->Status==ImTextureStatus_WantUpdates)t->SetStatus(ImTextureStatus_OK);else if(t->Status==ImTextureStatus_WantDestroy){t->SetTexID(0);t->SetStatus(ImTextureStatus_Destroyed);}}
 std::map<ImTextureID,ImTextureData*> own;for(ImTextureData*t:ImGui::GetPlatformIO().Textures)own[t->TexID]=t;
 for(ImDrawList*dl:dd->CmdLists)for(auto&cmd:dl->CmdBuffer){if(cmd.UserCallback)continue;ImTextureID id=cmd.GetTexID();const unsigned char*tp;int tw,th,bpp;if(own.count(id)){auto*t=own[id];tp=t->Pixels;tw=t->Width;th=t->Height;bpp=t->BytesPerPixel;}else{const Img&i=Srv(id);tp=i.px.data();tw=i.w;th=i.h;bpp=4;}
  for(unsigned e=0;e+2<cmd.ElemCount;e+=3){ImDrawVert v[3];for(int k=0;k<3;++k)v[k]=dl->VtxBuffer[cmd.VtxOffset+dl->IdxBuffer[cmd.IdxOffset+e+k]];
   float area=(v[1].pos.x-v[0].pos.x)*(v[2].pos.y-v[0].pos.y)-(v[1].pos.y-v[0].pos.y)*(v[2].pos.x-v[0].pos.x);if(area==0)continue;
   float ox=dd->DisplayPos.x,oy=dd->DisplayPos.y;
   int x0=(int)(std::max)(cmd.ClipRect.x-ox,(std::min)({v[0].pos.x,v[1].pos.x,v[2].pos.x})-ox),x1=(int)std::ceil((std::min)(cmd.ClipRect.z-ox,(std::max)({v[0].pos.x,v[1].pos.x,v[2].pos.x})-ox));
   int y0=(int)(std::max)(cmd.ClipRect.y-oy,(std::min)({v[0].pos.y,v[1].pos.y,v[2].pos.y})-oy),y1=(int)std::ceil((std::min)(cmd.ClipRect.w-oy,(std::max)({v[0].pos.y,v[1].pos.y,v[2].pos.y})-oy));
   x0=(std::max)(x0,0);y0=(std::max)(y0,0);x1=(std::min)(x1,cv.w);y1=(std::min)(y1,cv.h);
   for(int y=y0;y<y1;++y)for(int x=x0;x<x1;++x){float px=x+.5f+ox,py=y+.5f+oy;if(px<cmd.ClipRect.x||px>=cmd.ClipRect.z||py<cmd.ClipRect.y||py>=cmd.ClipRect.w)continue;
    float b0=((v[1].pos.x-px)*(v[2].pos.y-py)-(v[1].pos.y-py)*(v[2].pos.x-px))/area,b1=((v[2].pos.x-px)*(v[0].pos.y-py)-(v[2].pos.y-py)*(v[0].pos.x-px))/area,b2=1-b0-b1;
    const float eps=0;if(b0<eps||b1<eps||b2<eps)continue;
    // top-left rule stand-in: skip a shared right/bottom edge
    if((b0==0||b1==0||b2==0)&&((x+y)&1))continue;
    float col[4]={0,0,0,0};float bb[3]={b0,b1,b2};for(int k=0;k<3;++k){ImU32 c=v[k].col;for(int q=0;q<4;++q)col[q]+=bb[k]*((c>>(q*8))&255)/255.f;}
    float u=b0*v[0].uv.x+b1*v[1].uv.x+b2*v[2].uv.x,w=b0*v[0].uv.y+b1*v[1].uv.y+b2*v[2].uv.y;
    float fx=u*tw-.5f,fy=w*th-.5f;int ix=(int)std::floor(fx),iy=(int)std::floor(fy);float ax=fx-ix,ay=fy-iy;float s[4]={0,0,0,0};
    for(int q=0;q<4;++q){int sx=std::clamp(ix+(q&1),0,tw-1),sy=std::clamp(iy+(q>>1),0,th-1);float ww=((q&1)?ax:1-ax)*((q>>1)?ay:1-ay);const unsigned char*p=tp+(sy*tw+sx)*bpp;if(bpp==1){s[0]+=ww;s[1]+=ww;s[2]+=ww;s[3]+=ww*p[0]/255.f;}else for(int k=0;k<4;++k)s[k]+=ww*p[k]/255.f;}
    float a=col[3]*s[3];float*d=&cv.c[(y*cv.w+x)*3];for(int k=0;k<3;++k)d[k]=d[k]*(1-a)+col[k]*s[k]*a;}
  }}
}
static void Png(const Canvas&c,int X,int Y,int W,int H,const std::string&f){std::vector<unsigned char> raw;for(int y=Y;y<Y+H;++y){raw.push_back(0);for(int x=X;x<X+W;++x)for(int k=0;k<3;++k)raw.push_back((unsigned char)(std::clamp(c.c[(y*c.w+x)*3+k],0.f,1.f)*255+.5f));}
 static unsigned T[256];if(!T[1])for(unsigned n=0;n<256;++n){unsigned q=n;for(int k=0;k<8;++k)q=q&1?0xedb88320u^(q>>1):q>>1;T[n]=q;}
 std::vector<unsigned char> z={0x78,1};unsigned a=1,b=0;for(auto v:raw){a=(a+v)%65521;b=(b+a)%65521;}for(size_t i=0;i<raw.size();i+=65535){size_t n=(std::min)((size_t)65535,raw.size()-i);z.push_back(i+n==raw.size());z.push_back(n&255);z.push_back((unsigned char)(n>>8));z.push_back(~n&255);z.push_back((unsigned char)(~n>>8));z.insert(z.end(),raw.begin()+i,raw.begin()+i+n);}unsigned ad=b<<16|a;for(int k=3;k>=0;--k)z.push_back(ad>>(8*k)&255);
 std::ofstream o(f,std::ios::binary);o.write("\x89PNG\r\n\x1a\n",8);auto be=[&](unsigned v){for(int k=3;k>=0;--k)o.put((char)(v>>(8*k)));};auto chunk=[&](const char*t,const std::vector<unsigned char>&d){be((unsigned)d.size());unsigned cr=~0u;for(int i=0;i<4;++i)cr=T[(cr^t[i])&255]^(cr>>8);for(auto v:d)cr=T[(cr^v)&255]^(cr>>8);o.write(t,4);o.write((const char*)d.data(),d.size());be(~cr);};
 std::vector<unsigned char> h;for(unsigned v:{(unsigned)W,(unsigned)H})for(int k=3;k>=0;--k)h.push_back(v>>(8*k)&255);h.insert(h.end(),{8,2,0,0,0});chunk("IHDR",h);chunk("IDAT",z);chunk("IEND",{});}
static UC::GroundFind F(uint32_t id,const char*name,const char*base,int stack,double chaos,bool uniq,const char*path){UC::GroundFind g;g.id=id;g.kind=uniq?UC::kKindUnique:UC::kKindStackable;g.english=name;g.baseName=base;g.stack=stack;g.unitChaos=chaos;g.identityDone=true;g.path=path;g.hasPos=true;g.cellX=id;g.cellY=9;g.ageSec=.03;return g;}
int g_bad=0;static void Check(bool ok,const char*what){printf("%s %s\n",ok?"ok    ":"FAILED",what);g_bad+=!ok;}
int main(int argc,char**argv){
 std::string out=argc>1?argv[1]:".";const int W=1600,H=1000;
 D3D11CreateDevice(0,D3D_DRIVER_TYPE_WARP,0,0,0,0,D3D11_SDK_VERSION,&g_dev,0,&g_dc);
 ImGui::CreateContext();ImGuiIO&io=ImGui::GetIO();io.IniFilename=0;io.DisplaySize=ImVec2((float)W,(float)H);io.BackendFlags|=ImGuiBackendFlags_RendererHasTextures|ImGuiBackendFlags_RendererHasVtxOffset;
 ImGui::StyleColorsDark();ImGui::GetStyle().WindowRounding=6;ImGui::GetStyle().FrameRounding=4;ImGui::GetStyle().ChildRounding=5;
 io.Fonts->AddFontFromFileTTF("C:/Windows/Fonts/segoeui.ttf",17);ImFontConfig fc;fc.MergeMode=true;fc.GlyphMinAdvanceX=17;io.Fonts->AddFontFromFileTTF("../../../resources/fonts/fa-solid-900.ttf",15,&fc);
 PluginSDK::Context ctx;UC::UniqueTracker t;UC::ItemResolver res;UcUi::Settings st;UcUi::Diag dg;UcUi::IconCache ic;ic.SetContext(&ctx);ic.SetDevice(g_dev);
 const char*areas[]={"MapVaalCity","MapBluff","MapCrypt","MapAcademy","MapDecay"};int64_t now=std::time(nullptr);
 {std::ofstream o(out+"/history.txt",std::ios::binary);o<<"# UniqueCounter history v2\n";for(int i=30;i>0;--i){int64_t e=now-(int64_t)i*(i>12?21000:1500);int sec=400+(i*97)%500;o<<"M\t"<<e<<"\t"<<e-sec<<"\t"<<areas[i%5]<<"\t"<<79+i%3<<"\t"<<sec<<"\n";for(int k=0;k<(i*7)%5;++k)o<<"D\t0\t"<<e-50<<"\t"<<areas[i%5]<<"\t"<<(k==0&&i%6==0?"Headhunter":k%2?"Andvarius":"Surge of the Tide")<<"\t\tHeavy Belt\tMetadata/Items/Belts/Belt2\t"<<(k==0&&i%6==0?5200:k%2?34:0.4)<<"\t0\t1\n";for(int k=0;k<i%4;++k)o<<"D\t1\t"<<e-40<<"\t"<<areas[i%5]<<"\t"<<(k?"Chaos Orb":"Divine Orb")<<"\t\tx\tMetadata/Items/Currency/X\t"<<(k?1:210)<<"\t0\t"<<1+k<<"\n";o<<"X\tmap_item_drop_rarity_+%\t"<<30+i<<"\t"<<30+i<<"% increased Rarity of Items found in this Area\nX\tmap_pack_size_+%\t18\t18% increased Pack Size\n";}}
 t.LoadHistory(out+"/history.txt");
 double ts=1;auto frame=[&](std::vector<UC::GroundFind> g,const char*area="MapVaalCity",const char*hash="A1",bool ho=false,int cnt=1){UC::FrameObs f;f.inGame=true;f.isHideout=ho;f.areaHash=hash;f.areaName=area;f.areaChangeCounter=cnt;f.areaLevel=80;f.nowSec=ts+=.5;f.unixNow=now;f.finds=g;t.OnFrame(f);};
 const char*cur="Metadata/Items/Currency/";std::string dv=std::string(cur)+"CurrencyModValues",ch=std::string(cur)+"CurrencyRerollRare",pj=std::string(cur)+"CurrencyAddSkillGemSocket5";
 std::vector<UC::GroundFind> g={F(1,"Divine Orb","Divine Orb",1,210,false,dv.c_str()),F(2,"Divine Orb","Divine Orb",1,210,false,dv.c_str()),F(3,"Chaos Orb","Chaos Orb",3,1,false,ch.c_str()),F(4,"Chaos Orb","Chaos Orb",1,1,false,ch.c_str()),F(5,"Perfect Jeweller's Orb","Perfect Jeweller's Orb",1,31,false,pj.c_str()),F(6,"Surge of the Tide","Lumbering Talisman",1,.07,true,"m/a"),F(7,"Andvarius","Gold Ring",1,34,true,"m/b"),F(8,"Andvarius","Gold Ring",1,34,true,"m/b"),F(9,"","Heavy Belt",1,0,true,"m/c")};
 for(int i=0;i<900;++i)frame(g);
 UcUi::View v;v.ctx=&ctx;v.tracker=&t;v.resolver=&res;v.settings=&st;v.rates=UC::MakeRates(3.2,210);v.diag=&dg;v.icons=&ic;v.attached=true;dg.inView=g;dg.configDir="C:\\Fixer\\Plugins\\UniqueCounter\\config";dg.savedAt=now;for(auto&e:t.TakeEvents())dg.events.push_back(std::string("12:00:01 ")+UC::EventName(e.kind)+" "+e.name);
 std::vector<std::string> snd={"bell.wav","chime.wav","my horn.mp3"};v.sounds=&snd;st.uniques={{"Headhunter",true,"my horn.mp3"},{"Mageblood",true,"gone.wav"}};st.tracked.back().show=false;
 UcUi::HudState hs;UcUi::Actions a;UcUi::StatsPage sp;
 auto draw=[&](std::function<void()> body,Canvas*cv){io.DeltaTime=1/60.f;ImGui::NewFrame();ic.BeginFrame();body();ImGui::Render();if(cv)Raster(*cv,ImGui::GetDrawData());else{Canvas dummy(1,1);Raster(dummy,ImGui::GetDrawData());}};
 auto shot=[&](std::function<void()> body,int x,int y,int w,int h,const char*name){for(int i=0;i<5;++i)draw(body,nullptr);Canvas cv(W,H);draw(body,&cv);Png(cv,x,y,w,h,out+"/"+name);};
 io.AddMousePosEvent(5,5);auto hud=[&](bool mv){UcUi::DrawHudWindow(v,mv,hs,a);};
 st.offsetX=20;st.offsetY=20;shot([&]{hud(false);},0,0,520,300,"hud_map.png");
 st.windowAlpha=.0f;shot([&]{hud(true);},0,0,520,300,"hud_alpha0_movable.png");st.windowAlpha=.7f;
 st.showIcons=false;st.hudScale=1.3f;st.hudRows=3;shot([&]{hud(false);},0,0,620,300,"hud_noicons_scaled.png");st.showIcons=true;st.hudScale=1;st.hudRows=8;
 // every corner: pinned there, and dragged by the mouse
 for(int c=0;c<4;++c){st.corner=c;st.offsetX=30;st.offsetY=40;for(int i=0;i<4;++i)draw([&]{hud(true);},nullptr);bool r=c&1,b=c&2;float ex=r?W-30-hs.size.x:30,ey=b?H-40-hs.size.y:40;char m[80];snprintf(m,80,"corner %d placed",c);Check(std::fabs(hs.pos.x-ex)<1.5&&std::fabs(hs.pos.y-ey)<1.5,m);
  float mx=hs.pos.x+40,my=hs.pos.y+30;ImVec2 p0=hs.pos;a={};io.AddMousePosEvent(mx,my);draw([&]{hud(true);},nullptr);draw([&]{hud(true);},nullptr);io.AddMouseButtonEvent(0,true);draw([&]{hud(true);},nullptr);for(int k=1;k<=5;++k){io.AddMousePosEvent(mx+(r?-20:20)*k,my+(b?-10:10)*k);draw([&]{hud(true);},nullptr);}io.AddMouseButtonEvent(0,false);draw([&]{hud(true);},nullptr);draw([&]{hud(true);},nullptr);
  snprintf(m,80,"corner %d dragged by (100,50): offsets %d,%d",c,st.offsetX,st.offsetY);Check(st.offsetX==130&&st.offsetY==90&&a.settingsChanged&&!hs.dragging,m);Check(std::fabs(std::fabs(hs.pos.x-p0.x)-100)<1.5,"  the window followed the mouse");}
 {st.corner=0;st.offsetX=30;st.offsetY=40;a={};auto on=[&]{hud(true);};io.AddMousePosEvent(70,60);draw(on,nullptr);draw(on,nullptr);io.AddMouseButtonEvent(0,true);draw(on,nullptr);io.AddMousePosEvent(90,60);draw(on,nullptr);draw([&]{hud(false);},nullptr);Check(st.offsetX==50&&a.settingsChanged&&!hs.dragging,"menu closed while dragging: the place is saved");io.AddMouseButtonEvent(0,false);draw([&]{hud(false);},nullptr);}
 // menu closed: the mouse neither moves it nor is taken; it hides under the cursor
 st.corner=0;st.offsetX=30;st.offsetY=40;io.AddMousePosEvent(5,5);for(int i=0;i<4;++i)draw([&]{hud(false);},nullptr);io.AddMousePosEvent(60,60);st.hideOnHover=false;for(int i=0;i<3;++i)draw([&]{hud(false);},nullptr);Check(!io.WantCaptureMouse,"menu closed: clicks go to the game");st.hideOnHover=true;draw([&]{hud(false);},nullptr);draw([&]{hud(false);},nullptr);Check(ImGui::GetDrawData()->TotalVtxCount<40&&ImGui::GetDrawData()->TotalVtxCount>0,"hidden under the cursor, all but the reset button");st.hudReset=false;draw([&]{hud(false);},nullptr);Check(ImGui::GetDrawData()->TotalVtxCount==0,"without the button: all of it");st.hudReset=true;io.AddMousePosEvent(900,5);draw([&]{hud(false);},nullptr);draw([&]{hud(false);},nullptr);draw([&]{hud(false);},nullptr);Check(ImGui::GetDrawData()->TotalVtxCount>0,"back when it leaves");
 {auto on=[&]{hud(false);};auto press=[&](float x,float y){io.AddMousePosEvent(x,y);for(int i=0;i<3;++i)draw(on,nullptr);io.AddMouseButtonEvent(0,true);draw(on,nullptr);io.AddMouseButtonEvent(0,false);draw(on,nullptr);draw(on,nullptr);draw(on,nullptr);};
  auto popup=[&]()->ImGuiWindow*{for(auto*w:ImGui::GetCurrentContext()->Windows)if(w->Active&&(w->Flags&ImGuiWindowFlags_Popup))return w;return nullptr;};
  float bx=hs.pos.x+hs.size.x-10,by=hs.pos.y+10;a={};press(bx,by);Check(io.WantCaptureMouse,"reset button: takes the mouse with the menu closed");ImGuiWindow*q=popup();Check(q&&!a.resetCurrent&&!a.resetAll,"reset button: asks first");
  if(q){{Canvas cv(W,H);draw(on,&cv);Png(cv,0,0,760,340,out+"/hud_reset.png");}ImVec2 p=q->Pos,z=q->Size;press(p.x+30,p.y+z.y-20);Check(a.resetCurrent&&!a.resetAll&&!popup(),"reset button: this map");
   a={};press(bx,by);q=popup();Check(q!=nullptr,"asks again");if(q){p=q->Pos;z=q->Size;press(p.x+z.x*.5f,p.y+z.y-20);Check(!a.resetAll&&!a.resetCurrent&&popup(),"everything: asks once more");q=popup();{Canvas cv(W,H);draw(on,&cv);Png(cv,0,0,760,340,out+"/hud_reset_all.png");}p=q->Pos;z=q->Size;press(p.x+30,p.y+z.y-20);Check(a.resetAll&&!popup(),"everything: done on yes");}
   a={};press(bx,by);press(1200,800);Check(!popup()&&!a.resetAll&&!a.resetCurrent,"a click elsewhere closes the question");}
  st.offsetX=30;st.offsetY=40;auto mv=[&]{hud(true);};for(int i=0;i<3;++i)draw(mv,nullptr);a={};io.AddMousePosEvent(bx,by);for(int i=0;i<3;++i)draw(mv,nullptr);io.AddMouseButtonEvent(0,true);draw(mv,nullptr);io.AddMouseButtonEvent(0,false);draw(mv,nullptr);draw(mv,nullptr);Check(popup()&&!hs.dragging,"menu open: the button works and does not drag");a={};io.AddMousePosEvent(1200,800);for(int i=0;i<2;++i)draw(mv,nullptr);io.AddMouseButtonEvent(0,true);draw(mv,nullptr);io.AddMouseButtonEvent(0,false);draw(mv,nullptr);draw(mv,nullptr);}
 st.offsetX=9000;st.offsetY=9000;for(int i=0;i<3;++i)draw([&]{hud(false);},nullptr);Check(hs.pos.x>=0&&hs.pos.x+hs.size.x<=W+1&&hs.pos.y+hs.size.y<=H+1,"never outside the game window");st.offsetX=20;st.offsetY=20;
 for(int i=0;i<4;++i)frame({},"HideoutFelled","H",true,2);shot([&]{hud(false);},0,0,520,160,"hud_hideout.png");for(int i=0;i<4;++i)frame(g,"MapVaalCity","A1",false,3);
 auto page=[&](std::function<void()> b,float w,float h){ImGui::SetNextWindowPos(ImVec2(0,0));ImGui::SetNextWindowSize(ImVec2(w,h));ImGui::Begin("p",0,ImGuiWindowFlags_NoTitleBar);b();ImGui::End();};
 st.statsPeriod=UC::kPeriodAll;io.AddMousePosEvent(200,300);auto stats=[&]{page([&]{sp.Draw(v,a);},980,900);};for(int i=0;i<4;++i)draw(stats,nullptr);io.AddMouseButtonEvent(0,true);draw(stats,nullptr);io.AddMouseButtonEvent(0,false);draw(stats,nullptr);io.AddMousePosEvent(1500,950);shot(stats,0,0,980,900,"stats.png");
 auto narrow=[&]{page([&]{sp.Draw(v,a);},560,900);};shot(narrow,0,0,560,700,"stats_narrow.png");
 io.AddMousePosEvent(1500,950);shot([&]{page([&]{UcUi::DrawSettingsPage(v,a);},620,1000);},0,0,620,1000,"settings.png");
 for(int i=0;i<3;++i)draw(stats,nullptr);auto click=[&](float x,float y,std::function<void()> b){io.AddMousePosEvent(x,y);draw(b,nullptr);draw(b,nullptr);io.AddMouseButtonEvent(0,true);draw(b,nullptr);io.AddMouseButtonEvent(0,false);draw(b,nullptr);};
 click(105,155,stats);shot(stats,0,0,980,640,"stats_uniques.png");click(290,155,stats);io.AddMousePosEvent(520,330);shot(stats,0,0,980,640,"stats_currency.png");click(195,155,stats);shot(stats,0,0,980,330,"stats_areas.png");
 st.hideOnHover=false;auto sett=[&]{page([&]{UcUi::DrawSettingsPage(v,a);},620,2600);};io.DisplaySize.y=2600;io.AddMousePosEvent(1500,950);{Canvas big(W,2600);for(int i=0;i<4;++i)draw(sett,nullptr);float dy=0;for(auto*w:ImGui::GetCurrentContext()->Windows)if(strstr(w->Name,"diagCard"))dy=w->Pos.y;click(100,dy+18,sett);for(int i=0;i<4;++i)draw(sett,nullptr);draw(sett,&big);Png(big,0,1000,620,1500,out+"/settings2.png");}
 {for(int i=0;i<4;++i)draw(stats,nullptr);a={};click(900,47,stats);for(int i=0;i<3;++i)draw(stats,nullptr);Check(!a.resetAll,"reset all: asks first");shot(stats,0,0,980,300,"stats_reset.png");ImGuiWindow*pw=nullptr;for(auto*w:ImGui::GetCurrentContext()->Windows)if(w->Active&&(w->Flags&ImGuiWindowFlags_Popup))pw=w;Check(pw!=nullptr,"reset all: the question is shown");if(pw){click(pw->Pos.x+30,pw->Pos.y+pw->Size.y-22,stats);Check(a.resetAll,"reset all: done on yes");}}
 for(int tab=0;tab<2;++tab)for(int mx:{60,300,560}){auto pg=[&]{ImGui::SetNextWindowPos(ImVec2(0,0));ImGui::SetNextWindowSize(ImVec2(640,620));ImGui::Begin(tab?"scrollS":"scrollT",0,ImGuiWindowFlags_NoTitleBar);if(tab)UcUi::DrawSettingsPage(v,a);else sp.Draw(v,a);ImGui::End();};io.AddMousePosEvent((float)mx,400);for(int i=0;i<5;++i)draw(pg,nullptr);ImGuiWindow*w=ImGui::FindWindowByName(tab?"scrollS":"scrollT");w->Scroll.y=0;for(int i=0;i<150;++i){io.AddMouseWheelEvent(0,-1);draw(pg,nullptr);draw(pg,nullptr);}char m[90];snprintf(m,90,"%s page: the wheel reaches its end (x %d: %.0f of %.0f)",tab?"settings":"statistics",mx,w->Scroll.y,w->ScrollMax.y);Check(w->ScrollMax.y>0&&w->Scroll.y>=w->ScrollMax.y-1,m);}
 ic.Release();printf("%d failed\n",g_bad);return g_bad;}
