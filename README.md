# Soal 1
## Penjelasan Kode
Install package FUSE dulu
```
sudo apt install fuse3 libfuse3-dev
```
Cek apakah berhasil terinstall
```
fusermount3 -V
```
Install ZIP packages
```
sudo apt install python3-pip
pip3 install gdown --break-system-packages
```
Masuk ke folder source amba_files, download file gdrive, unzip, hapus file yang masih punya .zip
```
gdown 1nLXFhptDo2mnUlZsw8pTWyAVpV49W20U
unzip amba_files.zip
rm amba_files.zip
```
`kenz_rescue.c` secara garis besar adalah program yang 'menyamar' jadi filesystem. Semua request ketika user membuka file, membaca file, melihat isi folder hingga melihat ukuran file akan melalui kode `kenz_rescue.c` terlebih . Program untuk soal nomor 1 merupakan filesystem cermin / passthrough dengan source file `amba_files` dan mountpoint `mnt` merupakan bayangan dari file sourcenya. Tugas utama program adalah menambahkan file virtual `tujuan.txt` yang akan muncul di mountpoint, file tersebut bisa dibaca, punya ukuran dan terlihat seperti file asli, namun sebetulnya tidak ada di disk, tidak ada pula di `amba_files` dan sesuai istilahnya hanya dibuat 'on the fly'. Ketika user ingin membaca file biasa, program akan convert path virtual menjadi path asli, membacanya lalu diteruskan dan dikirim isinya ke user, karena itulah cara kerjanya disebut passthrough.  
<br>
Contoh sederhana ketika user ingin membaca isi file mountnya dengan `cat mnt/tujuan.txt`, maka FUSE akan memanggil callback read pada program, program akan membuka 1.txt sampai 7.txt pada source file sekaligus mengambil baris yang mengandung `KOORD:` untuk digabungkan fragmen-fragmennnya menjadi `tujuan.txt`  
```c
#define FUSE_USE_VERSION 31

#include <fuse3/fuse.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <limits.h>
```
- `fuse3/fuse` merupakan inti library FUSE, digunakan untuk menjalankan `fuse_main()`, membuat struct yang dibutuhkan seperti `struct fuse_operations` dan `struct fuse_file_info` serta callback `getattr`, `readdir`, `open` dan `read`
- `stdio.h` untuk standart input output seperti `fprintf`, `fopen`, `fgets`, `snprintf`, `perror`
- `stdlib` untuk malloc & free karena isi `tujuan.txt` panjangnya baru diketahui setelah program dijalankan atau pada saat runtime
- `string.h` seperti biasa untuk manipulasi string dan memory seperti `strlen`, `strcmp`, `strncmp`, `memcpy`, `memset` dan `strdup` dimana `strdup` berfungsi untuk menduplikasi sebuah string ke lokasi memory baru
- `errno.h` untuk sistem error di linux, biasanya return -1 jika gagal dan detail akan disimpan di errno, `ENOENT` menunjukkan jika suatu file tidak ada dan `EACCESS` dijalankan jika terdapat permission denied
- `fcntl.h` utnuk flag file seperti `O_RDONLY` dan `O_ACCMODE`. `O_ACCMODE` berfungsi sebagai penyaring yang HANYA akan membaca flag yang menunjukkan permission akses filenya saja
- `dirent.h` untuk baca isi folder / directory
- `sys/stat` untuk metadata seperti `struct stat`, `lstat`, `S_IFDIR`, dan `S_IFREG`
- `unistd.h` merupakan syscall UNIX/linux untuk `close`, `pread`, `realpath` dll. `pread` untuk baca file offset tertentu. Program tidak menggunakan read biasa karena filesystem membaca file per bagian, bukan membaca semuanya sekaligus
- `#include <limits.h>` digunakan  untuk `PATH_MAX`
  
```c
static char source_dir[PATH_MAX];     
static char *virtual_content = NULL;  
static size_t virtual_size   = 0;
```
- Baris pertama menyimpan path asli folder sumber. Ketika program dijalankan, folder source `amba_files` akan diubah menjadi format path. `static` artinya variabel tsb hanya bisa dipakai di file ini. `static char
- Baris kedua untuk menyimpan isi `tujuan.txt` secara cache supaya bisa dipakai ulang, pakai pointer * karena isi `tujuan.txt` belum diketahui saat compile
- Baris ketiga nantinya akan digunakna untuk menyimpan panjang isi virtual file dan mula mula diinisiasi sebagai nol.

```
static int real_path(char out[PATH_MAX], const char *mount_rel)
{
    int n = snprintf(out, PATH_MAX, "%s%s", source_dir, mount_rel);
    return (n < 0 || n >= PATH_MAX) ? -1 : 0;
}
```
Fungsi ini untuk mengubah file menjadi format path yang lebih dimengerti linux, sekaligus karena FUSE bekerja menggunakan path virtual. Hasil output sapanjang `PATH_MAX` akan disimpan ke buffer yang dinamaan `out`

```c
static int is_virtual(const char *path)
{
    return strcmp(path, "/tujuan.txt") == 0;
}
```
Tandai dan return kalau `/tujuan.txt` merupakan file virtual
```c
static char *build_virtual_content(size_t *out_size)
{
    char coord_concat[4096] = {0};
    size_t coord_len = 0;

    for (int i = 1; i <= 7; i++) {
        char fpath[PATH_MAX];                                       // variabel fpath untuk simpen path file
        snprintf(fpath, PATH_MAX, "%s/%d.txt", source_dir, i);      // bikin path file asli, simpen di fpath

        FILE *fp = fopen(fpath, "r");                               // read fpath, kalau gagal tinggal continue
        if (!fp) {
            continue;
        }

        char line[1024];
        while (fgets(line, sizeof(line), fp)) {                      // loop baca file baris per baris sampai habis
            size_t len = strlen(line);                               // bersihkan newline dan /r
            if (len > 0 && line[len - 1] == '\n') line[--len] = '\0';
            if (len > 0 && line[len - 1] == '\r') line[--len] = '\0';

            const char *prefix = "KOORD: ";                           // catat panjang prefix "KOORD"
            size_t plen = strlen(prefix);
            if (strncmp(line, prefix, plen) == 0) {                   // bandingkan line & prefix sepanjang plen, cari baris yg awalan sesuai prefix
                const char *frag = line + plen;                       // kalau cocok, berarti ambil bagian setelah prefix, letaknya pada alamat line + plen
                size_t flen = strlen(frag);
                if (coord_len + flen < sizeof(coord_concat) - 1) {    // pastikan jika file digabung, ukurannya tidak melebihi kapasitas maksimum
                    memcpy(coord_concat + coord_len, frag, flen);     // copas isi frag sepanjang flen ke coord_concat, ditambah coord_len biar tdk overwrite
                    coord_len += flen;
                }
                break; 
            }
        }
        fclose(fp);
    }

    // cetak output tujuan.txt
    const char *header = "Tujuan Mas Amba: ";
    size_t total = strlen(header) + coord_len + 1 /* \n */ + 1 /* \0 */;  // berapa panjang header + coord_line + newline + null
    char *buf = malloc(total);
    if (!buf) return NULL;

    snprintf(buf, total, "%s%s\n", header, coord_concat);
    *out_size = total - 1;                                               // null paling belakang ini /0 tidak dihitung
    return buf;
}

```
Fungsi ini bertugas membuat file virtual `tujuan.txt`. Mula mula buka `1.txt` sampai `7.txt`, cari baris dengan prefix bersesuaian dan gabungkan fragmen-fragmen tepat setelah prefix untuk digabungkan dalam `tujuan.txt`

```c
static void ensure_virtual(void)
{
    if (virtual_content) return;                                    // kalau virtual_content sudah pernah dibuat, return aja nggak usah bikin lagi
    virtual_content = build_virtual_content(&virtual_size);         // kalau blm ada, panggil fungsi untuk buat virtual content
    if (!virtual_content) {
        virtual_content = strdup("Tujuan Mas Amba: \n");            // jika gagal dibuat, setidaknya masih mengeluarkan output
        virtual_size    = strlen(virtual_content);
    }
}
```
Function ini memastikan `tujuan.txt` sudah ada di memory  

```c
static int kenz_getattr(const char *path, struct stat *st,
                         struct fuse_file_info *fi)
{
    (void)fi;                           // tipe file fi yang sebelumnya struct diubah jadi void
    memset(st, 0, sizeof(*st));         // seluruh struct st diisi 0 dulu, inisialisasi

    if (strcmp(path, "/") == 0) {       // kalau pathnya directory root
        /* Root directory */
        st->st_mode  = S_IFDIR | 0755;  // set ST_MODE sebagai directory dengan permission 755
        st->st_nlink = 2;               /* directory normal umumnya punya 2 hard link */
        return 0;                       /* yaitu . dirinya sendiri dan .. parentnya   */
    }

    if (is_virtual(path)) {
        ensure_virtual();                     // jika suatu file adalah file virtaual
        st->st_mode  = S_IFREG | 0444;        // isi mode : regular file biasa, read only semua  
        st->st_nlink = 1;                     // hardlink file biasa biasanya cuma 1
        st->st_size  = (off_t)virtual_size;   // off_t itu tipe data ukuran atau offset file
        return 0;
    }

    // kalau path tidak menunjuk ke root dan file virtual maka passthrough, rp : real path
    char rp[PATH_MAX];
    if (real_path(rp, path) < 0) return -ENAMETOOLONG; // jk gagal ubah path virtual jadi path lengkap

    if (lstat(rp, st) < 0) return -errno;  // lstat artinya ambil metadata rp, masukin ke st
    return 0;
}
```
Fungsi untuk mengambil metadata file. Sebelum memanggil `cat`, `ls`, dan `stat` biasanya linux akan memanggil fungsi ini terlebih dahulu. Fungsi ini butuh parameter path, variabel untuk output metadata filenya, serta info tambahan dari fuse
```c
static int kenz_readdir(const char *path, void *buf,
                          fuse_fill_dir_t filler,
                          off_t offset, struct fuse_file_info *fi,
                          enum fuse_readdir_flags flags)
{
    (void)offset; (void)fi; (void)flags;

    if (strcmp(path, "/") != 0) return -ENOENT;  // selain root return "file tidak ditemukan"

    filler(buf, ".",  NULL, 0, 0);               // filesystem normal linux memang memiliki 2 entry
    filler(buf, "..", NULL, 0, 0);               

    DIR *dp = opendir(source_dir);               // masuk ke source dir
    if (!dp) return -errno;

    struct dirent *de;                           // struct untuk satu entry file directory
    while ((de = readdir(dp)) != NULL) {         // selagi pas dibaca ada isinya..
        if (de->d_name[0] == '.') continue;      // skip kalau awal file ada titiknya alias file hidden
        filler(buf, de->d_name, NULL, 0, 0);     // kalau bukan hidden, tambahkan nama file ini ke buf
    }
    closedir(dp);

    filler(buf, "tujuan.txt", NULL, 0, 0);        // buf ditambahi virtual entry
    return 0;
}
```
Fungsi ini untuk menampilkan isi directory. Jika user ingin menampilkan list file dari folder mountpointnya, linux akan memanggil `readdir` terlebih dahulu supaya ditambahkan file virtual `tujuan.txt` begitu melewati FUSE, parameter-parameternya sebagai berikut:
- `path` merupakan directory yang sedang dibaca
- `buf` tempat menyimpan nama-nama file ketika user menjalankan `ls`
- `filler` itu function FUSE untuk menambahkan entry file ke buffer 

```c
static int kenz_open(const char *path, struct fuse_file_info *fi)
{
    if (is_virtual(path)) {                                        // kalau file merupakan tujuan.txt
        if ((fi->flags & O_ACCMODE) != O_RDONLY) return -EACCES;   // filter permission, harus rdonly
        return 0;                                                  // kalau nggak rdonly return EACCES
    }

    char rp[PATH_MAX];                                              // set kapasitas real path
    if (real_path(rp, path) < 0) return -ENAMETOOLONG;              // ubah rp ke format path lengkap

    int fd = open(rp, fi->flags);                                   // buka realpath dgn mode sesuai.. 
    if (fd < 0) return -errno;                                      // .. permission file
    close(fd);
    return 0;
}
```
Ini fungsi untuk membuka path file, parameternya butuh path & info file FUSE yang variabelnya dinamakan `fi`, utamanya yang terpakai adalah `fi->flags` atau bagian permissionnya
```c
static int kenz_read(const char *path, char *buf, size_t size,
                      off_t offset, struct fuse_file_info *fi)
{                        // offset : mulai baca dari byte berapa?
    (void)fi;

    if (is_virtual(path)) {  // kalau file virtual masuk sini
        ensure_virtual();
        if (offset >= (off_t)virtual_size) return 0;  // jika posisi baca >= ukuran file virtual, return
        size_t avail = virtual_size - (size_t)offset; // hitung jarak dari titi mulai (offset) ke akhir file
        size_t n     = size < avail ? size : avail;
        memcpy(buf, virtual_content + offset, n);     // mulai baca dari posisi offset, masukkan ke buf
        return (int)n;                                // return jumlah byte yanh berhasil dibaca
    }

    // kalau bukan virtual masuk sini, di-passthrough
    char rp[PATH_MAX];
    if (real_path(rp, path) < 0) return -ENAMETOOLONG; // ubah ke path lengkap

    int fd = open(rp, O_RDONLY);
    if (fd < 0) return -errno;

    int n = pread(fd, buf, size, offset);  // baca file dari offset, sepanjang size, simpan di buf
    int saved_errno = errno;
    close(fd);

    if (n < 0) return -saved_errno;        // kalau pread gagal, return error linux
    return n;
}
```
jika `getattr` menanyakan info file dan `open` memeriksa apakah file boleh dibuka, maka `read` akan mengirim isi file ke user, fungsi inilah yang memberikan byte file ketika user memanggil `cat`

```c
static const struct fuse_operations kenz_ops = {
    .getattr = kenz_getattr,
    .readdir = kenz_readdir,
    .open    = kenz_open,
    .read    = kenz_read,
};
```
struct ini adalah pointer yang menunjuk ke fungsi-fungsi yang telah dibuat sebelumnya sesuai kebutuhan OS.
```c
int main(int argc, char *argv[])
{
    if (argc < 3) {    // perintah kurang dari 3 argumen berarti salah
        fprintf(stderr,
            "Usage: %s <source_directory> <mount_directory> [FUSE options]\n",
            argv[0]);
        return 1;
    }

    /* argv[1] = source_dir, argv[2] = mount_dir
       Shift so FUSE only sees: program mount_dir [fuse_opts] */

    if (!realpath(argv[1], source_dir)) {     // kalau real path gagal diubah jadi path absolut...
        perror("realpath(source_directory)"); // ...print error otomatis berdasarkan errno
        return 1;
    }

    size_t slen = strlen(source_dir);              // hapus slash terakhir pada path biar gak double waktu digabung
    if (slen > 1 && source_dir[slen - 1] == '/')
        source_dir[slen - 1] = '\0';

    int fuse_argc = argc - 1;                      // argumen dikurangi 1 karena FUSE tdk perlu tahu source directory
    char **fuse_argv = malloc((fuse_argc + 1) * sizeof(char *));   // alokasi array arg berupa pointer ke pointer string
    if (!fuse_argv) { perror("malloc"); return 1; }

    fuse_argv[0] = argv[0];
    fuse_argv[1] = argv[2];            // argument mount point digeser dari arg[2] ke arg[1]
    for (int i = 3; i < argc; i++)     // jaga jaga kalau ada command tambahan misal -f supaya ikut diteruskan ke FUSE
        fuse_argv[i - 1] = argv[i];
    fuse_argv[fuse_argc] = NULL;

    int ret = fuse_main(fuse_argc, fuse_argv, &kenz_ops, NULL); 

    free(fuse_argv);
    free(virtual_content);
    return ret;
}
```
Masuk fungsi main, kita butuh parameter argumen count dan argumen vector, dalam hal ini :
```
argv[0] = "./kenz_rescue"
argv[1] = "amba_files"
argv[2] = "mnt"
```
Maka jika user menjalankan dengan argumen < 3, berarti user memberikan perintah yang salah.  
Pada main terdapat `fuse_main` yang menjadi function utama library FUSE, tugasnya mount filesystem, register callback, tunggu request kernel dan jalankan callback sesuai operasi filesystem yang dibutuhkan.

## Output
1. Compile kenz_rescue.c
2. Jalankan kenz_rescue.c dengan argumen folder source `amba_files` dan folder mount `mnt`

   Harusnya setelah ini dijalankan, `mnt` berubah menjadi mountpoint, diperiksa dengan perintah `mountpoint mnt`  
4. Cek isi folder mount `mnt` dan folder source `amba_files`, keduanya harus sama, namun pada `mnt` ditambah `tujuan.txt`
5. Pakai tree biar lebih gampang dilihat
6. Coba buka file `1.txt` di folder mount dengan `file.txt` di folder source, isinya harus sama
7. Kalau kita coba buka file `tujuan.txt` di folder source `amba_files` nggak bakal ada karena munculnya di folder mount setelah kena FUSE
8. Coba buka `tujuan.txt` pada folder mount, harusnya berisi gabungan fragmen koordinat tiap-tiap file .txt setelah prefix `KOORD:`
9. Perintah diff dan loop berfungsi untuk memeriksa apakah FUSE berhasil mirror sempurna atau disebut passthrough. perintah `diff` membandingkan file yang txt 1 sampai 7 pada dua folder berbeda, jika sama persis maka print OK
10. Jalankan perintah `stat` untuk mengetahui ukuran byte beserta permissionnya
11. Jalankan perintah `wc` untuk mengetahui ukuran byte hasil read virtual, outputnya harus sama dengan ukuran yang tertera setelah menjalankan fungsi `stat` pada point sebelumnya
12. Terus unmount
13. Cek apakah `mnt/` sudah bukan mountpoint lagi, harusnya sudah lah ya
14. Cek list folder `mnt/`, harusnya kosong karena sudah tidak mount lagi
15. Cek list folder source `amba_files`, harusnya tetap  

<img width="1108" height="917" alt="image" src="https://github.com/user-attachments/assets/3bf63397-8345-4eae-b3dc-153abb508819" /><br>  
<img width="1210" height="513" alt="image" src="https://github.com/user-attachments/assets/26be2ba6-5eaa-4c09-af43-7e38f8871cf6" /><br>  


# Soal 2
## Penjelasan Kode
### fuse.c
```c
#define FUSE_USE_VERSION 31
#include <fuse.h>       // tulis versi dulu baru include fuse.h
#include <stdio.h>      // printf, perror
#include <stdlib.h>     // malloc, free
#include <string.h>     // memcpy, strlen, strcmp
#include <errno.h>      // kode error (ENOENT, ENOMEM, dll)
#include <fcntl.h>      // O_CREAT, O_RDONLY, dll (flag buka file)
#include <dirent.h>     // opendir, readdir, closedir
#include <unistd.h>     // pread, pwrite, access, unlink
#include <sys/stat.h>   // stat, lstat, mkdir
#include <sys/types.h>  // tipe data seperti off_t, mode_t
#include <utime.h>      // utimensat (update timestamp)
#include <time.h>       // struct timespec

#define XOR_KEY     0x76      // key XOR pakai 118 desimal
#define ENC_EXT     ".enc"    // belakang ditambahkan .enc ...
#define ENC_EXT_LEN 4         // ...panjang teks tambahan adalah 4
```
Bagian pertama adalah import library, kita harus mendefinisikan versi fuse nya sebelum import library fuse, lalu blok selanjutnya merupakan konfigurasi & definisi variabel global.
```c
static void build_enc_path(char *buf, size_t size, const char *fuse_path) {
    char tmp[4096];
    snprintf(tmp, sizeof(tmp), "%s%s", encrypted_dir, fuse_path);
    // gabung path folder source dengan path yang diminta user, hasil penggabungan disimpan di tmp

    struct stat st;   // menampung metadata dari OS
    int is_dir = 0;   // menentukan apakah path berupa folder atau bukan, defaultnya dianggap bukan folder

    if (stat(tmp, &st) == 0 && S_ISDIR(st.st_mode)) {   // panggil stat buat lihat metadata
        is_dir = 1;                                     // kalau stat berhasil dan st.st_mode ternyata sebuah dir
    }                                                   // ... ubah flagnya jadi 1

    if (is_dir) {
        snprintf(buf, size, "%s%s", encrypted_dir, fuse_path); // kalau sebuah dir, tulis ke buf tanpa ditambahkan.enc
    } else {
        size_t plen = strlen(fuse_path);
        if (plen >= (size_t)ENC_EXT_LEN &&
            strcmp(fuse_path + plen - ENC_EXT_LEN, ENC_EXT) == 0) { // pas dibandingkan ada .enc, tulis apa adanya
            snprintf(buf, size, "%s%s", encrypted_dir, fuse_path);
        } else {
            snprintf(buf, size, "%s%s%s", encrypted_dir, fuse_path, ENC_EXT); // kalau belum ya ditambahkan
        }
    }
}

```
Selanjutnya ada fungsi `build_enc_path()` yang tugasnya menerjemahkan path yang user lihat menjadi path asli di `encrypted_storage`, cara kerjanya:
1. Coba gabungkan path tanpa tambahan apapun
2. Jika path sebuah folder, tidak perlu ditambahkan `.enc`
3. Jika sebuah file, periksa lagi apakah sudah berakhiran `.enc` atau belum
   Jika belum ada tambahan `.enc` maka beri tambahan `.enc`
Fungsi ini punya 3 parameter yaitu, `buf` untuk menyimpan hasil path, lalu ada `size` sebagai kapasitas `buf` dan `fuse_path` yang merupakan path yang diminta user
```c
static void enc_path(char *buf, size_t size, const char *fuse_path) {
    char tmp[4096];
    snprintf(tmp, sizeof(tmp), "%s%s", encrypted_dir, fuse_path);
    struct stat st;
    if (stat(tmp, &st) == 0 && S_ISDIR(st.st_mode)) {
        snprintf(buf, size, "%s", tmp);
        return;
    }

    size_t plen = strlen(fuse_path);
    if (plen >= (size_t)ENC_EXT_LEN &&
        strcmp(fuse_path + plen - ENC_EXT_LEN, ENC_EXT) == 0) {
        snprintf(buf, size, "%s%s", encrypted_dir, fuse_path);
    } else {
        snprintf(buf, size, "%s%s%s", encrypted_dir, fuse_path, ENC_EXT);
    }
}
```
`enc_path()` merupakan versi lebih ringkas, jika path merupakan sebuah folder akan langsung direturn
```c
static void xor_buffer(char *buf, size_t len) {
    for (size_t i = 0; i < len; i++) {
        buf[i] ^= XOR_KEY;
    }
}
```
Di sini letak fungsi enkripsi XORnya
```c
static int xorfs_getattr(const char *path, struct stat *stbuf) {
    char enc[4096];
    enc_path(enc, sizeof(enc), path);  // buat path 

    int res = lstat(enc, stbuf);       // ambil info dari path yang sudah diberi .enc
    if (res == -1) return -errno;

    stbuf->st_uid = 0;   // paksa uid dan gid supaya 0 yang artinya file jadi milik root
    stbuf->st_gid = 0;   // ... supaya semua file di fuse_mount terlihat seperti milik root

    stbuf->st_atime = 0; // paksa semua timestamp jadi 0 mengikuti ketentuan soal
    stbuf->st_mtime = 0;
    stbuf->st_ctime = 0;

    if (S_ISDIR(stbuf->st_mode)) {  // ukuran folder dipaksa 0 supaya menyesuaikan contoh output di soal
        stbuf->st_size = 0;
    }

    return 0;
}
```
Fuse operation pertama : getattr, misal ketika user menjalankan perintah `ls -l`, maka fungsi ini akan membaca path, mengambil info dari OS, dan memodifikasi beberapa info sebelum dikembalikan
```c
static int xorfs_access(const char *path, int mask) {
    char enc[4096];
    enc_path(enc, sizeof(enc), path);

    int res = access(enc, mask);
    if (res == -1) return -errno;
    return 0;
}
```
Fungsi ini memeriksa apakah pengirim request memiliki akses, jika return -1 artinya pengirim request tidak punya akses
```c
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
        st.st_mode = de->d_type << 12; // ubah tipe dari format bawaan dirent ke format stat

        char display_name[256];
        strncpy(display_name, de->d_name, sizeof(display_name) - 1); // salin nama file asli
        display_name[sizeof(display_name) - 1] = '\0';               // belakangnya dikasih \0

        size_t nlen = strlen(display_name);
        if (nlen > (size_t)ENC_EXT_LEN &&
            strcmp(display_name + nlen - ENC_EXT_LEN, ENC_EXT) == 0) {
            display_name[nlen - ENC_EXT_LEN] = '\0';  // hapus .enc terus belakangnya dikasih \0
        }

        if (filler(buf, display_name, &st, 0)) break; // tambahkan display_name yang sudah dipotong, simpan ke buf
    }                                                 // ... untuk ditampilkan

    closedir(dp);
    return 0;
}
```
Fungsi untuk memotong `.enc` sebelum ditampilkan ke user
```c
static int xorfs_mkdir(const char *path, mode_t mode) {
    char enc[4096];
    snprintf(enc, sizeof(enc), "%s%s", encrypted_dir, path);

    int res = mkdir(enc, mode);
    if (res == -1) return -errno;
    return 0;
}

static int xorfs_rmdir(const char *path) {
    char enc[4096];
    snprintf(enc, sizeof(enc), "%s%s", encrypted_dir, path);

    int res = rmdir(enc);
    if (res == -1) return -errno;
    return 0;
}
```
Di sini ada fungsi mkdir untuk membuat direktori dengan parameter path dan mode, lalu ada rmdir untuk menghapus direktori dengan parameter path yang akan dihapus
```c
static int xorfs_create(const char *path, mode_t mode, struct fuse_file_info *fi) {
    char enc[4096];
    enc_path(enc, sizeof(enc), path);

    int fd = open(enc, fi->flags | O_CREAT | O_TRUNC, mode);
    if (fd == -1) return -errno;

    fi->fh = fd; // simpan fd ke fh, fh : file handle
    return 0;
}
```
Tiap kali user membuat file baru di fuse_mount, fungsi ini akan membuat file kosong di `encrypted_storage`, lalu memanggil fungsi `enc_path()` untuk menambahkan `.enc`. Parameternya pakai path, mode dan fuse_file_info.  
`fi->flags | O_CREAT | O_TRUNC` maksudnya :
- Pakai flag baca / tulis dari user
- Kalau belum ada filenya maka buatv baru
- Kalau sudah ada maka kosongkan isi filenya dulu
```c
  static int xorfs_open(const char *path, struct fuse_file_info *fi) {
    char enc[4096];
    enc_path(enc, sizeof(enc), path);

    int fd = open(enc, fi->flags);
    if (fd == -1) return -errno;

    fi->fh = fd;
    return 0;
}
```
Fungsi ini unutk membuka file yang sudah ada di `fuse_mount`, open tidak membuat file baru, open hanya membuka file yang sudah ada, tidak perlu menggunakan parameter mode karena sudah di set waktu file dibuat pada `create()`
```c
static int xorfs_read(const char *path, char *buf, size_t size, off_t offset,
                      struct fuse_file_info *fi) {
    (void) path;

    int res = pread(fi->fh, buf, size, offset);
    if (res == -1) return -errno;

    xor_buffer(buf, res); 
    return res;// res : jumlah byte yang berhasil dibaca
}
```
Fungsi ini dipanggil tiap user membaca issi file lewat fuse_mount, di sinilah deskripsi terjadi dengan memanggil fungsi `XOR_buffer()` yang sebelumnya dibuat. Terdapat fungsi bawaan `pread` yang berbeda dari read biasa karena `pread` bisa membaca dari posisi offset tertentu 
```c
static int xorfs_write(const char *path, const char *buf, size_t size, off_t offset,
                       struct fuse_file_info *fi) {
    (void) path;

    char *enc_buf = malloc(size);  // alokasi ruang untuk enkripsi
    if (!enc_buf) return -ENOMEM;

    memcpy(enc_buf, buf, size);    // copy isi buf ( input user ) ke enc_buf
    xor_buffer(enc_buf, size);     // panggil fungsi unutk enkripsi

    int res = pwrite(fi->fh, enc_buf, size, offset); // tulis hasilnya ke file handler
    free(enc_buf);                                   // wadah untuk enkripsi dihapus karena sudah tidak terpakai

    if (res == -1) return -errno;
    return res;
}
```
Fungsi ini dipanggil tiap kali user menulis ke file lewat fuse_mount, parameternya ada path, buf tempat menyimpan input dari user dll.
```C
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
```
Truncate memotong file jadi sepanjang `size` byte. Kalau `size` lebih kecil dari isi file sekarang, sisanya dibuang. Kalau `size` lebih besar, file dipanjangkan dengan byte nol. Tidak perlu enkripsi karena tidak ada data baru yang ditulis.  

Fungsi kedua untuk menghapus file dari encrypted_storage. unlink namanya aneh tapi artinya simpel: putus hubungan antara nama file dan datanya di disk. Kalau tidak ada yang pakai lagi, datanya ikut terhapus. Tidak perlu enkripsi karena tidak baca/tulis isi file.  

`utimens()` mengupdate waktu akses dan modifikasi file. ts[0] = waktu akses, ts[1] = waktu modifikasi. AT_FDCWD artinya pakai direktori kerja saat ini sebagai referensi. AT_SYMLINK_NOFOLLOW artinya kalau filenya adalah symlink (file shortcut yang isinya cuma nunjuk alamat file asli, update symlink-nya langsung, file asli nggak perlu diupdate  

Finally `release()` untuk menutup file descriptor yang dibuka sejak open/create. Tidak ada return error karena close hampir tidak pernah gagal dan FUSE tidak mengharapkan error dari release. Ini pasangan wajib dari open: setiap file yang dibuka harus ditutup.

---

### Dockerfile
```c
FROM ubuntu:latest

# Install dependencies yang dibutuhkan server
RUN apt-get update && apt-get install -y \         // refresh daftar paket tersedia dan installl tanpa tunggu konfirmasi
    libfuse2 \                                     // install libfuse
    fuse \
    && rm -rf /var/lib/apt/lists/*                 // hapus cache setelah install selesai

WORKDIR /app                                       // workdir ada di /app, kalau folder blm ada, buat otomatis
COPY server /app/server                            // copy file server, masukin container app
RUN chmod +x /app/server                           // kasih permission execute buat /app/server
RUN mkdir -p /app/db                               // keterangan di bawah
EXPOSE 9000                                        // deklarasikan container punya pintu di port 9000
CMD ["/app/server"]                                // jalankan server saat container jalan
```
`RUN mkdir -p /app/db` membuat folder /app/db di dalam container. Folder ini nantinya akan jadi titik temu antara container dan dunia luar lewat bind mount. -p artinya buat semua folder parent yang belum ada sekalian. Isi folder ini tidak penting untuk saat ini, karena nanti saat container jalan, folder ini akan "ditimpa" oleh isi fuse_mount dari luar.

---
### client.c
```c
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/socket.h>

#define SERVER_IP   "127.0.0.1"
#define SERVER_PORT 9000
#define BUF_SIZE    4096

int main() {
    int sock;
    struct sockaddr_in server_addr;
    char send_buf[BUF_SIZE];
    char recv_buf[BUF_SIZE];
    int n;

    // Buat socket
    sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) {
        perror("socket");
        exit(EXIT_FAILURE);
    }

    // Konfigurasi alamat server
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family      = AF_INET;
    server_addr.sin_port        = htons(SERVER_PORT);
    server_addr.sin_addr.s_addr = inet_addr(SERVER_IP);

    // Konek ke server
    if (connect(sock, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0) {
        perror("connect");
        close(sock);
        exit(EXIT_FAILURE);
    }

    printf("Terhubung ke server %s:%d\n", SERVER_IP, SERVER_PORT);
    printf("Ketik perintah (contoh: HELP, LIST DATABASE, EXIT untuk keluar):\n\n");

    // Loop interaktif
    while (1) {
        printf("> ");
        fflush(stdout);

        // Baca input dari user
        if (fgets(send_buf, sizeof(send_buf), stdin) == NULL) break;

        // Trim newline
        send_buf[strcspn(send_buf, "\n")] = '\0';

        // Keluar jika user ketik EXIT
        if (strcasecmp(send_buf, "EXIT") == 0) {
            printf("Keluar...\n");
            break;
        }

        // Tambahkan newline sebelum kirim ke server
        strcat(send_buf, "\n");

        // Kirim ke server
        if (send(sock, send_buf, strlen(send_buf), 0) < 0) {
            perror("send");
            break;
        }

        // Terima response dari server
        memset(recv_buf, 0, sizeof(recv_buf));
        n = recv(sock, recv_buf, sizeof(recv_buf) - 1, 0);
        if (n < 0) {
            perror("recv");
            break;
        } else if (n == 0) {
            printf("Server menutup koneksi.\n");
            break;
        }

        recv_buf[n] = '\0';
        printf("%s", recv_buf);
    }

    close(sock);
    return 0;
}
```
Program ini adalah antarmuka pengguna — yang dijalankan di terminal untuk berkomunikasi dengan server. Cara kerjanya seperti aplikasi chat: ketikaketik perintah, dikirim ke server lewat jaringan, server membalas dan user akan membaca balasannya. Terus begitu sampai user ketik EXIT. Tidak ada enkripsi di sini karena client.c hanya tukang kirim dan terima pesan lewat TCP port 9000. Urutannya seperti prosedur sock dan server pada umumnya:
1. Panggil `socket` untuk membuat sock
2. Konfigurasi alamat server
3. `Connect` ke server
4. Fungsi while yang di dalamnya ada :
   - Baca input
   - Trim newline sebelum perintah dijalankan
   - Keluar jika user mengetik EXIT
   - Tambahkan newline dan `send` ke server
   - Terima respons dari server dengan `recv`

## Output
### FUSE
1. Compile program FUSE
2. Jalankan file executable `fuse` dengan mounting point `fuse_mount`
3. Periksa apakah `fuse_mount` sudah menjadi mounting point
4. Tree
5. Tambahkan direktori `test` ke `encrypted_storage`
6. Tree lagi, kali ini seharusnya muncul folder `tests` yang sama pada `fuse_mount`
7. Masuk ke folder `fuse_mount`
8. Buat file `a.txt`, tulis pesan di dalamnya
9. Tulis pesan dalam `test/test.txt`
10. Lihat list folder `fuse_mount` setelah ditambahi file
11. Lihat juga informasi detailnya
12. Lihat isi folder `tests`
13. Hapus seluruh isi folder `fuse_mount`
14. Cek apakah isi `fuse_mount` sudah kosong
<img width="1269" height="842" alt="image" src="https://github.com/user-attachments/assets/52ba2b9e-f870-48bd-a82c-ad3bb2d61668" /><br>

15. Tree lagi, maka isi encrypted_storage akan menyesuaikan
16. Buat folder & file pada `fuse_mount`
17. Tree, folder & file yang sama akan muncul pada `encrypted_storage`
18. Baca isi file pada `encrypted_storage`, file sudah harus dienkripsi
19. Baca isi file pada `fuse_mount`, file harus berupa pesan asli
<img width="1016" height="701" alt="image" src="https://github.com/user-attachments/assets/d2af1f05-b618-4ee0-a9fa-c7954116a49e" /><br>  

20. Prasyarat soal point D
    Sebagai checker bahwa fuse berhasil, buat direktori "tests" didalam encrypted_storage. Download file "notes.csv.env" ke dalam direktori tests. Pastikan isi file terbaca pada mount point "fuse_mount"  

<img width="1278" height="432" alt="image" src="https://github.com/user-attachments/assets/bf4458a1-bf37-4e76-ae47-3c36ee1d3d1c" /><br>  

### Containerization
`sudo docker run` dijalankan sebagai root, tapi fuse_mount di-mount oleh user biasa. Root tidak bisa akses FUSE mount point milik user lain secara default. Solusinya edit /etc/`fuse.conf` dengan menjalankan `sudo nano /etc/fuse.conf` di terminal  
<br>  
-- Cari baris ini
#user_allow_other
<br>  
-- Hapus tanda # jadi:
user_allow_other
<br>  
1. Umount karena docker tidak bisa membaca mounting point
   ```
   fusermount -u fuse_mount
   ```
2. Mount ulang dengan flag -o allow_other
   ```
   ./fuse fuse_mount -o allow_other
   ```
3. Hapus jika masih ada image lain yang masih aktif
4. Create image db_app dengan port 9000
5. Cek apakah image berhasil dibuat
6. Cek container tersedia
7. Cek port yang sedang listening
<br>  
<img width="1277" height="385" alt="image" src="https://github.com/user-attachments/assets/ccbf007b-41cd-4d31-bd46-58c69577ea0a" /><br>  

### Integration
1. Jalankan file executable client
2. Ketik perintah dalam container
3. Periksa struktur folder, maka akan muncul history.log
<br>
<img width="671" height="768" alt="image" src="https://github.com/user-attachments/assets/62366616-9f66-4fdd-ac7a-872fb79caa61" /><br>  












---
