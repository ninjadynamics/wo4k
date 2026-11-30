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
    image[0]=0;if(video_memory_lift(image))ExitProcess(699);
    VirtualFree(image,0,MEM_RELEASE);VirtualFree(file,0,MEM_RELEASE);
}
