// SPDX-License-Identifier: BSD-2-Clause
// Freestanding AArch64 UEFI application. Offsets per UEFI 2.x, 64-bit ABI.
typedef unsigned long long u64;
typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;
typedef void *handle;
typedef struct { u32 a; u16 b,c; u8 d[8]; } guid;
typedef struct con {
    void *reset;
    u64 (*write)(struct con *, const u16 *);
} con;
typedef struct {
    u8 hdr[24];
    void *raise, *restore;
    u64 (*pages)(u32,u32,u64,u64 *);
    void *rest[18];
    u64 (*install)(guid *,void *);
    u64 (*load)(u8,handle,void *,void *,u64,handle *);
    u64 (*start)(handle,u64 *,u16 **);
    void *misc[4];
    u64 (*stall)(u64);
    u64 (*watchdog)(u64,u64,u64,u16 *);
    void *more[7];
    u64 (*locate)(guid *,void *,void **);
} boot;
typedef struct {
    u8 head[64];
    con *out;
    void *errhandle, *err, *runtime;
    boot *bs;
    u64 count;
    struct {guid id; void *table;} *tables;
} system_table;
#define offset __builtin_offsetof
_Static_assert(offset(boot,install)==192 && offset(boot,load)==200 &&
               offset(boot,start)==208 && offset(boot,watchdog)==256 &&
               offset(system_table,bs)==96 && offset(system_table,out)==64, "ABI");
extern u8 image[], image_end[], tree[], tree_end[];
static guid fdt={0xb1b621d5,0xf19c,0x41a5,{0x83,0x0b,0xd9,0x15,0x2c,0x69,0xaa,0xe0}};
static void status(con *c, u64 r) {
    u16 msg[]=L"0x0000000000000000\r\n";
    for (int i=17;i>=2;--i,r>>=4) msg[i]=L"0123456789ABCDEF"[r&15];
    c->write(c,msg);
}
_Static_assert(offset(boot,stall)==248 && offset(boot,locate)==320, "GOP ABI");
u64 entry(handle parent, system_table *s) {
    con *c=s->out;
    boot *b=s->bs;
    u64 n=(u64)tree_end-(u64)tree, len=(u64)image_end-(u64)image, addr=0;
    handle h=0;
    void *previous=0;
    c->write(c,L"\r\nMETROID 1/3 - EFI loader\r\n");
    b->watchdog(0,0,0,0);
    if (n<40 || n>0x200000 || *(u32 *)tree!=0xedfe0dd0 ||
        __builtin_bswap32(*(u32 *)(tree+4))!=n ||
        len<64 || *(u32 *)(image+56)!=0x644d5241 || *(u16 *)image!=0x5a4d)
        return 0x8000000000000001ULL;
    for (u64 i=0;i<s->count;i++) {
        unsigned j=0;
        while (j<16 && ((u8 *)&s->tables[i].id)[j]==((u8 *)&fdt)[j]) j++;
        if (j==16) previous=s->tables[i].table;
    }
    u64 r=b->pages(0,9,(n+4095)/4096,&addr); // AllocateAnyPages, EfiACPIReclaimMemory
    if (r) { status(c,r); return r; }
    for (u64 i=0;i<n;++i) ((volatile u8 *)addr)[i]=tree[i];
    r=b->install(&fdt,(void *)addr);
    if (r) { status(c,r); return r; }
    c->write(c,L"METROID 2/3 - FDT installed, loading Image\r\n");
    r=b->load(0,parent,0,image,len,&h);
    if (!r) {
        c->write(c,L"METROID 3/3 - starting Linux EFI stub\r\n");
        r=b->start(h,0,0);
    }
    c->write(c,L"Linux returned: ");
    status(c,r);
    b->install(&fdt,previous);
    return r;
}
