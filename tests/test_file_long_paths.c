/* Issue #24 and the EU support case: game files past 260 characters (a deep port folder plus the
 * combined game + update view plus Decima's ~130-character lump names) open, stat and list, and a
 * game file that is missing or cannot be read is named with the file on disk and, for a copy that
 * is not the US 01.81 one, with the sentence that says so. */
#include "../src/runtime_file.c"
#include <assert.h>
static int32_t guest_errno;
int32_t *runtime_errno(void) { return &guest_errno; }
int32_t runtime_guest_errno(int e) { return e; }
/* The game's Options menu files and the Botzone autostart are not part of this test. */
int runtime_owl_menu_redirect(const char *guest,char *host,size_t size) { (void)guest; (void)host; (void)size; return 0; }
void runtime_owl_menu_opened(const char *guest) { (void)guest; }
void runtime_botzone_auto_level(const char *guest) { (void)guest; }
uintptr_t runtime_lookup(const RuntimeExport *table,size_t n,const char *name) {
    for (size_t i=0;i<n;++i) if (!strcmp(table[i].name,name)) return (uintptr_t)table[i].function;
    return 0;
}
static char *read_all(const char *path) {
    FILE *f=fopen(path,"rb"); assert(f);
    static char text[65536];
    size_t n=fread(text,1,sizeof(text)-1,f); text[n]=0;
    fclose(f);
    return text;
}
#ifdef _WIN32
/* Folders and files made through \\?\ paths, as a dump extracted by a long-path-aware tool. */
static void make_dir(const char *path) {
    wchar_t wide[2100]; assert(long_wide_path(path,wide,2100) || MultiByteToWideChar(CP_ACP,0,path,-1,wide,2100));
    assert(CreateDirectoryW(wide,NULL) || GetLastError()==ERROR_ALREADY_EXISTS);
}
static void make_file(const char *path,const char *text) {
    wchar_t wide[2100]; assert(long_wide_path(path,wide,2100));
    HANDLE h=CreateFileW(wide,GENERIC_WRITE,0,NULL,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
    assert(h!=INVALID_HANDLE_VALUE);
    DWORD done=0; assert(WriteFile(h,text,(DWORD)strlen(text),&done,NULL) && done==strlen(text));
    CloseHandle(h);
}
#else
static void make_dir(const char *path) { assert(!mkdir(path,0755) || errno==EEXIST); }
static void make_file(const char *path,const char *text) {
    FILE *f=fopen(path,"wb"); assert(f); assert(fputs(text,f)>=0); assert(!fclose(f));
}
#endif
/* The test's folder, past 260 characters: removed through \\?\ paths (Windows) or rm -rf. */
static void remove_tree(const char *path) {
#ifdef _WIN32
    wchar_t wide[2100], pattern[2100];
    if (!MultiByteToWideChar(CP_ACP,0,path,-1,wide,2100)) return;
    for (wchar_t *c=wide;*c;++c) if (*c==L'/') *c=L'\\';
    swprintf(pattern,2100,L"\\\\?\\%ls\\*",wide);
    WIN32_FIND_DATAW data;
    HANDLE find=FindFirstFileW(pattern,&data);
    if (find!=INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(data.cFileName,L".") || !wcscmp(data.cFileName,L"..")) continue;
            char child[2100];
            snprintf(child,sizeof(child),"%s\\%ls",path,data.cFileName);
            wchar_t long_child[2100];
            swprintf(long_child,2100,L"\\\\?\\%ls\\%ls",wide,data.cFileName);
            if (data.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY) remove_tree(child);
            else DeleteFileW(long_child);
        } while (FindNextFileW(find,&data));
        FindClose(find);
    }
    swprintf(pattern,2100,L"\\\\?\\%ls",wide);
    RemoveDirectoryW(pattern);
#else
    char command[1200]; snprintf(command,sizeof(command),"rm -rf '%s'",path);
    if (system(command)) {}
#endif
}
int main(void) {
    char root[]="out/gow3-long-paths-XXXXXX";
    assert(mkdtemp(root));
    char full[600];
#ifdef _WIN32
    assert(_fullpath(full,root,sizeof(full)));
#else
    /* realpath() needs a PATH_MAX buffer (glibc's fortify aborts on full[600]): let it allocate. */
    char *resolved=realpath(root,NULL);
    assert(resolved && strlen(resolved)<sizeof(full));
    strcpy(full,resolved);
    free(resolved);
#endif
    /* <root>/<100 x a>/<60 x b>/game/localcachepink/lumps/<130-character name>: past 300 characters. */
    /* Sized for the longest path GCC's -Wformat-truncation computes from full[600] (Linux -Werror). */
    char game[800],lumps[900],lump[1100],user[700],part[128];
    memset(part,'a',100); part[100]=0;
    snprintf(game,sizeof(game),"%s/%s",full,part); make_dir(game);
    memset(part,'b',60); part[60]=0;
    size_t used=strlen(game);
    snprintf(game+used,sizeof(game)-used,"/%s",part); make_dir(game);
    strcat(game,"/game"); make_dir(game);
    snprintf(lumps,sizeof(lumps),"%s/localcachepink",game); make_dir(lumps);
    strcat(lumps,"/lumps"); make_dir(lumps);
    const char *name="assets_description.defaultsp_defaultsp_speech.core.patch.with.a.name.as.long.as.decima.gives"
                     "_them_in_the_01.81_release.core";
    snprintf(lump,sizeof(lump),"%s/%s",lumps,name);
    make_file(lump,"lump data");
    assert(strlen(lump)>300);
    snprintf(user,sizeof(user),"%s/user",full);
    /* The runtime's messages go to a file for the checks below. */
    char log[700]; snprintf(log,sizeof(log),"%s/log.txt",full);
    fflush(stdout);
    int saved_stdout=dup(1); assert(saved_stdout>=0);
    assert(freopen(log,"wb",stdout)); /* "\n" as written, for the checks */
    setvbuf(stdout,NULL,_IONBF,0);
    putenv("GOW3_GAME_TITLE_ID=CUSA00002");
    putenv("GOW3_GAME_EBOOT_SHA256=1234abcd00000000000000000000000000000000000000000000000000000000");
    runtime_file_configure(game,user);

    /* open, read, fstat and stat past 260 characters */
    char guest[400]; snprintf(guest,sizeof(guest),"/app0/localcachepink/lumps/%s",name);
    int fd=(int)do_open(guest,0,0); assert(fd>=3);
    char content[16]={0}; assert(do_read(fd,content,9)==9 && !strcmp(content,"lump data"));
    GuestStat info; assert(!do_fstat(fd,&info) && info.size==9);
    assert(!do_close(fd));
    assert(!do_stat(guest,&info) && info.size==9);
    /* the folder past 260 characters lists its file (MinGW's opendir cannot) */
    int dir=(int)do_open("/app0/localcachepink/lumps",0x20000,0); assert(dir>=3);
    const Listing *listing=files[dir].dir; assert(listing);
    int found=0;
    for (size_t i=0;i<listing->count;++i)
        if (!strcmp(listing->names+listing->offsets[i],name)) { found=1; assert(listing->types[i]==8); }
    assert(found);
    assert(!do_close(dir));
    int64_t bytes=0; assert(!runtime_file_host_size(lump,&bytes) && bytes==9);

    /* a missing game file: the guest path, the file on disk and (once) which copy this is */
    assert(do_open("/app0/localcachepink/lumps/missing.core",0,0)==-ENOENT);
    assert(do_open("/app0/localcachepink/lumps/missing.core",0,0)==-ENOENT);
    assert(do_open("/app0/localcachepink/lumps/other.core",0,0)==-ENOENT);
    assert(runtime_file_host_size("/no/such/file",&bytes)==-1);
#ifdef _WIN32
    /* a game file Windows refuses for another reason ("?" is not allowed in a name: EINVAL, the
     * "[Errno 22]" of issue #24) is named too */
    assert(do_open("/app0/bad?name.core",0,0)==-EINVAL);
#endif
    fflush(stdout);
    const char *text=read_all(log);
    char expect[1200];
    snprintf(expect,sizeof(expect),"Runtime: open(/app0/localcachepink/lumps/missing.core) -> not found: %s/localcachepink/lumps/missing.core\n",game);
    assert(strstr(text,expect));
    assert(strstr(strstr(text,expect)+1,"missing.core -> not found")==NULL); /* once per file */
    assert(strstr(text,"/app0/localcachepink/lumps/other.core) -> not found"));
    const char *version="Runtime: game version: this build is for the US 01.81 version (CUSA00190); the EU version "
                        "CUSA00002 is not confirmed (this copy: CUSA00002, eboot.bin 1234abcd)\n";
    const char *first=strstr(text,version); assert(first);
    assert(!strstr(first+1,version)); /* said once */
#ifdef _WIN32
    assert(strstr(text,"Runtime: open(/app0/bad?name.core) -> cannot be read: "));
    assert(strstr(text,"/bad?name.core (Invalid argument, Windows error "));
#endif
    const char *note=runtime_game_version_note(), *said=version+strlen("Runtime: game version: ");
    assert(strlen(note)+1==strlen(said) && !strncmp(note,said,strlen(note)));
    fflush(stdout);
    assert(dup2(saved_stdout,1)!=-1); /* Windows returns 0, POSIX the new descriptor (1) */
    remove_tree(full);
    printf("PASS: game files past 260 characters, and missing ones named with the copy's version\n");
    return 0;
}
