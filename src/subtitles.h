/* Optional UTF-8 SubRip sidecar. Offsets point into one bounded read-only copy. */
#define CreateFontIndirectW ((U(*)(const void*))imports[52])
#define DeleteObject ((U(*)(U))imports[53])
#define DrawTextW ((int(*)(U,const W*,int,int*,U))imports[54])
#define SelectObject ((U(*)(U,U))imports[55])
#define SetBkMode ((U(*)(U,U))imports[56])
#define SetTextColor ((U(*)(U,U))imports[57])
typedef struct {U start,end,at,len;} Cue;
static struct {
    B *data;Cue *cues;
    U count,enabled,font,last;
    int height;
    W line[385];
} subs;
static U parseTime(const B *p,U *out){
    if(p[2]!=':' || p[5]!=':' || (p[8]!=',' && p[8]!='.'))return 0;
    for(U i=0;i<12;i++)
        if(i!=2 && i!=5 && i!=8 && (p[i]<'0' || p[i]>'9'))return 0;
    U h=10*(p[0]-48)+p[1]-48,m=10*(p[3]-48)+p[4]-48,s=10*(p[6]-48)+p[7]-48;
    if(m>59 || s>59 || h>24)return 0;
    *out=((h*60+m)*60+s)*1000+100*(p[9]-48)+10*(p[10]-48)+p[11]-48;
    return 1;
}
static U endLine(const B *s,U n,U i){
    while(i<n && s[i]!='\n')i++;
    return i;
}
static void loadSubs(const W *path){
    W name[260];U n=0;
    while(path[n]){name[n]=path[n];n++;}
    name[n-3]='s';name[n-2]='r';name[n-1]='t';name[n]=0;
    U f=CreateFileW(name,0x80000000u,1,0,3,0x80,0);
    if(f==~0u)return;
    U hi=0,got=0;
    n=GetFileSize(f,&hi);
    if(!hi && n>=27 && n<=512*1024)subs.data=((B*(*)(U))imports[32])(n);
    B *s=subs.data;
    U ok=s && ReadFile(f,s,n,&got,0) && got==n;
    CloseHandle(f);
    if(!ok)return;
    U capacity=n/27+1;
    if(capacity>8192)capacity=8192;
    subs.cues=((Cue*(*)(U))imports[32])(capacity*sizeof(Cue));
    if(!subs.cues)return;
    U i=s[0]==239 && s[1]==187 && s[2]==191?3:0;
    while(i<n && subs.count<capacity){
        U a=i,e=endLine(s,n,i),from,to;
        i=e+1;
        if(e-a<27 || !parseTime(s+a,&from))continue;
        a+=12;while(a<e && s[a]==' ')a++;
        if(e-a<15 || s[a]!='-' || s[a+1]!='-' || s[a+2]!='>')continue;
        a+=3;while(a<e && s[a]==' ')a++;
        if(e-a<12 || !parseTime(s+a,&to) || to<=from ||
           (subs.count && from<subs.cues[subs.count-1].start))continue;
        U begin=i,last=i;
        while(i<n){
            e=endLine(s,n,i);
            U z=e;
            while(z>i && (s[z-1]=='\r' || s[z-1]==' ' || s[z-1]=='\t'))z--;
            if(z==i){i=e+1;break;}
            last=z;i=e+1;
        }
        if(last>begin)subs.cues[subs.count++]=(Cue){from,to,begin,last-begin};
    }
    if(!subs.count)return;
    subs.enabled=1;
    struct {int height,width,angle,orientation,weight; B flags[8]; W face[32];}
        spec={-29,0,0,0,700,{0,0,0,1},{0}};
    subs.font=CreateFontIndirectW(&spec);
}
static void decodeCue(const Cue *c){
    const B *p=subs.data+c->at;
    U j=0;
    for(U i=0;i<c->len && j<382;){
        U ch=p[i++];
        if(ch=='\r' || !ch)continue;
        if(ch=='<'){
            U k=i;
            while(k<c->len && k-i<50 && p[k]!='>')k++;
            if(k<c->len && p[k]=='>'){i=k+1;continue;}
        }
        if(ch>=128){
            U n=ch<194?0:ch<224?1:ch<240?2:ch<=244?3:0;
            ch=n?ch&(63>>n):0xfffd;
            for(U k=0;k<n;k++){
                if(i==c->len || (p[i]&192)!=128){ch=0xfffd;break;}
                ch=(ch<<6)|(p[i++]&63);
            }
            if((n==2 && ch<2048) || (n==3 && ch<65536) || ch>0x10ffff ||
               (ch>=0xd800 && ch<=0xdfff))ch=0xfffd;
            if(ch>65535){
                ch-=65536;subs.line[j++]=0xd800+(ch>>10);ch=0xdc00+(ch&1023);
            }
        }
        subs.line[j++]=(W)ch;
    }
    subs.line[j]=0;
}
static void subtitles(U dc,U ms,U controls,const U *area){
    if(!subs.enabled)return;
    U lo=0,hi=subs.count;
    while(lo<hi){
        U mid=(lo+hi)/2;
        if(subs.cues[mid].start<=ms)lo=mid+1;else hi=mid;
    }
    if(!lo || ms>=subs.cues[lo-1].end)return;
    if(subs.last!=lo){decodeCue(subs.cues+lo-1);subs.last=lo;subs.height=0;}
    int bottom=controls && area[3]>315?315:(int)area[3]-10;
    if(bottom<(int)area[1]+32 || area[2]-area[0]<64)return;
    U old=subs.font?SelectObject(dc,subs.font):0;
    U mode=SetBkMode(dc,1),color=SetTextColor(dc,0);
    int l=area[0]+12,r=area[2]-12,measure[]={l,0,r,0};
    U style=1|0x10|0x800; /* centred, word wrap, literal ampersands */
    if(!subs.height){
        DrawTextW(dc,subs.line,-1,measure,style|0x400);
        subs.height=measure[3];
    }
    int h=subs.height;
    if(h<1 || h>108)h=96;
    int top=bottom-h;
    if(top<(int)area[1]+2)top=area[1]+2;
    for(U i=0;i<5;i++){
        int dx=i==0?-2:i==1?2:0,dy=i==2?-2:i==3?2:0;
        int rect[]={l+dx,top+dy,r+dx,bottom+dy};
        if(i==4)SetTextColor(dc,0xffffff);
        DrawTextW(dc,subs.line,-1,rect,style);
    }
    SetTextColor(dc,color);SetBkMode(dc,mode);
    if(old)SelectObject(dc,old);
}
