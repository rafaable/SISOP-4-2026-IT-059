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

/* ─── globals ─────────────────────────────────────────────────── */
static char source_dir[PATH_MAX];   /* absolute path to amba_files/ */
static char *virtual_content = NULL; /* cached content of tujuan.txt  */
static size_t virtual_size   = 0;

/* ─── helpers ─────────────────────────────────────────────────── */

/* Build a real path in source_dir for a mount-relative path.
   Returns 0 on success, -1 if path too long. */
static int real_path(char out[PATH_MAX], const char *mount_rel)
{
    int n = snprintf(out, PATH_MAX, "%s%s", source_dir, mount_rel);
    return (n < 0 || n >= PATH_MAX) ? -1 : 0;
}

/* Return 1 if the path is the virtual file, 0 otherwise. */
static int is_virtual(const char *path)
{
    return strcmp(path, "/tujuan.txt") == 0;
}

/* ─── virtual content builder ─────────────────────────────────── */

/*
 * Read amba_files/1.txt … 7.txt in order.
 * For each file, find the first line that starts with "KOORD: " and
 * extract the fragment after the prefix.
 * Assemble: "Tujuan Mas Amba: <frag1><frag2>...<frag7>\n"
 *
 * Result is malloc'd; caller must free().
 * Returns NULL on hard error (malloc failure, etc.).
 */
static char *build_virtual_content(size_t *out_size)
{
    /* We'll accumulate fragments in a dynamically grown buffer. */
    char coord_concat[4096] = {0};
    size_t coord_len = 0;

    for (int i = 1; i <= 7; i++) {
        char fpath[PATH_MAX];
        snprintf(fpath, PATH_MAX, "%s/%d.txt", source_dir, i);

        FILE *fp = fopen(fpath, "r");
        if (!fp) {
            /* File missing – skip, keep going */
            continue;
        }

        char line[1024];
        while (fgets(line, sizeof(line), fp)) {
            /* Strip trailing newline */
            size_t len = strlen(line);
            if (len > 0 && line[len - 1] == '\n') line[--len] = '\0';
            if (len > 0 && line[len - 1] == '\r') line[--len] = '\0';

            const char *prefix = "KOORD: ";
            size_t plen = strlen(prefix);
            if (strncmp(line, prefix, plen) == 0) {
                const char *frag = line + plen;
                size_t flen = strlen(frag);
                if (coord_len + flen < sizeof(coord_concat) - 1) {
                    memcpy(coord_concat + coord_len, frag, flen);
                    coord_len += flen;
                }
                break; /* only first KOORD: line per file */
            }
        }
        fclose(fp);
    }

    /* Format: "Tujuan Mas Amba: <coords>\n" */
    const char *header = "Tujuan Mas Amba: ";
    size_t total = strlen(header) + coord_len + 1 /* \n */ + 1 /* \0 */;
    char *buf = malloc(total);
    if (!buf) return NULL;

    snprintf(buf, total, "%s%s\n", header, coord_concat);
    *out_size = total - 1; /* size without the \0 */
    return buf;
}

/* Ensure virtual_content is populated (idempotent after first call). */
static void ensure_virtual(void)
{
    if (virtual_content) return;
    virtual_content = build_virtual_content(&virtual_size);
    if (!virtual_content) {
        /* Fallback: empty output */
        virtual_content = strdup("Tujuan Mas Amba: \n");
        virtual_size    = strlen(virtual_content);
    }
}

/* ─── FUSE callbacks ───────────────────────────────────────────── */

static int kenz_getattr(const char *path, struct stat *st,
                         struct fuse_file_info *fi)
{
    (void)fi;
    memset(st, 0, sizeof(*st));

    if (strcmp(path, "/") == 0) {
        /* Root directory */
        st->st_mode  = S_IFDIR | 0755;
        st->st_nlink = 2;
        return 0;
    }

    if (is_virtual(path)) {
        ensure_virtual();
        st->st_mode  = S_IFREG | 0444;
        st->st_nlink = 1;
        st->st_size  = (off_t)virtual_size;
        return 0;
    }

    /* Passthrough: stat the real file */
    char rp[PATH_MAX];
    if (real_path(rp, path) < 0) return -ENAMETOOLONG;

    if (lstat(rp, st) < 0) return -errno;
    return 0;
}

static int kenz_readdir(const char *path, void *buf,
                          fuse_fill_dir_t filler,
                          off_t offset, struct fuse_file_info *fi,
                          enum fuse_readdir_flags flags)
{
    (void)offset; (void)fi; (void)flags;

    if (strcmp(path, "/") != 0) return -ENOENT;

    filler(buf, ".",  NULL, 0, 0);
    filler(buf, "..", NULL, 0, 0);

    /* Real entries from source_dir */
    DIR *dp = opendir(source_dir);
    if (!dp) return -errno;

    struct dirent *de;
    while ((de = readdir(dp)) != NULL) {
        if (de->d_name[0] == '.') continue; /* skip hidden */
        filler(buf, de->d_name, NULL, 0, 0);
    }
    closedir(dp);

    /* Virtual entry */
    filler(buf, "tujuan.txt", NULL, 0, 0);

    return 0;
}

static int kenz_open(const char *path, struct fuse_file_info *fi)
{
    if (is_virtual(path)) {
        if ((fi->flags & O_ACCMODE) != O_RDONLY) return -EACCES;
        return 0;
    }

    char rp[PATH_MAX];
    if (real_path(rp, path) < 0) return -ENAMETOOLONG;

    int fd = open(rp, fi->flags);
    if (fd < 0) return -errno;
    close(fd);
    return 0;
}

static int kenz_read(const char *path, char *buf, size_t size,
                      off_t offset, struct fuse_file_info *fi)
{
    (void)fi;

    if (is_virtual(path)) {
        ensure_virtual();
        if (offset >= (off_t)virtual_size) return 0;
        size_t avail = virtual_size - (size_t)offset;
        size_t n     = size < avail ? size : avail;
        memcpy(buf, virtual_content + offset, n);
        return (int)n;
    }

    /* Passthrough */
    char rp[PATH_MAX];
    if (real_path(rp, path) < 0) return -ENAMETOOLONG;

    int fd = open(rp, O_RDONLY);
    if (fd < 0) return -errno;

    int n = pread(fd, buf, size, offset);
    int saved_errno = errno;
    close(fd);

    if (n < 0) return -saved_errno;
    return n;
}

/* ─── fuse_operations struct ──────────────────────────────────── */

static const struct fuse_operations kenz_ops = {
    .getattr = kenz_getattr,
    .readdir = kenz_readdir,
    .open    = kenz_open,
    .read    = kenz_read,
};

/* ─── main ────────────────────────────────────────────────────── */

int main(int argc, char *argv[])
{
    if (argc < 3) {
        fprintf(stderr,
            "Usage: %s <source_directory> <mount_directory> [FUSE options]\n",
            argv[0]);
        return 1;
    }

    /* argv[1] = source_dir, argv[2] = mount_dir
       Shift so FUSE only sees: program mount_dir [fuse_opts] */
    if (!realpath(argv[1], source_dir)) {
        perror("realpath(source_directory)");
        return 1;
    }

    /* Remove trailing slash */
    size_t slen = strlen(source_dir);
    if (slen > 1 && source_dir[slen - 1] == '/')
        source_dir[slen - 1] = '\0';

    /* Build new argv for fuse_main: [argv[0], argv[2], argv[3..]] */
    int fuse_argc = argc - 1;
    char **fuse_argv = malloc((fuse_argc + 1) * sizeof(char *));
    if (!fuse_argv) { perror("malloc"); return 1; }

    fuse_argv[0] = argv[0];
    fuse_argv[1] = argv[2]; /* mount point */
    for (int i = 3; i < argc; i++)
        fuse_argv[i - 1] = argv[i];
    fuse_argv[fuse_argc] = NULL;

    int ret = fuse_main(fuse_argc, fuse_argv, &kenz_ops, NULL);

    free(fuse_argv);
    free(virtual_content);
    return ret;
}
