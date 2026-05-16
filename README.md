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
