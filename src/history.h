/* Local bookmarks. A torn write can only invalidate the newer copy. */
#define WriteFile ((U(*)(U,const void*,U,U*,U))imports[45])
#define GetFileTime ((U(*)(U,U*,U*,U*))imports[46])
#define FlushFileBuffers ((U(*)(U))imports[47])

typedef struct {U name,size,lo,hi,length,pos;} Mark;
typedef struct {U magic,seq; Mark records[100]; U check;} History;
static History history;
static Mark current;
static U savedPos,canSave;
static const W *const slots[]={L"\\Storage Card3\\SnurkPlayer-0.dat",
                               L"\\Storage Card3\\SnurkPlayer-1.dat"};

static U fingerprint(const void *p,U n){
    U h=2166136261u;
    const B *b=p;
    while(n--)h=(h^*b++)*16777619u;
    return h;
}
static U checkHistory(History *h){return fingerprint(h,sizeof(*h)-sizeof(U));}
static U findMark(void){
    for(U i=0;i<100;i++){
        Mark *m=history.records+i;
        if(m->name==current.name && m->size==current.size && m->length==current.length &&
           m->lo==current.lo && m->hi==current.hi)return i;
    }
    return 100;
}
static U usable(U pos){
    return pos>=15000 && (unsigned long long)pos*100<(unsigned long long)current.length*95;
}
static U loadHistory(const W *path,U bytes,U length){
    if(length<15790)return 0;
    U time[2],n=0;
    if(!GetFileTime(file,0,0,time))return 0;
    if(*path=='\\')path++;
    while(path[n])n++;
    current=(Mark){fingerprint(path,n*2)^(U)(fileBytes>>32),bytes,time[0],time[1],length,0};
    canSave=1;
    for(U i=0;i<2;i++){
        U f=CreateFileW(slots[i],0x80000000u,1,0,3,0x80,0);
        if(f==~0u){
            U e=GetLastError();
            if(e!=2 && e!=3)canSave=0;
            continue;
        }
        History h;
        U got=0;
        U ok=ReadFile(f,(B*)&h,sizeof(h),&got,0);
        CloseHandle(f);
        if(!ok){canSave=0;continue;}
        if(got==sizeof(h) && h.magic==0x31504e53 && (h.seq&1)==i &&
           h.check==checkHistory(&h) && (!history.magic || (int)(h.seq-history.seq)>0))
            history=h;
    }
    U i=findMark();
    if(i<100 && usable(history.records[i].pos))savedPos=history.records[i].pos;
    return savedPos;
}
static void saveMark(U pos){
    if(!canSave)return;
    if(!usable(pos))pos=0;
    if(pos==savedPos)return;
    U i=findMark();
    History h=history;
    if(pos){
        if(i==100)i=99;
        while(i){h.records[i]=h.records[i-1];i--;}
        current.pos=pos;
        h.records[0]=current;
    }else if(i<100){
        for(;i<99;i++)h.records[i]=h.records[i+1];
        h.records[99]=(Mark){0};
    }
    h.magic=0x31504e53;
    h.seq++;
    h.check=checkHistory(&h);
    U f=CreateFileW(slots[h.seq&1],0x40000000,0,0,2,0x80,0);
    if(f==~0u){canSave=0;return;}
    U written=0;
    U ok=WriteFile(f,&h,sizeof(h),&written,0) && written==sizeof(h) && FlushFileBuffers(f);
    CloseHandle(f);
    if(ok){history=h;savedPos=pos;}
    else canSave=0;
}
