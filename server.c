#include <arpa/inet.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define PORT 8080
#define BUFFER_SIZE 1024

void send_ok_header(int client) {
    const char *hdr = "HTTP/1.1 200 OK\r\n"
                      "Content-Type: text/html; charset=utf-8\r\n"
                      "Connection: close\r\n"
                      "\r\n";
    send(client, hdr, strlen(hdr), 0);
}

void send_404(int client, const char *path) {
    const char *hdr = "HTTP/1.1 404 Not Found\r\n"
                      "Content-Type: text/html; charset=utf-8\r\n"
                      "Connection: close\r\n"
                      "\r\n";
    send(client, hdr, strlen(hdr), 0);

    char body[256];
    int n = snprintf(body, sizeof body,
                     "<!doctype html><h1>404 Not Found</h1><p>Missing: %s</p>",
                     path ? path : "");
    if (n > 0) {
        send(client, body, (size_t)n, 0);
    }
}

void drain_request_headers(int client) {
    char buf[2048];
    int state = 0; // tracks CRLFCRLF
    for (;;) {
        ssize_t n = recv(client, buf, sizeof buf, 0);
        if (n <= 0) return; // client closed or error
        for (ssize_t i = 0; i < n; ++i) {
            char c = buf[i];
            switch (state) {
                case 0: state = (c == '\r') ? 1 : 0; break;
                case 1: state = (c == '\n') ? 2 : 0; break;
                case 2: state = (c == '\r') ? 3 : 0; break;
                case 3: state = (c == '\n') ? 4 : 0; break;
            }
            if (state == 4) return; // reached end of headers (CRLFCRLF)
        }
        // continue reading if more header bytes are pending
    }
}

void send_file(int client, const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) {
        send_404(client, path);
        return;
    }

    send_ok_header(client);

    char buf[BUFFER_SIZE];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) {
        send(client, buf, n, 0);
    }
    fclose(f);
}

int main() {
    // Creating a TCP socket
    int server_fd = socket(AF_INET, SOCK_STREAM, 0); // AF_INET = IPv4, SOCK_STREAM = TCP, protocol=0 default protocol
    if (server_fd < 0) {
        perror("socket");
        exit(1);
    }
    // Prevents "address already in use" on quick restarts
    int opt = 1;
    // Sets option on the socket: (socket, socket layer, allows reusing local port, pointer, size of value)
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr = {0}; // creates ipv4 socket address and initalize it to zero
    addr.sin_family = AF_INET; // tells kernel this is ipv4
    addr.sin_addr.s_addr = INADDR_ANY; // any local interface
    addr.sin_port = htons(PORT); // host to network byte order

    if (bind(server_fd, (struct sockaddr*)&addr, sizeof addr) < 0) {
        perror("bind");
        close(server_fd);
        exit(1);
    }

    if (listen(server_fd, 5) < 0) {
        perror("listen");
        close(server_fd);
        exit(1);
    }
    printf("Listening on http://localhost:%d\n", PORT);

    for (;;) {
        struct sockaddr_in cli;
        socklen_t len = sizeof cli;

        int client = accept(server_fd, (struct sockaddr*)&cli, &len);
        if (client < 0) {
            perror("accept");
            continue;
        }
        printf("Client connected\n");
        drain_request_headers(client); // read and discard the HTTP request header (prevents TCP RST)
        send_file(client, "index.html"); // sends 200 or 404
        printf("Client disconnected\n");

        close(client);
    }
    return 0;
}