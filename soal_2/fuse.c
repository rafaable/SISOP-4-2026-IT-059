#define FUSE_USE_VERSION 31

#include <fuse.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <dirent.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <utime.h>
#include <time.h>

// ============================================================
// KONFIGURASI
// ============================================================
#define XOR_KEY     0x76
#define ENC_EXT     ".enc"
#define ENC_EXT_LEN 4

// Path ke direktori asli (encrypted_storage)
// Ganti sesuai path absolut di komputer kamu
static const char *encrypted_dir = "/home/HighSpring/SISOP-4-2026-IT-059/soal_2/encrypted_storage";

// ============================================================
// HELPER: Bangun path ke encrypted_storage
// Tambahkan .enc ke nama file (bukan folder)
// ============================================================
static void build_enc_path(char *buf, size_t size, const char *fuse_path) {
    // Cek apakah path adalah file (bukan direktori)
    // Caranya: build path dulu tanpa .enc, lalu cek apakah itu direktori
    char tmp[4096];
    snprintf(tmp, sizeof(tmp), "%s%s", encrypted_dir, fuse_path);

    struct stat st;
    int is_dir = 0;
    if (stat(tmp, &st) == 0 && S_ISDIR(st.st_mode)) {
        is_dir = 1;
    }

    if (is_dir) {
        snprintf(buf, size, "%s%s", encrypted_dir, fuse_path);
    } else {
        // Cek apakah sudah ada .enc di path
        size_t plen = strlen(fuse_path);
        if (plen >= (size_t)ENC_EXT_LEN &&
            strcmp(fuse_path + plen - ENC_EXT_LEN, ENC_EXT) == 0) {
            // Sudah ada .enc, pakai apa adanya
            snprintf(buf, size, "%s%s", encrypted_dir, fuse_path);
        } else {
            snprintf(buf, size, "%s%s%s", encrypted_dir, fuse_path, ENC_EXT);
        }
    }
}

// Versi lebih sederhana: selalu tambah .enc ke file
static void enc_path(char *buf, size_t size, const char *fuse_path) {
    // Cek dulu apakah direktori exists tanpa .enc
    char tmp[4096];
    snprintf(tmp, sizeof(tmp), "%s%s", encrypted_dir, fuse_path);
    struct stat st;
    if (stat(tmp, &st) == 0 && S_ISDIR(st.st_mode)) {
        snprintf(buf, size, "%s", tmp);
        return;
    }

    // Untuk file, tambahkan .enc
    size_t plen = strlen(fuse_path);
    if (plen >= (size_t)ENC_EXT_LEN &&
        strcmp(fuse_path + plen - ENC_EXT_LEN, ENC_EXT) == 0) {
        snprintf(buf, size, "%s%s", encrypted_dir, fuse_path);
    } else {
        snprintf(buf, size, "%s%s%s", encrypted_dir, fuse_path, ENC_EXT);
    }
}

// XOR enkripsi/dekripsi (simetris)
static void xor_buffer(char *buf, size_t len) {
    for (size_t i = 0; i < len; i++) {
        buf[i] ^= XOR_KEY;
    }
}

// ============================================================
// FUSE OPERATIONS
// ============================================================

// getattr: ambil metadata file/folder
static int xorfs_getattr(const char *path, struct stat *stbuf) {
    char enc[4096];
    enc_path(enc, sizeof(enc), path);

    int res = lstat(enc, stbuf);
    if (res == -1) return -errno;

    // Biar tampil root root
    stbuf->st_uid = 0;
    stbuf->st_gid = 0;

    // Biar timestamp jadi Jan 1 1970
    stbuf->st_atime = 0;
    stbuf->st_mtime = 0;
    stbuf->st_ctime = 0;

    // Biar size folder jadi 0
    if (S_ISDIR(stbuf->st_mode)) {
        stbuf->st_size = 0;
    }

    return 0;
}
// access: cek permission
static int xorfs_access(const char *path, int mask) {
    char enc[4096];
    enc_path(enc, sizeof(enc), path);

    int res = access(enc, mask);
    if (res == -1) return -errno;
    return 0;
}

// readdir: list isi direktori
// File .enc ditampilkan tanpa ekstensi .enc
static int xorfs_readdir(const char *path, void *buf, fuse_fill_dir_t filler,
                         off_t offset, struct fuse_file_info *fi) {
    (void) offset;
    (void) fi;

    char enc[4096];
    enc_path(enc, sizeof(enc), path);

    DIR *dp = opendir(enc);
    if (!dp) return -errno;

    struct dirent *de;
    while ((de = readdir(dp)) != NULL) {
        struct stat st;
        memset(&st, 0, sizeof(st));
        st.st_ino  = de->d_ino;
        st.st_mode = de->d_type << 12;

        char display_name[256];
        strncpy(display_name, de->d_name, sizeof(display_name) - 1);
        display_name[sizeof(display_name) - 1] = '\0';

        // Hapus .enc dari nama yang ditampilkan
        size_t nlen = strlen(display_name);
        if (nlen > (size_t)ENC_EXT_LEN &&
            strcmp(display_name + nlen - ENC_EXT_LEN, ENC_EXT) == 0) {
            display_name[nlen - ENC_EXT_LEN] = '\0';
        }

        if (filler(buf, display_name, &st, 0)) break;
    }

    closedir(dp);
    return 0;
}

// mkdir: buat direktori baru
static int xorfs_mkdir(const char *path, mode_t mode) {
    char enc[4096];
    snprintf(enc, sizeof(enc), "%s%s", encrypted_dir, path);

    int res = mkdir(enc, mode);
    if (res == -1) return -errno;
    return 0;
}

// rmdir: hapus direktori
static int xorfs_rmdir(const char *path) {
    char enc[4096];
    snprintf(enc, sizeof(enc), "%s%s", encrypted_dir, path);

    int res = rmdir(enc);
    if (res == -1) return -errno;
    return 0;
}

// create: buat file baru
static int xorfs_create(const char *path, mode_t mode, struct fuse_file_info *fi) {
    char enc[4096];
    enc_path(enc, sizeof(enc), path);

    int fd = open(enc, fi->flags | O_CREAT | O_TRUNC, mode);
    if (fd == -1) return -errno;

    fi->fh = fd;
    return 0;
}

// open: buka file
static int xorfs_open(const char *path, struct fuse_file_info *fi) {
    char enc[4096];
    enc_path(enc, sizeof(enc), path);

    int fd = open(enc, fi->flags);
    if (fd == -1) return -errno;

    fi->fh = fd;
    return 0;
}

// read: baca file → dekripsi XOR sebelum dikirim ke user
static int xorfs_read(const char *path, char *buf, size_t size, off_t offset,
                      struct fuse_file_info *fi) {
    (void) path;

    int res = pread(fi->fh, buf, size, offset);
    if (res == -1) return -errno;

    // Dekripsi
    xor_buffer(buf, res);
    return res;
}

// write: enkripsi XOR dulu, lalu tulis ke encrypted_storage
static int xorfs_write(const char *path, const char *buf, size_t size, off_t offset,
                       struct fuse_file_info *fi) {
    (void) path;

    // Salin buffer dan enkripsi
    char *enc_buf = malloc(size);
    if (!enc_buf) return -ENOMEM;
    memcpy(enc_buf, buf, size);
    xor_buffer(enc_buf, size);

    int res = pwrite(fi->fh, enc_buf, size, offset);
    free(enc_buf);

    if (res == -1) return -errno;
    return res;
}

// truncate: potong ukuran file
static int xorfs_truncate(const char *path, off_t size) {
    char enc[4096];
    enc_path(enc, sizeof(enc), path);

    int res = truncate(enc, size);
    if (res == -1) return -errno;
    return 0;
}

// unlink: hapus file
static int xorfs_unlink(const char *path) {
    char enc[4096];
    enc_path(enc, sizeof(enc), path);

    int res = unlink(enc);
    if (res == -1) return -errno;
    return 0;
}

// utimens: update timestamp
static int xorfs_utimens(const char *path, const struct timespec ts[2]) {
    char enc[4096];
    enc_path(enc, sizeof(enc), path);

    int res = utimensat(AT_FDCWD, enc, ts, AT_SYMLINK_NOFOLLOW);
    if (res == -1) return -errno;
    return 0;
}

// release: tutup file descriptor
static int xorfs_release(const char *path, struct fuse_file_info *fi) {
    (void) path;
    close(fi->fh);
    return 0;
}

// ============================================================
// DAFTAR OPERASI FUSE
// ============================================================
static struct fuse_operations xorfs_ops = {
    .getattr  = xorfs_getattr,
    .access   = xorfs_access,
    .readdir  = xorfs_readdir,
    .mkdir    = xorfs_mkdir,
    .rmdir    = xorfs_rmdir,
    .create   = xorfs_create,
    .open     = xorfs_open,
    .read     = xorfs_read,
    .write    = xorfs_write,
    .truncate = xorfs_truncate,
    .unlink   = xorfs_unlink,
    .utimens  = xorfs_utimens,
    .release  = xorfs_release,
};

int main(int argc, char *argv[]) {
    return fuse_main(argc, argv, &xorfs_ops, NULL);
}
