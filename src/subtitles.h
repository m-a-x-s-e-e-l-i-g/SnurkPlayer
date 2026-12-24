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
    U count,enabled,font,last,tracks,index,painted,top,bottom;
    char tag[8][9];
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
/* CE WIN32_FIND_DATA has a 40-byte prefix, including the object ID.
   Only suffixes from the same directory and exact movie stem are accepted. */
#define FindFirstFileW ((U(*)(const W*,void*))imports[66])
#define FindNextFileW ((U(*)(U,void*))imports[67])
#define FindClose ((U(*)(U))imports[68])
static W lowerSub(W c){return c>='A' && c<='Z'?c+32:c;}
static void discoverSubs(const W *path){
    struct {U attr,time[6],high,low,oid;W name[264];} item;
    W mask[260];U n=0,base=0;
    while(path[n] && n<259){
        mask[n]=path[n];if(path[n]=='\\')base=n+1;n++;
    }
    if(n<5 || n+2>=260)return;
    n-=3;
    mask[n]='*';mask[n+1]='.';mask[n+2]='s';mask[n+3]='r';mask[n+4]='t';mask[n+5]=0;
    U handle=FindFirstFileW(mask,&item);
    if(handle==~0u)return;
    U stem=n-base;
    for(U tries=0;tries<128 && subs.tracks<8;tries++){
        if(tries && !FindNextFileW(handle,&item))break;
        if((item.attr&16) || item.high || item.low>512*1024 || item.low<27)continue;
        U i=0;
        while(i<stem && lowerSub(item.name[i])==lowerSub(path[base+i]))i++;
        if(i!=stem)continue;
        W *tag=item.name+stem;
        U k=0;
        while(k<8 && tag[k] && tag[k]!='.'){
            W c=lowerSub(tag[k]);
            if(!((c>='a' && c<='z') || (k>=2 && (c=='-' || (c>='0' && c<='9')))))break;
            k++;
        }
        if(k<2 || n+k+4>=260 || tag[k]!='.' || lowerSub(tag[k+1])!='s' ||
           lowerSub(tag[k+2])!='r' || lowerSub(tag[k+3])!='t' || tag[k+4])continue;
        char *out=subs.tag[subs.tracks++];
        for(i=0;i<k;i++)out[i]=(char)tag[i];
        out[k]=0;
    }
    FindClose(handle);
}
static U readSub(const W *path,U index){
    W name[260];U n=0;
    while(path[n]){name[n]=path[n];n++;}
    n-=3;
    if(subs.tag[index][0]){
        for(U i=0;subs.tag[index][i];i++)name[n++]=subs.tag[index][i];
        name[n++]='.';
    }
    name[n++]='s';name[n++]='r';name[n++]='t';name[n]=0;
    U f=CreateFileW(name,0x80000000u,1,0,3,0x80,0);
    if(f==~0u)return 0;
    U hi=0,got=0;
    n=GetFileSize(f,&hi);
    if(!hi && n>=27 && n<=512*1024)subs.data=((B*(*)(U))imports[32])(n);
    B *s=subs.data;
    U ok=s && ReadFile(f,s,n,&got,0) && got==n;
    CloseHandle(f);
    if(!ok)return 0;
    U capacity=n/27+1;
    if(capacity>8192)capacity=8192;
    subs.cues=((Cue*(*)(U))imports[32])(capacity*sizeof(Cue));
    if(!subs.cues)return 0;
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
    return subs.count>0;
}
static void freeSubs(void){
    if(subs.cues)((void(*)(void*))imports[33])(subs.cues);
    if(subs.data)((void(*)(void*))imports[33])(subs.data);
    subs.data=0;subs.cues=0;subs.count=subs.enabled=subs.last=subs.painted=0;
}
/* Only the current file occupies memory. Skip missing or invalid tracks. */
static void selectSub(const W *path,U index){
    freeSubs();
    for(;index<subs.tracks;index++){
        if(readSub(path,index)){
            subs.index=index;subs.enabled=1;return;
        }
        freeSubs();
    }
}
static void loadSubs(const W *path){
    subs.tracks=1; /* plain .srt first, even on filesystems without wildcards */
    discoverSubs(path);
    selectSub(path,0);
    if(!subs.enabled){subs.tracks=0;return;}
    if(subs.index){
        for(U i=subs.index;i<subs.tracks;i++)
            for(U j=0;j<9;j++)subs.tag[i-subs.index][j]=subs.tag[i][j];
        subs.tracks-=subs.index;subs.index=0;
    }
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
/* Reserve the caption band while the cue is visible. Video must never
   erase the text before we paint the next frame. */
static U captionTop(U dc,U ms,U controls,const U *area){
    U bottom=controls && area[3]>320?320:area[3];
    if(!subs.enabled || bottom<area[1]+48 || area[2]-area[0]<64)return bottom;
    U lo=0,hi=subs.count;
    while(lo<hi){
        U mid=(lo+hi)/2;
        if(subs.cues[mid].start<=ms)lo=mid+1;else hi=mid;
    }
    if(!lo)return bottom;
    /* Bridge tiny authoring gaps so the picture does not flash through
       the band for a single frame between consecutive lines. */
    U end=subs.cues[lo-1].end;
    if(ms>=end && (lo==subs.count || subs.cues[lo].start-end>120))return bottom;
    if(subs.last!=lo){
        decodeCue(subs.cues+lo-1);subs.last=lo;
        U old=subs.font?SelectObject(dc,subs.font):0;
        int measure[]={area[0]+12,0,area[2]-12,0};
        DrawTextW(dc,subs.line,-1,measure,1|0x10|0x800|0x400);
        if(old)SelectObject(dc,old);
        subs.height=measure[3];
        if(subs.height<1 || subs.height>108)subs.height=96;
    }
    U h=subs.height+12;
    return h+area[1]<bottom?bottom-h:area[1]+2;
}
static void paintCaption(U dc,const U *area,U top,U bottom,U refresh){
    if(top==bottom){subs.top=top;subs.bottom=bottom;subs.painted=0;return;}
    if(!refresh && subs.painted==subs.last && subs.top==top && subs.bottom==bottom)return;
    subs.top=top;subs.bottom=bottom;
    U old=subs.font?SelectObject(dc,subs.font):0;
    U mode=SetBkMode(dc,1),color=SetTextColor(dc,0xffffff);
    int rect[]={area[0]+12,top+6,area[2]-12,bottom-2};
    U cleared=((U(*)(U,U,U,U,U,U))imports[50])(dc,area[0],top,area[2]-area[0],bottom-top,0x42);
    int drawn=DrawTextW(dc,subs.line,-1,rect,1|0x10|0x800);
    subs.painted=cleared && drawn?subs.last:0;
    SetTextColor(dc,color);SetBkMode(dc,mode);
    if(old)SelectObject(dc,old);
}
