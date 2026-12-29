#include "fat16.h"
#include "ahci.h"
#include "unicode_fold.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

static u8 sector[512] __attribute__((aligned(16)));
static zx_u64 partition_lba;
static u16 reserved_sectors, root_entries, sectors_per_fat;
static u8 sectors_per_cluster, fat_count;
static zx_u32 root_lba, root_sectors, data_lba;
static zx_u32 data_clusters;
static u8 fat_cache[512];
static unsigned int fat_cache_disk = ~0u;
static zx_u32 fat_cache_sector;
static int ready;
static unsigned int active_disk;
typedef struct {
    zx_u64 partition_lba;
    u16 reserved_sectors, root_entries, sectors_per_fat;
    u8 sectors_per_cluster, fat_count;
    zx_u32 root_lba, root_sectors, data_lba;
    zx_u32 data_clusters;
    int ready;
} volume_state;
static volume_state volumes[3];
static unsigned int mounted_mask;
static void debug_write(const char *text) {
    while (*text) { u8 c = (u8)*text++; __asm__ __volatile__("outb %0, $0xe9" : : "a"(c)); }
}

static u16 get16(const u8 *p) { return (u16)(p[0] | ((u16)p[1] << 8)); }
static u32 get32(const u8 *p) { return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24); }
static int read_relative(zx_u64 sector_number, void *buffer) {
    return ahci_read_sector_on(active_disk, partition_lba + sector_number, buffer);
}
static int read_gpt_partition(unsigned int disk) {
    static const u8 efi_guid[16] = {0x28,0x73,0x2a,0xc1,0x1f,0xf8,0xd2,0x11,
                                    0xba,0x4b,0x00,0xa0,0xc9,0x3e,0xc9,0x3b};
    if (!ahci_read_sector_on(disk, 1, sector)) { debug_write("FAT: GPT header read failed\r\n"); return 0; }
    if (get32(sector) != 0x20494645u || get32(sector + 4) != 0x54524150u) {
        debug_write("FAT: GPT header signature invalid\r\n"); return 0;
    }
    zx_u64 entries_lba = get32(sector + 72) | ((zx_u64)get32(sector + 76) << 32);
    u32 count = get32(sector + 80);
    u32 entry_size = get32(sector + 84);
    if (entry_size < 128 || entry_size > 512 || count > 128) return 0;
    u8 entries[512];
    u32 entries_per_sector = 512 / entry_size;
    for (u32 first = 0; first < count; first += entries_per_sector) {
        if (!ahci_read_sector_on(disk, entries_lba + first / entries_per_sector, entries)) return 0;
        for (u32 i = 0; i < entries_per_sector && first + i < count; ++i) {
            u8 *entry = entries + i * entry_size;
            u32 nonzero = 0;
            for (u32 b = 0; b < 16; ++b) nonzero |= entry[b];
            if (nonzero == 0) continue;
            u32 match = 1;
            for (u32 b = 0; b < 16; ++b) if (entry[b] != efi_guid[b]) match = 0;
            if (match) {
                partition_lba = get32(entry + 32) | ((zx_u64)get32(entry + 36) << 32);
                return 1;
            }
        }
    }
    return 0;
}

static int parse_bpb(void) {
    if (!read_relative(0, sector)) { debug_write("FAT: EFI boot sector read failed\r\n"); return 0; }
    if (get16(sector + 11) != 512) return 0;
    sectors_per_cluster = sector[13];
    reserved_sectors = get16(sector + 14);
    fat_count = sector[16];
    root_entries = get16(sector + 17);
    sectors_per_fat = get16(sector + 22);
    if (sector[510] != 0x55 || sector[511] != 0xaa || sectors_per_cluster == 0 ||
        (sectors_per_cluster & (sectors_per_cluster - 1)) != 0 || reserved_sectors == 0 ||
        fat_count == 0 || sectors_per_fat == 0 || root_entries == 0) return 0;
    root_lba = reserved_sectors + (zx_u32)fat_count * sectors_per_fat;
    root_sectors = ((zx_u32)root_entries * 32 + 511) / 512;
    data_lba = root_lba + root_sectors;
    zx_u32 total_sectors = get16(sector + 19);
    if (total_sectors == 0) total_sectors = get32(sector + 32);
    if (total_sectors <= data_lba) return 0;
    zx_u32 cluster_count = (total_sectors - data_lba) / sectors_per_cluster;
    if (cluster_count < 4085 || cluster_count >= 65525) return 0;
    ready = 1;
    data_clusters = cluster_count;
    return 1;
}

static void save_volume(unsigned int disk) {
    volumes[disk] = (volume_state){partition_lba, reserved_sectors, root_entries,
        sectors_per_fat, sectors_per_cluster, fat_count, root_lba, root_sectors,
        data_lba, data_clusters, ready};
    mounted_mask |= 1u << disk;
}

static void restore_volume(unsigned int disk) {
    volume_state v = volumes[disk];
    partition_lba = v.partition_lba; reserved_sectors = v.reserved_sectors;
    root_entries = v.root_entries; sectors_per_fat = v.sectors_per_fat;
    sectors_per_cluster = v.sectors_per_cluster; fat_count = v.fat_count;
    root_lba = v.root_lba; root_sectors = v.root_sectors; data_lba = v.data_lba;
    data_clusters = v.data_clusters;
    ready = v.ready; active_disk = disk;
}

static int mount_volume(unsigned int disk) {
    if (disk >= 3 || disk >= ahci_disk_count()) return 0;
    if (mounted_mask & (1u << disk)) { restore_volume(disk); return ready; }
    active_disk = disk; ready = 0; partition_lba = 0;
    if (disk == 0) {
        if (!read_gpt_partition(disk)) { debug_write("FAT: EFI GPT partition not found\r\n"); return 0; }
    } else {
        if (!ahci_read_sector_on(disk, 0, sector)) return 0;
        /* Accept a superfloppy BPB, or locate a FAT partition in an MBR. */
        if (get16(sector + 11) != 512) {
            if (sector[510] != 0x55 || sector[511] != 0xaa) return 0;
            int found = 0;
            for (u32 i = 0; i < 4; ++i) {
                const u8 *entry = sector + 446 + i * 16;
                u8 type = entry[4];
                if (type == 0x01 || type == 0x04 || type == 0x06 || type == 0x0b ||
                    type == 0x0c || type == 0x0e) {
                    partition_lba = get32(entry + 8); found = partition_lba != 0; break;
                }
            }
            if (!found) return 0;
        }
    }
    if (!parse_bpb()) return 0;
    save_volume(disk);
    return 1;
}

/* VFS selects the volume once; nested driver operations use local paths. */
int fat16_select_volume(unsigned int disk) { return mount_volume(disk); }
static int select_path_volume(const char *path, const char **relative) {
    if (!path || path[0] != '/' || !relative || !ready) return 0;
    *relative = path;
    return 1;
}

int fat16_init(void) {
    fat_cache_disk = ~0u;
    mounted_mask = 0; ready = 0;
    return mount_volume(0);
}

int fat16_vdisk_available(void) { return mount_volume(1); }

/* Read-through FAT-sector cache; every FAT mutation invalidates it. */
static int next_cluster(u16 cluster, u16 *next) {
    zx_u32 fat_offset = (zx_u32)cluster * 2;
    zx_u32 fat_sector = reserved_sectors + fat_offset / 512;
    if (fat_sector >= reserved_sectors + sectors_per_fat) return 0;
    if (fat_cache_disk != active_disk || fat_cache_sector != fat_sector) {
        fat_cache_disk = ~0u;
        if (!read_relative(fat_sector, fat_cache)) return 0;
        fat_cache_disk = active_disk; fat_cache_sector = fat_sector;
    }
    *next = get16(fat_cache + fat_offset % 512);
    return 1;
}

typedef struct { int root; u16 cluster; } directory_ref;

static int make_short_name(const char *component, u8 wanted[11]) {
    for (u32 i = 0; i < 11; ++i) wanted[i] = ' ';
    u32 base = 0, ext = 0;
    int in_extension = 0;
    for (u32 i = 0; component[i]; ++i) {
        char ch = component[i];
        if (ch == '.') {
            if (in_extension || base == 0) return 0;
            in_extension = 1;
            continue;
        }
        if (ch == '/' || ch == ' ' || ch < '!' || ch > '~') return 0;
        if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
        if (in_extension) {
            if (ext == 3) return 0;
            wanted[8 + ext++] = (u8)ch;
        } else {
            if (base == 8) return 0;
            wanted[base++] = (u8)ch;
        }
    }
    return base != 0;
}

static char fold_ascii(char c);
static u32 fold_unicode_codepoint(u32 code) __attribute__((unused));

static int utf8_decode_one(const char *text, u32 *index, u32 *code) {
    u8 first = (u8)text[*index];
    if (!first) return 0;
    if (first < 0x80u) { *code = first; *index += 1; return 1; }
    u32 need = first < 0xe0u ? 1u : (first < 0xf0u ? 2u : 3u);
    u32 value = first & (need == 1u ? 0x1fu : (need == 2u ? 0x0fu : 0x07u));
    for (u32 i = 0; i < need; ++i) {
        u8 next = (u8)text[*index + i + 1u];
        if (!next || (next & 0xc0u) != 0x80u) return 0;
        value = (value << 6) | (next & 0x3fu);
    }
    if ((need == 1u && value < 0x80u) ||
        (need == 2u && value < 0x800u) ||
        (need == 3u && value < 0x10000u) ||
        value > 0x10ffffu || (value >= 0xd800u && value <= 0xdfffu)) return 0;
    *code = value;
    *index += need + 1u;
    return 1;
}

/* Historical hand-written fold helper retained for old out-of-tree users.
 * FAT16 lookup itself uses the generated full-Unicode table linked from
 * unicode-fold.c. */
static u32 fold_unicode_codepoint(u32 code) __attribute__((unused));
static u32 fold_unicode_codepoint(u32 code) {
    if (code >= 'A' && code <= 'Z') return code + ('a' - 'A');
    if (code >= 0x300u && code <= 0x36fu) return 0;
    if (code == 0xdfu || code == 0x1e9eu)
        return 0x100000u | ((u32)'s' << 8) | 's';
    if (code == 0xc6u || code == 0xe6u)
        return 0x100000u | ((u32)'a' << 8) | 'e';
    if (code == 0x152u || code == 0x153u)
        return 0x100000u | ((u32)'o' << 8) | 'e';
    if (code == 0x132u || code == 0x133u)
        return 0x100000u | ((u32)'i' << 8) | 'j';
    if (code == 0xdeu || code == 0xfeu)
        return 0x100000u | ((u32)'t' << 8) | 'h';
    /* Common compatibility/case-fold characters that occur in names copied
     * from typographic or scientific text. */
    if (code == 0x17fu) return 's';
    if (code == 0x212au) return 'k';
    if (code == 0x212bu) return 'a';
    if (code == 0x1f4u || code == 0x1f5u) return 'g';
    if (code >= 0xc0u && code <= 0xffu) {
        if (code == 0xd7u || code == 0xf7u) return code;
        if (code >= 0xc0u && code <= 0xc5u) return 'a';
        if (code == 0xc7u) return 'c';
        if (code >= 0xc8u && code <= 0xcbu) return 'e';
        if (code >= 0xccu && code <= 0xcfu) return 'i';
        if (code == 0xd1u) return 'n';
        if (code >= 0xd2u && code <= 0xd6u) return 'o';
        if (code >= 0xd9u && code <= 0xdcu) return 'u';
        if (code == 0xddu || code == 0xffu) return 'y';
        if (code >= 0xe0u && code <= 0xe5u) return 'a';
        if (code == 0xe7u) return 'c';
        if (code >= 0xe8u && code <= 0xebu) return 'e';
        if (code >= 0xecu && code <= 0xefu) return 'i';
        if (code == 0xf1u) return 'n';
        if (code >= 0xf2u && code <= 0xf6u) return 'o';
        if (code >= 0xf9u && code <= 0xfcu) return 'u';
    }
    if (code >= 0x100u && code <= 0x17fu) {
        /* Latin Extended-A, indexed by codepoint. Zero means that the
         * character has no unambiguous ASCII base in this compact table. */
        static const unsigned char latin_extended_a[0x80] = {
            0x61,0x61,0x61,0x61,0x61,0x61,0x63,0x63,
            0x63,0x63,0x63,0x63,0x63,0x63,0x64,0x64,
            0x64,0x64,0x65,0x65,0x65,0x65,0x65,0x65,
            0x65,0x65,0x65,0x65,0x67,0x67,0x67,0x67,
            0x67,0x67,0x67,0x67,0x68,0x68,0x68,0x68,
            0x69,0x69,0x69,0x69,0x69,0x69,0x69,0x69,
            0x69,0x69,0x00,0x00,0x6a,0x6a,0x6b,0x6b,
            0x6b,0x6c,0x6c,0x6c,0x6c,0x6c,0x6c,0x00,
            0x00,0x6c,0x6c,0x6e,0x6e,0x6e,0x6e,0x6e,
            0x6e,0x6e,0x6e,0x6e,0x6f,0x6f,0x6f,0x6f,
            0x6f,0x6f,0x00,0x00,0x72,0x72,0x72,0x72,
            0x72,0x72,0x73,0x73,0x73,0x73,0x73,0x73,
            0x73,0x73,0x74,0x74,0x74,0x74,0x74,0x74,
            0x75,0x75,0x75,0x75,0x75,0x75,0x75,0x75,
            0x75,0x75,0x75,0x75,0x77,0x77,0x79,0x79,
            0x79,0x7a,0x7a,0x7a,0x7a,0x7a,0x7a,0x73
        };
        u32 base = latin_extended_a[code - 0x100u];
        if (base) return base;
    }
    if (code >= 0x180u && code <= 0x24fu) {
        /* Only keep Latin Extended-B characters whose canonical
         * decomposition is one ASCII letter plus combining marks. */
        static const unsigned char latin_extended_b[] = {
            0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
            0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
            'o','o',0,0,0,0,0,0,0,0,0,0,0,0,0,'u',
            'u',0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
            0,0,0,0,0,0,0,0,0,0,0,0,0,0,'a','a',
            'i','i','o','o','u','u','u','u','u','u','u','u','u','u',0,'a',
            'a','a','a',0,0,0,0,0,'g','g','k','k','o','o','o','o',
            0,0,'j',0,0,0,'g','g',0,0,'n','n','a','a',0,0,
            'a','a','a','a','e','e','e','e','i','i','i','i','o','o','o','o',
            'r','r','r','r','u','u','u','u','s','s','t','t',0,0,'h','h',
            0,0,0,0,0,0,'a','a','e','e','o','o','o','o','o','o',
            'o','o','y','y',0,0,0,0,0,0,0,0,0,0,0,0,
            0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
            0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
            0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
            0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
            0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
            0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
            0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
            0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
            0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
            0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
            0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
            0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
            0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
            0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
        };
        u32 base = latin_extended_b[code - 0x180u];
        if (base) return base;
    }
    if (code >= 0x1e00u && code <= 0x1effu) {
        /* Latin Extended Additional: canonical decompositions to one ASCII
         * base letter plus combining marks. */
        static const unsigned char latin_extended_additional[] = {
            'a','a','b','b','b','b','b','b','c','c','d','d','d','d','d','d',
            'd','d','d','d','e','e','e','e','e','e','e','e','e','e','f','f',
            'g','g','h','h','h','h','h','h','h','h','h','h','i','i','i','i',
            'k','k','k','k','k','k','l','l','l','l','l','l','l','l','m','m',
            'm','m','m','m','n','n','n','n','n','n','n','n','o','o','o','o',
            'o','o','o','o','p','p','p','p','r','r','r','r','r','r','r','r',
            's','s','s','s','s','s','s','s','s','s','t','t','t','t','t','t',
            't','t','u','u','u','u','u','u','u','u','u','u','u','u','v','v',
            'w','w','w','w','w','w','w','w','x','x','x','x','y','y','y','y',
            'z','z','z','z','z','z','h','t','w','y',0,'s',0,0,0,0,
            'a','a','a','a','a','a','a','a','a','a','a','a','a','a','a','a',
            'a','a','a','a','a','a','a','a','a','a','a','a','a','a','a','a',
            'e','e','e','e','e','e','e','e','e','e','e','e','e','e','e','e',
            'i','i','i','i','o','o','o','o','o','o','o','o','o','o','o','o',
            'o','o','o','o','o','o','o','o','o','o','o','o','o','o','o','o',
            'o','o','o','o','u','u','u','u','u','u','u','u','u','u','u','u',
            'u','u','y','y','y','y','y','y',0,0,0,0,0,0,0,0
        };
        u32 base = latin_extended_additional[code - 0x1e00u];
        if (base) return base;
    }
    if (code >= 0x400u && code <= 0x40fu) return code + 0x50u;
    if (code >= 0x410u && code <= 0x42fu) return code + 0x20u;
    if (code >= 0x430u && code <= 0x44fu) return code;
    if (code >= 0x450u && code <= 0x45fu) return code;
    /* The Cyrillic Extended-A/B blocks use adjacent upper/lower pairs for
     * these ranges. Keep the mapping explicit by range; nearby code points
     * outside the pairs have different Unicode semantics. */
    if ((code >= 0x460u && code <= 0x481u) ||
        (code >= 0x48au && code <= 0x4bfu) ||
        (code >= 0x4d0u && code <= 0x4ffu) ||
        (code >= 0x500u && code <= 0x52fu)) {
        if ((code & 1u) == 0) return code + 1u;
        return code;
    }
    /* Fullwidth Latin letters are compatibility forms commonly produced by
     * East Asian input methods. Fold them to the same ASCII codepoints used
     * by ordinary FAT names. */
    if (code >= 0xff21u && code <= 0xff3au)
        return (u32)('a' + (code - 0xff21u));
    if (code >= 0xff41u && code <= 0xff5au)
        return (u32)('a' + (code - 0xff41u));
    /* Greek simple case-folding with tonos/diaeresis reduced to the base
     * letter. FAT names are compared without locale, so this deliberately
     * follows the same accent-insensitive policy as Latin-1 above. */
    if (code >= 0x391u && code <= 0x3a1u) return code + 0x20u;
    if (code >= 0x3a3u && code <= 0x3a9u) return code + 0x20u;
    if (code == 0x3c2u) return 0x3c3u;
    if (code == 0x386u || code == 0x3acu) return 0x3b1u;
    if (code == 0x388u || code == 0x3adu) return 0x3b5u;
    if (code == 0x389u || code == 0x3aeu) return 0x3b7u;
    if (code == 0x38au || code == 0x3afu || code == 0x3cau) return 0x3b9u;
    if (code == 0x38cu || code == 0x3ccu) return 0x3bfu;
    if (code == 0x38eu || code == 0x3b0u || code == 0x3cbu || code == 0x3cdu)
        return 0x3c5u;
    if (code == 0x38fu || code == 0x3ceu) return 0x3c9u;
    if (code == 0x3aau) return 0x3b9u;
    if (code == 0x3abu) return 0x3c5u;
    return code;
}

static u8 lfn_checksum(const u8 short_name[11]) {
    u8 sum = 0;
    for (u32 i = 0; i < 11; ++i)
        sum = (u8)(((sum & 1u) ? 0x80u : 0u) + (sum >> 1) + short_name[i]);
    return sum;
}

static int byte_name_equal(const char *left, const char *right) { u32 i=0; while(left[i]&&right[i]&&left[i]==right[i]) ++i; return left[i]==right[i]; }

static int fold_name_equal(const char *left, const char *right) {
    /* A FAT LFN contains at most 255 UTF-16 code units. NFKD compatibility
     * folds can expand a scalar to several codepoints, so keep a generous
     * bounded workspace and reject pathological input safely. */
    u32 left_fold[1024], right_fold[1024], left_count = 0, right_count = 0;
    for (u32 side = 0; side < 2; ++side) {
        const char *text = side ? right : left;
        u32 *output = side ? right_fold : left_fold;
        u32 *count = side ? &right_count : &left_count;
        u32 at = 0;
        while (text[at]) {
            u32 code = 0;
            if (!utf8_decode_one(text, &at, &code)) return 0;
            u32 folded[32];
            u32 length = zx_unicode_fold(code, folded, 32u);
            if (*count + length > 1023u) return 0;
            for (u32 i = 0; i < length; ++i)
                output[(*count)++] = folded[i];
        }
    }
    if (left_count != right_count) return 0;
    for (u32 i = 0; i < left_count; ++i)
        if (left_fold[i] != right_fold[i]) return 0;
    return 1;
}

/* Copy one FAT long-name slot into a UTF-16 assembly buffer. FAT stores the
 * slots in reverse order, so the ordinal determines the destination offset. */
static void lfn_slot_copy(const u8 entry[32], u16 name[260]) {
    u32 ordinal = entry[0] & 0x1fu;
    if (ordinal == 0 || ordinal > 20) return;
    u32 base = (ordinal - 1u) * 13u;
    const u8 offsets[13] = {1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30};
    for (u32 i = 0; i < 13; ++i) {
        u32 offset = offsets[i];
        u16 code = (u16)(entry[offset] | ((u16)entry[offset + 1] << 8));
        if (code == 0xffffu) continue;
        if (base + i < 259u) name[base + i] = code;
    }
}

/* Convert a completed FAT UTF-16 name to UTF-8. Invalid surrogate sequences
 * are rejected instead of being exposed as a misleading file name. */
static int lfn_utf8_copy(const u16 name[260], char out[1024]) {
    u32 in = 0, pos = 0;
    while (in < 260u && name[in] != 0) {
        u32 code = name[in++];
        if (code >= 0xd800u && code <= 0xdbffu) {
            if (in >= 260u || name[in] < 0xdc00u || name[in] > 0xdfffu) return 0;
            code = 0x10000u + ((code - 0xd800u) << 10) + (name[in++] - 0xdc00u);
        } else if (code >= 0xdc00u && code <= 0xdfffu) {
            return 0;
        }
        if (code < 0x80u) {
            if (pos + 1u >= 1024u) return 0;
            out[pos++] = (char)code;
        } else if (code < 0x800u) {
            if (pos + 2u >= 1024u) return 0;
            out[pos++] = (char)(0xc0u | (code >> 6));
            out[pos++] = (char)(0x80u | (code & 0x3fu));
        } else if (code < 0x10000u) {
            if (pos + 3u >= 1024u) return 0;
            out[pos++] = (char)(0xe0u | (code >> 12));
            out[pos++] = (char)(0x80u | ((code >> 6) & 0x3fu));
            out[pos++] = (char)(0x80u | (code & 0x3fu));
        } else {
            if (pos + 4u >= 1024u) return 0;
            out[pos++] = (char)(0xf0u | (code >> 18));
            out[pos++] = (char)(0x80u | ((code >> 12) & 0x3fu));
            out[pos++] = (char)(0x80u | ((code >> 6) & 0x3fu));
            out[pos++] = (char)(0x80u | (code & 0x3fu));
        }
    }
    if (in == 260u) return 0;
    out[pos] = '\0';
    return 1;
}

static int find_in_directory(directory_ref dir, const char *component,
                              u16 *cluster, int *is_dir, zx_u32 *file_size) {
    u8 wanted[11];
    int short_name = make_short_name(component, wanted);
    u16 long_name_utf16[260];
    char long_name[1024];
    for (u32 i = 0; i < 260u; ++i) long_name_utf16[i] = 0xffffu;
    long_name_utf16[259] = 0;
    long_name[0] = '\0';
    u32 lfn_expected = 0;
    u8 lfn_sum = 0;
    int lfn_valid = 0;
    zx_u32 sectors = dir.root ? root_sectors : sectors_per_cluster;
    u16 current = dir.cluster;
    for (zx_u32 chain = 0; chain < (dir.root ? 1u : 65518u); ++chain) {
        zx_u32 first = dir.root ? root_lba :
            data_lba + (zx_u32)(current - 2) * sectors_per_cluster;
        for (zx_u32 s = 0; s < sectors; ++s) {
            if (!read_relative((zx_u64)first + s, sector)) return -1;
            for (u32 offset = 0; offset < 512; offset += 32) {
                u8 *entry = sector + offset;
                if (entry[0] == 0) return 0;
                if (entry[11] == 0x0f) {
                    u32 ordinal = entry[0] & 0x1fu;
                    if (entry[0] & 0x40u) {
                        for (u32 i = 0; i < 260u; ++i) long_name_utf16[i] = 0xffffu;
                        long_name_utf16[259] = 0;
                        long_name[0] = '\0';
                        lfn_expected = ordinal;
                        lfn_sum = entry[13];
                        lfn_valid = ordinal != 0 && ordinal <= 20;
                    } else if (!lfn_valid || ordinal == 0 || ordinal != lfn_expected - 1u ||
                               entry[13] != lfn_sum) {
                        lfn_valid = 0;
                    }
                    if (lfn_valid) {
                        lfn_slot_copy(entry, long_name_utf16);
                        lfn_expected = ordinal;
                    }
                    continue;
                }
                if (entry[0] == 0xe5 || (entry[11] & 0x08)) {
                    for (u32 i = 0; i < 260u; ++i) long_name_utf16[i] = 0xffffu;
                    long_name_utf16[259] = 0;
                    long_name[0] = '\0';
                    lfn_expected = 0;
                    lfn_valid = 0;
                    continue;
                }
                int equal = 0;
                if (short_name) {
                    equal = 1;
                    for (u32 b = 0; b < 11; ++b) if (entry[b] != wanted[b]) equal = 0;
                }
                if (!equal && lfn_valid && lfn_expected == 1 &&
                    lfn_checksum(entry) == lfn_sum && lfn_utf8_copy(long_name_utf16, long_name))
                    equal = byte_name_equal(long_name, component) || fold_name_equal(long_name, component);
                if (!equal) {
                    for (u32 i = 0; i < 260u; ++i) long_name_utf16[i] = 0xffffu;
                    long_name_utf16[259] = 0;
                    long_name[0] = '\0';
                    lfn_expected = 0;
                    lfn_valid = 0;
                    continue;
                }
                *cluster = get16(entry + 26);
                *is_dir = (entry[11] & 0x10) != 0;
                if (file_size) *file_size = get32(entry + 28);
                return 1;
            }
        }
        if (dir.root) return 0;
        u16 next;
        if (!next_cluster(current, &next)) return -1;
        if (next >= 0xfff8) return 0;
        if (next < 2 || next >= 0xfff0) return -1;
        current = next;
    }
    return -1;
}

static int resolve_directory(const char *path, directory_ref *result) {
    if (!ready || !path || !result) return 0;
    result->root = 1;
    result->cluster = 0;
    u32 i = path[0] == '/' ? 1 : 0;
    while (path[i]) {
        char component[ZX_NAME_MAX];
        u32 length = 0;
        while (path[i] && path[i] != '/') {
            if (length >= sizeof(component) - 1) return 0;
            component[length++] = path[i++];
        }
        while (path[i] == '/') ++i;
        if (length == 0) continue;
        component[length] = '\0';
        if ((length == 1 && component[0] == '.') ||
            (length == 2 && component[0] == '.' && component[1] == '.')) return 0;
        u16 cluster = 0;
        int is_dir = 0;
        int found = find_in_directory(*result, component, &cluster, &is_dir, 0);
        if (found != 1 || !is_dir || cluster < 2) return 0;
        result->root = 0;
        result->cluster = cluster;
    }
    return 1;
}

int fat16_directory_exists(const char *path) {
    const char *relative;
    directory_ref dir;
    return select_path_volume(path, &relative) && resolve_directory(relative, &dir);
}

int fat16_get_space(const char *path, zx_u32 *free_bytes, zx_u32 *total_bytes) {
    const char *relative;
    if (!free_bytes || !total_bytes || !select_path_volume(path, &relative) || !ready)
        return 0;
    (void)relative;
    zx_u32 free_clusters = 0;
    zx_u32 cluster = 2;
    zx_u32 clusters_per_sector = 512 / 2;
    for (zx_u32 fat_sector = 0; cluster < data_clusters + 2; ++fat_sector) {
        if (fat_sector >= sectors_per_fat ||
            !read_relative(reserved_sectors + fat_sector, sector)) return 0;
        zx_u32 sector_limit = (fat_sector + 1) * clusters_per_sector;
        while (cluster < data_clusters + 2 && cluster < sector_limit) {
            if (get16(sector + (cluster % clusters_per_sector) * 2) == 0)
                ++free_clusters;
            ++cluster;
        }
    }
    *free_bytes = free_clusters * (zx_u32)sectors_per_cluster * 512u;
    *total_bytes = data_clusters * (zx_u32)sectors_per_cluster * 512u;
    return 1;
}

static char fold_ascii(char c) {
    return c >= 'a' && c <= 'z' ? (char)(c - 'a' + 'A') : c;
}

static int directory_entry_after(const char *left, unsigned char left_is_dir,
                                 const char *right, unsigned char right_is_dir) {
    if (left_is_dir != right_is_dir) return !left_is_dir;
    for (u32 i = 0; i < 16; ++i) {
        char a = fold_ascii(left[i]), b = fold_ascii(right[i]);
        if (a != b) return a > b;
        if (a == '\0') return 0;
    }
    return 0;
}

static void sort_directory_entries(char *names, unsigned char *is_directory,
                                   zx_u32 *file_sizes, zx_u32 count) {
    char name[16];
    for (zx_u32 i = 1; i < count; ++i) {
        unsigned char is_dir = is_directory[i];
        zx_u32 file_size = file_sizes[i];
        char *current = names + i * 16;
        for (u32 c = 0; c < 16; ++c) name[c] = current[c];
        zx_u32 j = i;
        while (j > 0 && directory_entry_after(names + (j - 1) * 16,
                                               is_directory[j - 1], name, is_dir)) {
            for (u32 c = 0; c < 16; ++c)
                names[j * 16 + c] = names[(j - 1) * 16 + c];
            is_directory[j] = is_directory[j - 1];
            file_sizes[j] = file_sizes[j - 1];
            --j;
        }
        for (u32 c = 0; c < 16; ++c) names[j * 16 + c] = name[c];
        is_directory[j] = is_dir;
        file_sizes[j] = file_size;
    }
}

int fat16_list_directory(const char *path, char *names, unsigned char *is_directory,
                         zx_u32 *file_sizes, zx_u32 max_entries) {
    const char *relative;
    directory_ref dir;
    if (!names || !is_directory || !file_sizes || max_entries == 0 ||
        !select_path_volume(path, &relative) || !resolve_directory(relative, &dir)) return -1;
    zx_u32 count = 0;
    u16 current = dir.cluster;
    for (zx_u32 chain = 0; chain < (dir.root ? 1u : 65518u); ++chain) {
        zx_u32 sectors = dir.root ? root_sectors : sectors_per_cluster;
        zx_u32 first = dir.root ? root_lba :
            data_lba + (zx_u32)(current - 2) * sectors_per_cluster;
        for (zx_u32 s = 0; s < sectors; ++s) {
            if (!read_relative((zx_u64)first + s, sector)) return -1;
            for (u32 offset = 0; offset < 512; offset += 32) {
                u8 *entry = sector + offset;
                if (entry[0] == 0) goto listed;
                if (entry[0] == 0xe5 || entry[11] == 0x0f || (entry[11] & 0x08) ||
                    (entry[0] == '.' && (entry[1] == ' ' || entry[1] == '.'))) continue;
                if (count == max_entries) goto listed;
                char *out = names + count * 16;
                u32 length = 0;
                for (u32 i = 0; i < 8 && entry[i] != ' '; ++i) out[length++] = (char)entry[i];
                if (entry[8] != ' ') {
                    out[length++] = '.';
                    for (u32 i = 8; i < 11 && entry[i] != ' '; ++i) out[length++] = (char)entry[i];
                }
                int is_dir = (entry[11] & 0x10) != 0;
                if (is_dir) out[length++] = '/';
                out[length] = '\0';
                is_directory[count] = (unsigned char)is_dir;
                file_sizes[count] = is_dir ? 0 : get32(entry + 28);
                ++count;
            }
        }
        if (dir.root) goto listed;
        u16 next;
        if (!next_cluster(current, &next)) return -1;
        if (next >= 0xfff8) goto listed;
        if (next < 2 || next >= 0xfff0) return -1;
        current = next;
    }
    return -1;
listed:
    sort_directory_entries(names, is_directory, file_sizes, count);
    return (int)count;
}

static int transfer_fixed_file(u16 first_cluster, zx_u32 file_size,
                               void *buffer, int write);

int fat16_read_app(const char *path, void *buffer, zx_u32 capacity, zx_u32 *size) {
    const char *relative;
    if (!path || !select_path_volume(path, &relative) || !ready || relative[0] != '/' || !buffer || !size) return 0;
    path = relative;
    char parent_path[ZX_PATH_MAX], component[64], lookup_component[64];
    u32 path_length = 0, last_slash = 0;
    while (path[path_length] && path_length < sizeof(parent_path) - 1) {
        if (path[path_length] == '/') last_slash = path_length;
        ++path_length;
    }
    if (path[path_length] || path_length == 0 || last_slash + 1 >= path_length) return 0;
    u32 parent_length = last_slash == 0 ? 1 : last_slash;
    for (u32 i = 0; i < parent_length; ++i) parent_path[i] = path[i];
    parent_path[parent_length] = '\0';
    u32 component_length = path_length - last_slash - 1;
    if (component_length >= sizeof(component)) return 0;
    for (u32 i = 0; i < component_length; ++i) component[i] = path[last_slash + 1 + i];
    component[component_length] = '\0';

    int has_extension = 0;
    for (u32 i = 0; i < component_length; ++i)
        if (component[i] == '.') has_extension = 1;
    if (!has_extension && component_length == 0) return 0;
    for (u32 i = 0; i <= component_length; ++i) lookup_component[i] = component[i];
    if (!has_extension) {
        if (component_length > sizeof(lookup_component) - 5) return 0;
        lookup_component[component_length] = '.';
        lookup_component[component_length + 1] = 'E';
        lookup_component[component_length + 2] = 'L';
        lookup_component[component_length + 3] = 'F';
        lookup_component[component_length + 4] = '\0';
    } else {
        u32 dot = component_length - 1;
        while (dot && component[dot] != '.') --dot;
        if (component_length - dot != 4 || fold_ascii(component[dot]) != '.' ||
            fold_ascii(component[dot + 1]) != 'E' ||
            fold_ascii(component[dot + 2]) != 'L' ||
            fold_ascii(component[dot + 3]) != 'F') return 0;
    }

    directory_ref parent;
    if (!resolve_directory(parent_path, &parent)) return 0;
    u16 file_cluster = 0;
    int is_dir = 0;
    zx_u32 file_size = 0;
    if (find_in_directory(parent, lookup_component, &file_cluster, &is_dir, &file_size) != 1 ||
        is_dir || file_cluster < 2 || file_size == 0 || file_size > capacity) return 0;

    if (!transfer_fixed_file(file_cluster, file_size, buffer, 0)) return 0;
    *size = file_size;
    return 1;
}

static int transfer_fixed_file(u16 first_cluster, zx_u32 file_size, void *buffer, int write) {
    u8 *bytes = (u8 *)buffer;
    zx_u32 copied = 0;
    zx_u32 cluster_bytes = (zx_u32)sectors_per_cluster * 512;
    zx_u32 max_clusters = (file_size + cluster_bytes - 1) / cluster_bytes;
    u16 current = first_cluster;
    for (zx_u32 c = 0; c < max_clusters && copied < file_size; ++c) {
        if (current < 2 || current >= 0xfff0) return 0;
        zx_u32 first_sector = data_lba + (zx_u32)(current - 2) * sectors_per_cluster;
        for (u32 s = 0; s < sectors_per_cluster && copied < file_size; ++s) {
            zx_u32 amount = file_size - copied;
            if (amount > 512) amount = 512;
            zx_u64 relative_sector = first_sector + s;
            if (write) {
                const u8 *source = bytes + copied;
                if (amount < 512) {
                    if (!read_relative(relative_sector, sector)) return 0;
                    for (u32 b = 0; b < amount; ++b) sector[b] = source[b];
                    if (!ahci_write_sector_on(active_disk, partition_lba + relative_sector, sector)) return 0;
                } else if (!ahci_write_sector_on(active_disk, partition_lba + relative_sector, source)) {
                    return 0;
                }
            } else {
                if (!read_relative(relative_sector, sector)) return 0;
                for (u32 b = 0; b < amount; ++b) bytes[copied + b] = sector[b];
            }
            copied += amount;
        }
        if (copied < file_size) {
            u16 next;
            if (!next_cluster(current, &next) || next < 2 || next >= 0xfff8) return 0;
            current = next;
        }
    }
    return copied == file_size;
}

static int find_file_path(const char *path, u16 *cluster, zx_u32 *file_size) {
    const char *relative;
    if (!path || !select_path_volume(path, &relative) || !ready || relative[0] != '/' || !cluster || !file_size) return 0;
    path = relative;
    u32 path_length = 0, last_slash = 0;
    while (path_length < ZX_PATH_MAX && path[path_length]) {
        if (path[path_length] == '/') last_slash = path_length;
        ++path_length;
    }
    if (path[path_length] || path_length == 0 || last_slash + 1 >= path_length) return 0;
    char parent_path[ZX_PATH_MAX], component[ZX_NAME_MAX];
    u32 parent_length = last_slash == 0 ? 1 : last_slash;
    for (u32 i = 0; i < parent_length; ++i) parent_path[i] = path[i];
    parent_path[parent_length] = '\0';
    u32 component_length = path_length - last_slash - 1;
    if (component_length >= sizeof(component)) return 0;
    for (u32 i = 0; i < component_length; ++i) component[i] = path[last_slash + 1 + i];
    component[component_length] = '\0';
    directory_ref parent;
    if (!resolve_directory(parent_path, &parent)) return 0;
    int is_dir = 0;
    int found = find_in_directory(parent, component, cluster, &is_dir, file_size);
    return found == 1 && !is_dir &&
           (*file_size == 0 ? *cluster == 0 : *cluster >= 2);
}

int fat16_read_file(const char *path, void *buffer, zx_u32 capacity, zx_u32 *size) {
    if (!buffer || !size) return 0;
    u16 cluster;
    zx_u32 file_size;
    if (!find_file_path(path, &cluster, &file_size) || file_size > capacity) return 0;
    if (file_size != 0 && !transfer_fixed_file(cluster, file_size, buffer, 0)) return 0;
    *size = file_size;
    return 1;
}

int fat16_read_fixed_file(const char *path, void *buffer, zx_u32 capacity, zx_u32 *size) {
    return fat16_read_file(path, buffer, capacity, size);
}

int fat16_write_fixed_file(const char *path, const void *buffer, zx_u32 size) {
    if (!buffer || size == 0) return 0;
    u16 cluster;
    zx_u32 file_size;
    const char *relative;
    if (!select_path_volume(path, &relative) || active_disk == 1) return 0;
    path = relative;
    if (!find_file_path(path, &cluster, &file_size) || size != file_size) return 0;
    return transfer_fixed_file(cluster, file_size, (void *)buffer, 1) && ahci_flush_cache();
}

typedef struct { zx_u32 lba; u16 offset; } fat16_slot;
#define FAT16_COPY_MAX 32768u
#define FAT16_REPLACE_MAX 2097152u
static u8 copy_buffer[FAT16_COPY_MAX] __attribute__((aligned(16)));

static char split_component[ZX_NAME_MAX];
static u32 split_component_length;

static void make_generated_short(const char *component, u8 wanted[11]) {
    for (u32 i=0;i<11;++i) wanted[i]=' ';
    u32 hash=2166136261u; u32 dot=0xffffffffu;
    for (u32 i=0; component[i]; ++i) { hash ^= (u8)component[i]; hash *= 16777619u; if (component[i]=='.') dot=i; }
    const char *ext = dot != 0xffffffffu ? component + dot + 1 : 0;
    wanted[0]='Z'; wanted[1]='X';
    static const char hex[]="0123456789ABCDEF";
    for (u32 i=0;i<6;++i) wanted[2+i]=(u8)hex[(hash >> (20-i*4)) & 15u];
    if (ext) for (u32 i=0;i<3 && ext[i];++i) { char c=ext[i]; if(c>='a'&&c<='z') c-=32; if(c>='!'&&c<='~') wanted[8+i]=(u8)c; }
}

static int split_file_path(const char *path, char parent_path[ZX_PATH_MAX], u8 name[11]) {
    u32 length=0, slash=0;
    while (path[length] && length < ZX_PATH_MAX-1u) { if(path[length]=='/') slash=length; ++length; }
    if (path[length] || length==0 || slash+1>=length) return 0;
    u32 parent_length=slash==0?1:slash;
    for(u32 i=0;i<parent_length;++i) parent_path[i]=path[i];
    parent_path[parent_length]='\0';
    split_component_length=length-slash-1u;
    if(split_component_length>=ZX_NAME_MAX) return 0;
    for(u32 i=0;i<split_component_length;++i) split_component[i]=path[slash+1+i];
    split_component[split_component_length]='\0';
    if(make_short_name(split_component,name)) return 1;
    make_generated_short(split_component,name); return 1;
}

static int find_entry_slot(directory_ref dir, const u8 wanted[11],
                           fat16_slot *slot, u8 entry_copy[32]) {
    zx_u32 sectors=dir.root?root_sectors:sectors_per_cluster; u16 current=dir.cluster;
    u16 utf16[260]; char lname[1024]; u32 expected=0; u8 sum=0; int valid=0;
    for (zx_u32 chain=0; chain<(dir.root?1u:65518u); ++chain) {
        zx_u32 first=dir.root?root_lba:data_lba+(zx_u32)(current-2)*sectors_per_cluster;
        for (zx_u32 sn=0; sn<sectors; ++sn) {
            if(!read_relative(first+sn,sector)) return -1;
            for(u16 offset=0;offset<512;offset+=32) {
                u8 *entry=sector+offset;
                if(entry[0]==0) return 0;
                if(entry[11]==0x0f) {
                    u32 ord=entry[0]&0x1fu;
                    if(entry[0]&0x40u){ for(u32 i=0;i<260;++i) utf16[i]=0xffffu; utf16[259]=0; expected=ord; sum=entry[13]; valid=ord&&ord<=20; }
                    else if(!valid||ord==0||ord!=expected-1u||entry[13]!=sum) valid=0;
                    if(valid){ lfn_slot_copy(entry,utf16); expected=ord; }
                    continue;
                }
                if(entry[0]==0xe5||(entry[11]&0x08)){valid=0;expected=0;continue;}
                int equal=1; for(u32 k=0;k<11;++k) if(entry[k]!=wanted[k]) equal=0;
                if(!equal && valid && expected==1 && lfn_checksum(entry)==sum && lfn_utf8_copy(utf16,lname)) equal=byte_name_equal(lname,split_component) || fold_name_equal(lname,split_component);
                valid=0; expected=0;
                if(!equal) continue;
                if(slot){slot->lba=first+sn;slot->offset=offset;} if(entry_copy)for(u32 k=0;k<32;++k)entry_copy[k]=entry[k]; return 1;
            }
        }
        if(dir.root)return 0;
        u16 next; if(!next_cluster(current,&next))return -1; if(next>=0xfff8)return 0; if(next<2||next>=0xfff0)return -1; current=next;
    }
    return -1;
}

static u32 component_utf16(const char *text, u16 out[260]) {
    u32 pos=0, i=0, code;
    while(text[i]) { if(!utf8_decode_one(text,&i,&code)) return 0; if(code<=0xffffu){if(pos>=255)return 0;out[pos++]=(u16)code;} else {if(pos+1>=255)return 0;code-=0x10000u;out[pos++]=(u16)(0xd800u+(code>>10));out[pos++]=(u16)(0xdc00u+(code&1023u));} }
    out[pos]=0; return pos;
}
static void lfn_put(u8 *e,u32 off,u16 v){e[off]=(u8)v;e[off+1]=(u8)(v>>8);}
static int write_entry(fat16_slot slot, const u8 entry[32]);
static int write_long_entries(fat16_slot short_slot, const char *name, const u8 short_entry[32]) {
    u8 short_test[11]; if (make_short_name(name, short_test)) return 1;
    u16 units[260]; u32 n=component_utf16(name,units); if(!n)return 0; u32 count=(n+12u)/13u; if(count>20)return 0;
    u8 sum=lfn_checksum(short_entry); fat16_slot s=short_slot;
    for(u32 idx=1; idx<=count; ++idx){
        if(s.offset<32) return 0;
        s.offset-=32;
        u8 e[32]; for(u32 i=0;i<32;++i)e[i]=0xff; e[0]=(u8)idx; if(idx==count)e[0]|=0x40; e[11]=0x0f; e[12]=0; e[13]=sum; e[26]=e[27]=0;
        u32 base=(idx-1u)*13u; static const u8 offs[13]={1,3,5,7,9,14,16,18,20,22,24,28,30};
        for(u32 j=0;j<13;++j){u16 v=base+j<n?units[base+j]:(base+j==n?0:0xffffu);lfn_put(e,offs[j],v);}
        if(!write_entry(s,e))return 0;
    }
    return 1;
}

static int find_free_slots(directory_ref dir, u32 count, fat16_slot *short_slot) {
    if(count==0 || count>21) return 0;
    zx_u32 sectors=dir.root?root_sectors:sectors_per_cluster; u16 current=dir.cluster;
    for(zx_u32 chain=0;chain<(dir.root?1u:65518u);++chain){ zx_u32 first=dir.root?root_lba:data_lba+(zx_u32)(current-2)*sectors_per_cluster;
        for(zx_u32 sn=0;sn<sectors;++sn){ if(!read_relative(first+sn,sector))return 0; for(u16 off=0;off<512;off+=32){ if(off+count*32>512)break; int ok=1; for(u32 j=0;j<count;++j) if(sector[off+j*32]!=0&&sector[off+j*32]!=0xe5){ok=0;break;} if(ok){short_slot->lba=first+sn;short_slot->offset=off+(count-1u)*32;return 1;} } }
        if(dir.root)return 0;
        u16 next; if(!next_cluster(current,&next)||next>=0xfff8||next<2||next>=0xfff0)return 0; current=next; }
    return 0;
}

static int write_entry(fat16_slot slot, const u8 entry[32]) {
    if (!read_relative(slot.lba, sector)) return 0;
    for (u32 i = 0; i < 32; ++i) sector[slot.offset + i] = entry[i];
    return ahci_write_sector_on(active_disk, partition_lba + slot.lba, sector);
}

static int write_fat_entry(u16 cluster, u16 value) {
    fat_cache_disk = ~0u;
    zx_u32 offset = (zx_u32)cluster * 2;
    zx_u32 fat_sector = reserved_sectors + offset / 512;
    if (fat_sector >= reserved_sectors + sectors_per_fat) return 0;
    for (u32 copy = 0; copy < fat_count; ++copy) {
        zx_u32 lba = fat_sector + copy * sectors_per_fat;
        if (!read_relative(lba, sector)) return 0;
        sector[offset % 512] = (u8)value;
        sector[offset % 512 + 1] = (u8)(value >> 8);
        if (!ahci_write_sector_on(active_disk, partition_lba + lba, sector)) return 0;
    }
    return 1;
}

static int directory_is_empty(u16 first_cluster) {
    if (first_cluster < 2 || first_cluster >= data_clusters + 2) return 0;
    u16 current = first_cluster;
    for (zx_u32 chain = 0; chain < data_clusters; ++chain) {
        zx_u32 first = data_lba + (zx_u32)(current - 2) * sectors_per_cluster;
        for (u32 s = 0; s < sectors_per_cluster; ++s) {
            if (!read_relative((zx_u64)first + s, sector)) return 0;
            for (u32 offset = 0; offset < 512; offset += 32) {
                u8 *entry = sector + offset;
                if (entry[0] == 0) return 1;
                if (entry[0] == 0xe5 || entry[11] == 0x0f || (entry[11] & 0x08)) continue;
                if (entry[0] == '.' && (entry[1] == ' ' || entry[1] == '.')) continue;
                return 0;
            }
        }
        u16 next;
        if (!next_cluster(current, &next)) return 0;
        if (next >= 0xfff8) return 1;
        if (next < 2 || next >= 0xfff0 || next >= data_clusters + 2) return 0;
        current = next;
    }
    return 0;
}

static int free_cluster_chain(u16 cluster) {
    for (zx_u32 count = 0; cluster >= 2 && cluster < data_clusters + 2 &&
         count < data_clusters; ++count) {
        u16 next;
        if (!next_cluster(cluster, &next)) return 0;
        if (!write_fat_entry(cluster, 0)) return 0;
        if (next >= 0xfff8) return 1;
        if (next < 2 || next >= 0xfff0 || next >= data_clusters + 2) return 0;
        cluster = next;
    }
    return cluster == 0;
}

static int mark_lfn_before(fat16_slot short_slot) {
    fat16_slot s=short_slot;
    for(unsigned int n=0;n<20;++n){ if(s.offset<32) return 1; s.offset-=32; if(!read_relative(s.lba,sector))return 0; if(sector[s.offset+11]!=0x0f)return 1; sector[s.offset]=0xe5; if(!ahci_write_sector_on(active_disk,partition_lba+s.lba,sector))return 0; }
    return 1;
}

int fat16_delete_path(const char *path) {
    const char *relative;
    char parent_path[ZX_PATH_MAX];
    u8 wanted[11], entry[32];
    fat16_slot slot;
    directory_ref parent;
    if (!select_path_volume(path, &relative) || active_disk == 1 ||
        !split_file_path(relative, parent_path, wanted) ||
        !resolve_directory(parent_path, &parent) ||
        find_entry_slot(parent, wanted, &slot, entry) != 1) return 0;
    if (entry[11] & 0x08) return 0;

    u16 first_cluster = get16(entry + 26);
    if (entry[11] & 0x10) {
        if (!directory_is_empty(first_cluster)) return 0;
    } else if (first_cluster != 0 &&
               (first_cluster < 2 || first_cluster >= data_clusters + 2)) {
        return 0;
    }

    entry[0] = 0xe5;
    if (!write_entry(slot, entry) || !mark_lfn_before(slot) || !ahci_flush_cache()) return 0;
    if (first_cluster != 0 && !free_cluster_chain(first_cluster)) return 0;
    return ahci_flush_cache();
}

static int allocate_directory_cluster(u16 *allocated) {
    u32 loaded_lba = 0xffffffffu;
    for (u32 c = 2; c < data_clusters + 2; ++c) {
        u32 offset = c * 2;
        u32 lba = reserved_sectors + offset / 512;
        if (lba >= reserved_sectors + sectors_per_fat) return 0;
        if (loaded_lba != lba) {
            if (!read_relative(lba, sector)) return 0;
            loaded_lba = lba;
        }
        if (get16(sector + offset % 512) != 0) continue;
        if (!write_fat_entry((u16)c, 0xffff)) return 0;
        *allocated = (u16)c;
        return 1;
    }
    return 0;
}

int fat16_create_directory(const char *path) {
    const char *relative;
    char parent_path[ZX_PATH_MAX];
    u8 wanted[11], entry[32];
    fat16_slot target;
    directory_ref parent;
    u16 cluster;
    if (!select_path_volume(path, &relative) || active_disk == 1 ||
        !split_file_path(relative, parent_path, wanted) ||
        !resolve_directory(parent_path, &parent)) return 0;
    int existing = find_entry_slot(parent, wanted, 0, 0);
    u16 tmp_units[260]; u32 lfn_count=component_utf16(split_component,tmp_units); if(!lfn_count) return 0;
    if (existing != 0 || !find_free_slots(parent, ((make_short_name(split_component,(u8[11]){0})?0u:((lfn_count+12u)/13u)))+1u, &target) ||
        !allocate_directory_cluster(&cluster)) return 0;

    u32 first = data_lba + (u32)(cluster - 2) * sectors_per_cluster;
    for (u32 s = 0; s < sectors_per_cluster; ++s) {
        for (u32 b = 0; b < 512; ++b) sector[b] = 0;
        if (s == 0) {
            for (u32 b = 0; b < 11; ++b) {
                sector[b] = ' ';
                sector[32 + b] = ' ';
            }
            sector[0] = '.';
            sector[32] = '.';
            sector[33] = '.';
            sector[11] = 0x10;
            sector[43] = 0x10;
            sector[26] = (u8)cluster;
            sector[27] = (u8)(cluster >> 8);
            sector[58] = (u8)parent.cluster;
            sector[59] = (u8)(parent.cluster >> 8);
        }
        if (!ahci_write_sector_on(active_disk, partition_lba + first + s, sector)) {
            (void)write_fat_entry(cluster, 0);
            return 0;
        }
    }

    for (u32 i = 0; i < sizeof(entry); ++i) entry[i] = 0;
    for (u32 i = 0; i < 11; ++i) entry[i] = wanted[i];
    entry[11] = 0x10;
    entry[26] = (u8)cluster;
    entry[27] = (u8)(cluster >> 8);
    if (!write_long_entries(target, split_component, entry) || !write_entry(target, entry)) {
        (void)write_fat_entry(cluster, 0);
        return 0;
    }
    return ahci_flush_cache();
}

static int create_copy(const char *destination, const u8 *contents, zx_u32 size,
                       const u8 source_entry[32]) {
    const char *relative;
    char parent_path[ZX_PATH_MAX];
    u8 wanted[11], entry[32];
    fat16_slot target;
    directory_ref parent;
    if (!select_path_volume(destination, &relative) || active_disk == 1 ||
        !split_file_path(relative, parent_path, wanted) ||
        !resolve_directory(parent_path, &parent)) return 0;
    u16 tmp_units[260]; u32 lfn_count=component_utf16(split_component,tmp_units); if(!lfn_count) return 0;
    if (find_entry_slot(parent, wanted, 0, 0) != 0 || !find_free_slots(parent, ((make_short_name(split_component,(u8[11]){0})?0u:((lfn_count+12u)/13u)))+1u, &target)) return 0;
    if (size > FAT16_REPLACE_MAX) return 0;
    u32 cluster_bytes = (u32)sectors_per_cluster * 512;
    u32 needed = (size + cluster_bytes - 1) / cluster_bytes;
    if (needed > FAT16_REPLACE_MAX / 512) return 0;
    static u16 chain[FAT16_REPLACE_MAX / 512];
    u32 found = 0;
    u32 loaded_lba = 0xffffffffu;
    for (u32 c = 2; c < data_clusters + 2 && found < needed; ++c) {
        u32 offset = c * 2;
        u32 lba = reserved_sectors + offset / 512;
        if (lba >= reserved_sectors + sectors_per_fat) return 0;
        if (loaded_lba != lba) {
            if (!read_relative(lba, sector)) return 0;
            loaded_lba = lba;
        }
        if (get16(sector + offset % 512) == 0) chain[found++] = (u16)c;
    }
    if (found != needed) return 0;
    u32 linked = 0;
    for (; linked < needed; ++linked) {
        u16 next = linked + 1 == needed ? 0xffff : chain[linked + 1];
        if (!write_fat_entry(chain[linked], next)) break;
    }
    if (linked != needed) {
        while (linked) (void)write_fat_entry(chain[--linked], 0);
        return 0;
    }
    u32 copied = 0;
    for (u32 c = 0; c < needed && copied < size; ++c) {
        u32 first = data_lba + (u32)(chain[c] - 2) * sectors_per_cluster;
        for (u32 s = 0; s < sectors_per_cluster && copied < size; ++s) {
            u32 amount = size - copied;
            if (amount > 512) amount = 512;
            for (u32 b = 0; b < 512; ++b) sector[b] = b < amount ? contents[copied + b] : 0;
            if (!ahci_write_sector_on(active_disk, partition_lba + first + s, sector)) {
                for (u32 n = 0; n < needed; ++n) (void)write_fat_entry(chain[n], 0);
                return 0;
            }
            copied += amount;
        }
    }
    for (u32 i = 0; i < 32; ++i) entry[i] = source_entry[i];
    for (u32 i = 0; i < 11; ++i) entry[i] = wanted[i];
    u16 first_cluster = needed == 0 ? 0 : chain[0];
    entry[26] = (u8)first_cluster;
    entry[27] = (u8)(first_cluster >> 8);
    entry[28] = (u8)size;
    entry[29] = (u8)(size >> 8);
    entry[30] = (u8)(size >> 16);
    entry[31] = (u8)(size >> 24);
    if (!write_long_entries(target, split_component, entry) || !write_entry(target, entry)) {
        for (u32 n = 0; n < needed; ++n) (void)write_fat_entry(chain[n], 0);
        return 0;
    }
    return ahci_flush_cache();
}

int fat16_replace_file(const char *path, const void *buffer, zx_u32 size) {
    const char *relative;
    char parent_path[ZX_PATH_MAX], temporary_path[ZX_PATH_MAX], temporary_parent[ZX_PATH_MAX];
    u8 destination_name[11], temporary_name[11], metadata[32];
    u8 old_entry[32], new_entry[32];
    fat16_slot old_slot, temporary_slot;
    directory_ref parent;
    int existing;

    if ((!buffer && size) || size > FAT16_REPLACE_MAX ||
        !select_path_volume(path, &relative) || active_disk == 1 ||
        !split_file_path(relative, parent_path, destination_name) ||
        !resolve_directory(parent_path, &parent)) return 0;
    existing = find_entry_slot(parent, destination_name,
                               &old_slot, old_entry);
    if (existing < 0 || (existing == 1 && (old_entry[11] & 0x11))) return 0;
    if (existing == 1) {
        for (u32 i = 0; i < 32; ++i) metadata[i] = old_entry[i];
    } else {
        for (u32 i = 0; i < 32; ++i) metadata[i] = 0;
        metadata[11] = 0x20; /* archive */
    }

    /* Stage data under an unused short name in the destination directory.
       Only switch the visible directory entry after the full new chain is
       written and flushed. */
    int staged = 0;
    for (u32 candidate = 0; candidate < 100000; ++candidate) {
        char name[13] = {'Z','X','F','0','0','0','0','0','.','T','M','P',0};
        u32 value = candidate;
        for (int digit = 7; digit >= 3; --digit) {
            name[digit] = (char)('0' + value % 10);
            value /= 10;
        }
        u32 parent_length = 0;
        while (parent_path[parent_length] && parent_length < sizeof(parent_path))
            ++parent_length;
        if (parent_length >= sizeof(parent_path)) return 0;
        u32 write = 0;
        for (; write < parent_length; ++write) temporary_path[write] = parent_path[write];
        if (!(parent_length == 1 && parent_path[0] == '/'))
            temporary_path[write++] = '/';
        for (u32 i = 0; name[i]; ++i) {
            if (write + 1 >= sizeof(temporary_path)) return 0;
            temporary_path[write++] = name[i];
        }
        temporary_path[write] = 0;
        if (!split_file_path(temporary_path, temporary_parent, temporary_name)) return 0;
        int found = find_entry_slot(parent, temporary_name, 0, 0);
        if (found < 0) return 0;
        if (found == 1) continue;
        if (!create_copy(temporary_path, (const u8 *)buffer, size, metadata)) return 0;
        staged = 1;
        break;
    }
    if (!staged) return 0;

    if (existing != 1) {
        if (fat16_move_file(temporary_path, relative)) return 1;
        (void)fat16_delete_path(temporary_path);
        return 0;
    }

    int temp_found = find_entry_slot(parent, temporary_name,
                                     &temporary_slot, new_entry);
    if (temp_found != 1) {
        (void)fat16_delete_path(temporary_path);
        return 0;
    }
    for (u32 i = 0; i < 11; ++i) new_entry[i] = destination_name[i];
    if (!write_entry(old_slot, new_entry) || !ahci_flush_cache()) {
        (void)fat16_delete_path(temporary_path);
        return 0;
    }
    new_entry[0] = 0xe5;
    if (!write_entry(temporary_slot, new_entry) || !ahci_flush_cache()) return 0;

    u16 old_cluster = get16(old_entry + 26);
    u16 new_cluster = get16(new_entry + 26);
    if (old_cluster >= 2 && old_cluster != new_cluster &&
        !free_cluster_chain(old_cluster)) return 0;
    return ahci_flush_cache();
}

int fat16_file_size(const char *path, zx_u32 *size) {
    u16 cluster;
    return size && find_file_path(path, &cluster, size);
}

static int transfer_range(u16 cluster, u32 offset, void *buffer, u32 size, int write) {
    u32 cluster_bytes = (u32)sectors_per_cluster * 512u;
    u32 skip = offset / cluster_bytes;
    if (skip >= data_clusters) return 0;
    while (skip--) {
        if (cluster < 2 || cluster >= data_clusters + 2 ||
            !next_cluster(cluster, &cluster)) return 0;
    }
    offset %= cluster_bytes;
    u8 *bytes = buffer;
    for (u32 visited = 0; size && visited < data_clusters; ++visited) {
        if (cluster < 2 || cluster >= data_clusters + 2) return 0;
        u32 first = data_lba + (u32)(cluster - 2) * sectors_per_cluster;
        for (u32 s = offset / 512u; size && s < sectors_per_cluster; ++s) {
            u32 begin = offset % 512u, amount = 512u - begin;
            if (amount > size) amount = size;
            if (!read_relative(first + s, sector)) return 0;
            for (u32 i = 0; i < amount; ++i) {
                if (write) sector[begin + i] = bytes[i];
                else bytes[i] = sector[begin + i];
            }
            if (write && !ahci_write_sector_on(active_disk, partition_lba + first + s, sector))
                return 0;
            bytes += amount; size -= amount; offset = 0;
        }
        if (size && !next_cluster(cluster, &cluster)) return 0;
    }
    return size == 0;
}

int fat16_read_at(const char *path, zx_u32 offset, void *buffer, zx_u32 size) {
    u16 cluster;
    u32 length;
    if ((!buffer && size) || !find_file_path(path, &cluster, &length)) return -1;
    if (offset >= length || !size) return 0;
    if (size > length - offset) size = length - offset;
    return transfer_range(cluster, offset, buffer, size, 0) ? (int)size : -1;
}

int fat16_write_at(const char *path, zx_u32 offset, const void *buffer, zx_u32 size) {
    char parent_path[ZX_PATH_MAX];
    u8 name[11], entry[32];
    directory_ref parent;
    fat16_slot slot;
    if (active_disk == 1 || (!buffer && size) ||
        !split_file_path(path, parent_path, name) || !resolve_directory(parent_path, &parent) ||
        find_entry_slot(parent, name, &slot, entry) != 1 || (entry[11] & 0x11)) return -1;
    u32 old_size = get32(entry + 28);
    if (offset > old_size || size > 0xffffffffu - offset) return -1;
    if (!size) return 0;
    u32 new_size = offset + size;
    if (new_size < old_size) new_size = old_size;
    u32 cb = (u32)sectors_per_cluster * 512u;
    u32 old_count = old_size / cb + (old_size % cb != 0);
    u32 needed = new_size / cb + (new_size % cb != 0);
    if (needed > data_clusters) return -1;
    u16 head = get16(entry + 26), tail = head, extra = 0, last = 0;
    for (u32 i = 1; i < old_count; ++i)
        if (tail < 2 || tail >= data_clusters + 2 || !next_cluster(tail, &tail)) return -1;
    if (old_count && (tail < 2 || tail >= data_clusters + 2)) return -1;
    for (u32 i = old_count; i < needed; ++i) {
        u16 c;
        if (!allocate_directory_cluster(&c)) goto allocation_failed;
        if (!extra) extra = c;
        if (last && !write_fat_entry(last, c)) {
            (void)free_cluster_chain(c); goto allocation_failed;
        }
        last = c;
    }
    /* A failed FAT write may have updated one FAT copy. Keep the allocation
     * rather than freeing clusters that a published chain may reference. */
    if (extra && old_count && !write_fat_entry(tail, extra)) return -1;
    if (!old_count) head = extra;
    if (!transfer_range(head, offset, (void *)buffer, size, 1)) {
        if (extra && old_count && !write_fat_entry(tail, 0xffff)) return -1;
        goto allocation_failed;
    }
    entry[26] = (u8)head; entry[27] = (u8)(head >> 8);
    for (u32 i = 0; i < 4; ++i) entry[28 + i] = (u8)(new_size >> (8u * i));
    /* Once the directory entry may be published, never free its new chain
     * on an ambiguous I/O failure. FAT16 has no crash-recovery journal. */
    return write_entry(slot, entry) && ahci_flush_cache() ? (int)size : -1;
allocation_failed:
    if (extra) (void)free_cluster_chain(extra);
    return -1;
}

int fat16_resize_file(const char *path, zx_u32 new_size) {
    const char *relative;
    char parent_path[ZX_PATH_MAX];
    u8 wanted[11], entry[32];
    fat16_slot slot;
    directory_ref parent;
    if (!select_path_volume(path, &relative) || active_disk == 1 ||
        !split_file_path(relative, parent_path, wanted) ||
        !resolve_directory(parent_path, &parent) ||
        find_entry_slot(parent, wanted, &slot, entry) != 1 ||
        (entry[11] & 0x11)) return 0;
    u32 old_size = get32(entry + 28);
    if (new_size == old_size) return 1;
    u32 cluster_bytes = (u32)sectors_per_cluster * 512u;
    if (new_size > old_size) {
        if (new_size > (zx_u64)data_clusters * cluster_bytes) return 0;
        static const u8 zeros[512] = {0};
        u32 offset = old_size;
        while (offset < new_size) {
            u32 chunk = new_size - offset;
            if (chunk > sizeof(zeros)) chunk = sizeof(zeros);
            int written = fat16_write_at(path, offset, zeros, chunk);
            if (written < 0 || (u32)written != chunk) return 0;
            offset += chunk;
        }
        return 1;
    }

    u32 old_count = old_size / cluster_bytes + (old_size % cluster_bytes != 0);
    u32 new_count = new_size / cluster_bytes + (new_size % cluster_bytes != 0);
    u16 head = get16(entry + 26);
    u16 keep_tail = head, free_head = 0;
    if (old_count > 0 && (head < 2 || head >= data_clusters + 2)) return 0;
    if (new_count > 0) {
        if (head < 2 || head >= data_clusters + 2) return 0;
        for (u32 i = 1; i < new_count; ++i) {
            u16 next;
            if (!next_cluster(keep_tail, &next) || next < 2 ||
                next >= data_clusters + 2) return 0;
            keep_tail = next;
        }
        if (new_count < old_count) {
            u16 next;
            if (!next_cluster(keep_tail, &next) || next < 2 ||
                next >= data_clusters + 2) return 0;
            free_head = next;
        }
    } else if (head >= 2 && head < data_clusters + 2) {
        free_head = head;
    }
    for (u32 i = 0; i < 4; ++i)
        entry[28 + i] = (u8)(new_size >> (8u * i));
    if (new_size == 0) { entry[26] = 0; entry[27] = 0; }
    if (!write_entry(slot, entry) || !ahci_flush_cache()) return 0;
    if (new_size > 0 && free_head && !write_fat_entry(keep_tail, 0xffff)) return 0;
    if (free_head && !free_cluster_chain(free_head)) return 0;
    return ahci_flush_cache();
}

static int fat16_is_leap_year(u32 year) {
    return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
}

static void fat16_unix_to_dos_time(u32 timestamp, u16 *date, u16 *time) {
    static const u8 month_days[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
    u32 days = timestamp / 86400u;
    u32 seconds = timestamp % 86400u;
    u32 year = 1970;
    while (year < 2107) {
        u32 year_days = fat16_is_leap_year(year) ? 366u : 365u;
        if (days < year_days) break;
        days -= year_days;
        ++year;
    }
    if (year < 1980) {
        year = 1980;
        days = 0;
        seconds = 0;
    } else if (year == 2107 && days >= 365u) {
        year = 2107;
        days = 364;
        seconds = 86398;
    }
    u32 month = 0;
    for (; month < 11; ++month) {
        u32 count = month_days[month];
        if (month == 1 && fat16_is_leap_year(year)) ++count;
        if (days < count) break;
        days -= count;
    }
    u32 day = days + 1;
    u32 hour = seconds / 3600u;
    u32 minute = (seconds / 60u) % 60u;
    u32 second = seconds % 60u;
    *date = (u16)(((year - 1980u) << 9) | ((month + 1u) << 5) | day);
    *time = (u16)((hour << 11) | (minute << 5) | (second / 2u));
}

int fat16_set_file_metadata(const char *path, unsigned int flags,
                            unsigned int mode, unsigned int access_time,
                            unsigned int modification_time) {
    const char *relative;
    char parent_path[ZX_PATH_MAX];
    u8 wanted[11], entry[32];
    fat16_slot slot;
    directory_ref parent;
    if ((flags & ~12u) || !select_path_volume(path, &relative) ||
        active_disk == 1 || !split_file_path(relative, parent_path, wanted) ||
        !resolve_directory(parent_path, &parent) ||
        find_entry_slot(parent, wanted, &slot, entry) != 1 ||
        (entry[11] & 0x10)) return 0;

    if (flags & 4u) {
        if ((mode & 0222u) == 0) entry[11] |= 0x01;
        else entry[11] &= (u8)~0x01u;
    }
    if (flags & 8u) {
        u16 ignored_time, access_date, modification_date, modification_clock;
        fat16_unix_to_dos_time(access_time, &access_date, &ignored_time);
        fat16_unix_to_dos_time(modification_time, &modification_date,
                               &modification_clock);
        entry[18] = (u8)access_date;
        entry[19] = (u8)(access_date >> 8);
        entry[22] = (u8)modification_clock;
        entry[23] = (u8)(modification_clock >> 8);
        entry[24] = (u8)modification_date;
        entry[25] = (u8)(modification_date >> 8);
    }
    return write_entry(slot, entry) && ahci_flush_cache();
}

/* Preserve driver-native timestamps and attributes across volumes of this
 * driver, after the destination data has been written successfully. */
int fat16_copy_metadata(unsigned int source_disk, const char *source,
                        unsigned int destination_disk, const char *destination) {
    char parent_path[ZX_PATH_MAX]; u8 name[11], from[32], to[32];
    directory_ref parent; fat16_slot slot;
    if (!mount_volume(source_disk) || !split_file_path(source, parent_path, name) ||
        !resolve_directory(parent_path, &parent) ||
        find_entry_slot(parent, name, 0, from) != 1 || (from[11] & 0x18)) return 0;
    if (destination_disk == 1 || !mount_volume(destination_disk) ||
        !split_file_path(destination, parent_path, name) ||
        !resolve_directory(parent_path, &parent) ||
        find_entry_slot(parent, name, &slot, to) != 1 || (to[11] & 0x18)) return 0;
    for (u32 i=11; i<26; ++i) to[i]=from[i];
    return write_entry(slot,to) && ahci_flush_cache();
}

int fat16_copy_file(const char *source, const char *destination) {
    zx_u32 size = 0;
    u8 source_entry[32];
    const char *relative;
    char parent_path[ZX_PATH_MAX];
    u8 wanted[11];
    fat16_slot source_slot;
    directory_ref parent;
    if (!select_path_volume(source, &relative) ||
        !split_file_path(relative, parent_path, wanted) || !resolve_directory(parent_path, &parent) ||
        find_entry_slot(parent, wanted, &source_slot, source_entry) != 1 ||
        (source_entry[11] & 0x10) ||
        get32(source_entry + 28) > sizeof(copy_buffer)) return 0;
    size = get32(source_entry + 28);
    if (!fat16_read_file(source, copy_buffer, sizeof(copy_buffer), &size)) return 0;
    /* VDISK is a read-only source, but files may be copied from it to disk 0. */
    return create_copy(destination, copy_buffer, size, source_entry);
}

int fat16_move_file(const char *source, const char *destination) {
    const char *relative;
    char parent_path[ZX_PATH_MAX];
    u8 wanted[11], source_entry[32];
    fat16_slot source_slot, target;
    directory_ref source_parent, target_parent;
    if (!select_path_volume(source, &relative) || active_disk == 1 ||
        !split_file_path(relative, parent_path, wanted) || !resolve_directory(parent_path, &source_parent) ||
        find_entry_slot(source_parent, wanted, &source_slot, source_entry) != 1 ||
        (source_entry[11] & 0x10)) return 0;
    if (!select_path_volume(destination, &relative) || active_disk == 1 ||
        !split_file_path(relative, parent_path, wanted) || !resolve_directory(parent_path, &target_parent) ||
        find_entry_slot(target_parent, wanted, 0, 0) != 0) return 0;
    u16 units[260]; u32 unit_count=component_utf16(split_component,units); if(!unit_count)return 0;
    u8 short_probe[11]; u32 lfn_count=make_short_name(split_component,short_probe)?0u:(unit_count+12u)/13u;
    if(!find_free_slots(target_parent,lfn_count+1u,&target))return 0;
    if (source_slot.lba == target.lba && source_slot.offset == target.offset) return 0;
    for (u32 i = 0; i < 11; ++i) source_entry[i] = wanted[i];
    if (!write_long_entries(target,split_component,source_entry) || !write_entry(target, source_entry)) return 0;
    if (!read_relative(source_slot.lba, sector)) return 0;
    sector[source_slot.offset] = 0xe5;
    if (!ahci_write_sector_on(active_disk, partition_lba + source_slot.lba, sector) || !mark_lfn_before(source_slot)) return 0;
    return ahci_flush_cache();
}

int fat16_rename_path(const char *source, const char *destination) {
    const char *relative;
    char source_parent_path[ZX_PATH_MAX], destination_parent_path[ZX_PATH_MAX];
    u8 source_name[11], destination_name[11], entry[32];
    fat16_slot source_slot, destination_slot;
    directory_ref parent;
    if (!select_path_volume(source, &relative) || active_disk == 1 ||
        !split_file_path(relative, source_parent_path, source_name) ||
        !resolve_directory(source_parent_path, &parent) ||
        find_entry_slot(parent, source_name, &source_slot, entry) != 1 ||
        !select_path_volume(destination, &relative) || active_disk == 1 ||
        !split_file_path(relative, destination_parent_path, destination_name)) return 0;
    u32 i = 0;
    for (; source_parent_path[i] && destination_parent_path[i]; ++i) {
        char a = source_parent_path[i], b = destination_parent_path[i];
        if (a >= 'a' && a <= 'z') a = (char)(a - 'a' + 'A');
        if (b >= 'a' && b <= 'z') b = (char)(b - 'a' + 'A');
        if (a != b) return 0;
    }
    if (source_parent_path[i] || destination_parent_path[i]) return 0;
    int found = find_entry_slot(parent, destination_name, &destination_slot, 0);
    if (found < 0) return 0;
    if (found == 1) {
        if (destination_slot.lba == source_slot.lba &&
            destination_slot.offset == source_slot.offset) return 1;
        return 0;
    }
    for (u32 i = 0; i < 11; ++i) entry[i] = destination_name[i];
    /* Rename in place when the existing LFN area is sufficient; otherwise
       leave the short alias valid and create the new LFN records before it. */
    if (!write_entry(source_slot, entry)) return 0;
    if (!make_short_name(split_component, destination_name)) {
        if (!write_long_entries(source_slot, split_component, entry)) return 0;
    }
    return ahci_flush_cache();
}
