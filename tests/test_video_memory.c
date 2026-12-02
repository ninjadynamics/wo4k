/* video_memory.c: the limit is where it is looked for in the ddraw.dll that is shipped, and only there. */
#include "../src/runtime/video_memory.c"
static void test_video_memory(void) {
    HANDLE f=CreateFileW(L"runtime/ddraw.dll",GENERIC_READ,FILE_SHARE_READ,0,OPEN_EXISTING,0,0);
    if(f==INVALID_HANDLE_VALUE)f=CreateFileW(L"../../../runtime/ddraw.dll",GENERIC_READ,FILE_SHARE_READ,0,OPEN_EXISTING,0,0); /* (the GPU run is in its own folder) */
    DWORD size=f==INVALID_HANDLE_VALUE?0:8u<<20,read=0;
    if(!size)ExitProcess(695);
    BYTE *file=VirtualAlloc(0,size,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    if(!file)ExitProcess(695);
    if(!ReadFile(f,file,size,&read,0) || read<4096 || read==size)ExitProcess(695);
    CloseHandle(f);
    const IMAGE_NT_HEADERS32 *nt=(const IMAGE_NT_HEADERS32 *)(file+((const IMAGE_DOS_HEADER *)file)->e_lfanew);
    const IMAGE_SECTION_HEADER *s=(const IMAGE_SECTION_HEADER *)((const BYTE *)&nt->OptionalHeader+nt->FileHeader.SizeOfOptionalHeader);
    BYTE *image=VirtualAlloc(0,nt->OptionalHeader.SizeOfImage,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    if(!image)ExitProcess(695);
    copy(image,file,nt->OptionalHeader.SizeOfHeaders);
    for(UINT i=0;i<nt->FileHeader.NumberOfSections;++i)copy(image+s[i].VirtualAddress,file+s[i].PointerToRawData,s[i].SizeOfRawData);
    UINT found=0;
    for(UINT i=0;i+sizeof(video_cap_code)<=nt->OptionalHeader.SizeOfImage;++i)if(image[i]==video_cap_code[0] && video_memory_is(image+i))++found;
    if(found!=1)ExitProcess(696);
    BYTE *at=image+VIDEO_CAP_RVA,was[sizeof(video_cap_code)];
    copy(was,at,sizeof(was));
    if(!video_memory_lift(image))ExitProcess(697);
    for(UINT i=0;i<sizeof(was);++i){ /* those two numbers, and nothing else */
        UINT of=i>=VIDEO_CAP_COMPARED && i<VIDEO_CAP_COMPARED+4?VIDEO_CAP_COMPARED:(i>=VIDEO_CAP_TAKEN && i<VIDEO_CAP_TAKEN+4?VIDEO_CAP_TAKEN:sizeof(was));
        if(of==sizeof(was)?at[i]!=was[i]:at[i]!=(BYTE)(VIDEO_CAP>>((i-of)*8)))ExitProcess(698);
    }
    if(*(const DWORD *)(was+VIDEO_CAP_COMPARED)!=VIDEO_CAP_OWN || *(const DWORD *)(was+VIDEO_CAP_TAKEN)!=VIDEO_CAP_OWN)ExitProcess(698);
    /* Once; nothing that is not it; nothing at all. */
    if(video_memory_lift(image) || video_memory_lift(0))ExitProcess(699);
    copy(at,was,sizeof(was));at[20]^=1;if(video_memory_lift(image) || *(const DWORD *)(at+VIDEO_CAP_TAKEN)!=VIDEO_CAP_OWN)ExitProcess(699);
    /* early_submit.c: that function is there as well, there alone, and its list of devices. */
    found=0;
    for(UINT i=0;i+sizeof(submit_code)<=nt->OptionalHeader.SizeOfImage;++i)if(image[i]==submit_code[0] && submit_is(image+i))++found;
    if(found!=1 || !submit_find(image) || submit_at!=image+SUBMIT_RVA)ExitProcess(775);
    DWORD list=*(const DWORD *)(image+SUBMIT_RVA+SUBMIT_MAP);
    if(list<=nt->OptionalHeader.ImageBase || list+8>nt->OptionalHeader.ImageBase+nt->OptionalHeader.SizeOfImage || list&3)ExitProcess(775);
    static DWORD entry[5]={0,0,0,0,0x1234},head[1],map[2];
    head[0]=(DWORD)(UINT_PTR)entry;map[0]=(DWORD)(UINT_PTR)head;map[1]=1;
    *(DWORD *)(image+SUBMIT_RVA+SUBMIT_MAP)=(DWORD)(UINT_PTR)map; /* (elsewhere, and still it) */
    if(!submit_find(image) || submit_device(submit_at)!=(HANDLE)(UINT_PTR)0x1234)ExitProcess(776);
    map[1]=2;if(submit_device(submit_at))ExitProcess(776);map[1]=0;if(submit_device(submit_at))ExitProcess(776);
    image[SUBMIT_RVA+SUBMIT_MAP-1]^=1;if(submit_find(image) || submit_at)ExitProcess(777);image[SUBMIT_RVA+SUBMIT_MAP-1]^=1;
    if(submit_find(0))ExitProcess(777);
    image[0]=0;if(video_memory_lift(image) || submit_find(image))ExitProcess(699);
    VirtualFree(image,0,MEM_RELEASE);VirtualFree(file,0,MEM_RELEASE);
    /* page_warm.c: each once, those that are there still. */
    static BYTE buffer[512];UINT was_pages=warm_pages,was_cold=warm_cold,point;const DWORD two[2]={71,72};
    warm_made(0x70000001);warm_made(0x70000002);warm_made(0x70000003);warm_gone(0x70000002);warm_gone(0x7000000f);
    if(warm_pages!=was_pages+2 || warm_cold!=was_cold+2)ExitProcess(778);
    for(UINT i=0;i<warm_pages;++i)if(warm_page[i].handle==0x70000001){warm_page[i].warm=TRUE;--warm_cold;}
    warm_made(0x70000001);if(warm_pages!=was_pages+2 || warm_cold!=was_cold+2)ExitProcess(778); /* anew */
    warm_gone(0x70000001);warm_gone(0x70000003);if(warm_pages!=was_pages || warm_cold!=was_cold)ExitProcess(778);
    UINT length=warm_make(buffer,two,2,&point),triangles=0;DWORD page=0;
    if(point!=96 || length!=96+20+2*24+4 || buffer[point]!=9 || *(DWORD *)(buffer+length-4)!=11)ExitProcess(779);
    for(const BYTE *p=buffer+point;p[0]!=11;p+=4+p[1]*(UINT)*(const WORD *)(p+2)){
        if(p[0]==8)page=*(const DWORD *)(p+8);
        if(p[0]==3 && (page!=two[triangles++] || *(const WORD *)(p+4)>2))ExitProcess(779);
    }
    if(triangles!=2)ExitProcess(779);
}
