#include <assert.h>
#include <stdio.h>
#include "../src/kernel/fat16.c"

unsigned int ahci_disk_count(void) { return 0; }
int ahci_read_sector_on(unsigned int device, zx_u64 lba, void *buffer) {
    (void)device; (void)lba; (void)buffer; return 0;
}
int ahci_write_sector_on(unsigned int device, zx_u64 lba, const void *buffer) {
    (void)device; (void)lba; (void)buffer; return 0;
}
int ahci_flush_cache(void) { return 0; }

int main(void) {
    char long_name[192];
    for (unsigned int i = 0; i < sizeof(long_name) - 1u; ++i)
        long_name[i] = (char)('a' + (i % 26u));
    long_name[sizeof(long_name) - 1u] = '\0';
    assert(fold_name_equal("R\xc3\xa9sum\xc3\xa9.txt", "re\xCC\x81sume\xCC\x81.TXT"));
    assert(fold_name_equal("Stra\xc3\x9f" "e.txt", "STRASSE.TXT"));
    assert(fold_name_equal("\xc3\x86ther\xc5\x93.TXT", "AETHEROE.TXT"));
    assert(fold_name_equal("\xc4\xb2\xc3\x9e.TXT", "IJTH.TXT"));
    assert(fold_name_equal("\xc5\xbf\xe2\x84\xaa\xe2\x84\xab.TXT", "SKA.TXT"));
    assert(fold_name_equal("\xc4\x90\xc5\x81\xc5\xa6\xc4\xb1.TXT", "DLTI.TXT"));
    assert(fold_name_equal("\xc6\xa0\xc6\xaf\xc7\xb4.TXT", "OUG.TXT"));
    assert(fold_name_equal("\xe1\xba\xa0\xe1\xbb\x87.TXT", "AE.TXT"));
    assert(fold_name_equal("\xd0\x90\xd0\x9a\xd0\x90.TXT", "\xd0\xb0\xd0\xba\xd0\xb0.txt"));
    assert(fold_name_equal("\xd0\x84\xd0\x86\xd0\x87.TXT",
                          "\xd1\x94\xd1\x96\xd1\x97.txt"));
    assert(fold_name_equal("\xd1\xa0\xd3\xb0.TXT", "\xd1\xa1\xd3\xb1.txt"));
    assert(fold_name_equal("\xef\xbc\xa6\xef\xbc\xa9\xef\xbc\xac\xef\xbc\xa5.TXT",
                          "FILE.txt"));
    /* Compatibility characters and supplementary-plane mathematical letters
     * must use the generated NFKD + case-fold table as well. */
    assert(fold_name_equal("\xef\xac\x83.TXT", "FFI.txt"));
    assert(fold_name_equal("\xf0\x9d\x90\x80.TXT", "A.txt"));
    assert(fold_name_equal(long_name, long_name));
    assert(fold_name_equal("\xce\x9a\xce\xb1\xcf\x86\xce\xad\xcf\x82.TXT",
                          "\xce\x9a\xce\x91\xce\xa6\xce\x95\xce\xa3.txt"));
    assert(!fold_name_equal("broken\xc3", "broken.txt"));
    assert(!fold_name_equal("resume.txt", "resumx.txt"));
    puts("FAT16 LFN Unicode fold: normalization and case folding passed");
    return 0;
}
