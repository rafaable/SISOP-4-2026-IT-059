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
