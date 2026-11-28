#define _POSIX_C_SOURCE 200809L

#include <arpa/inet.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

static volatile sig_atomic_t was_sighup = 0;

static void sighup_handler(int sig)
{
    (void)sig;
    was_sighup = 1;
}

int main(void)
{
    // Создание серверного сокета
    int server_fd;
    server_fd = socket(AF_INET, SOCK_STREAM, 0);

    if (server_fd == -1) {
        perror("socket");
        return EXIT_FAILURE;
    }

    int opt = 1;

    if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR,
                   &opt, sizeof(opt)) == -1) {
        perror("setsockopt");
        close(server_fd);
        return EXIT_FAILURE;
    }

    int port = 12345;
    struct sockaddr_in address;
    memset(&address, 0, sizeof(address));

    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons(port);

    if (bind(server_fd, (struct sockaddr *)&address,
             sizeof(address)) == -1) {
        perror("bind");
        close(server_fd);
        return EXIT_FAILURE;
    }

    if (listen(server_fd, 16) == -1) {
        perror("listen");
        close(server_fd);
        return EXIT_FAILURE;
    }

    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_handler = sighup_handler;
    sigemptyset(&action.sa_mask);
    action.sa_flags = 0;

    if (sigaction(SIGHUP, &action, NULL) == -1) {
        perror("sigaction");
        close(server_fd);
        return EXIT_FAILURE;
    }

    sigset_t blocked_mask;
    sigset_t original_mask;
    sigemptyset(&blocked_mask);
    sigaddset(&blocked_mask, SIGHUP);

    if (sigprocmask(SIG_BLOCK, &blocked_mask, &original_mask) == -1) {
        perror("sigprocmask");
        close(server_fd);
        return EXIT_FAILURE;
    }

    int client_fd = -1;
    char buffer[1024];

    printf("Сервер запущен. Порт %d, PID %ld\n", port, (long)getpid());

    // Основной цикл
    while (1) {
        fd_set read_fds;

        FD_ZERO(&read_fds);
        FD_SET(server_fd, &read_fds);

        if (client_fd != -1)
            FD_SET(client_fd, &read_fds);

        int max_fd = server_fd;

        if (client_fd > max_fd)
            max_fd = client_fd;

        int result = pselect(max_fd + 1, &read_fds,
                             NULL, NULL, NULL, &original_mask);

        if (result == -1) {
            if (errno == EINTR) {
                if (was_sighup) {
                    puts("Получен SIGHUP");
                    was_sighup = 0;
                }
                continue;
            }

            perror("pselect");
            break;
        }

        // Новое подключение
        if (FD_ISSET(server_fd, &read_fds)) {
            int fd = accept(server_fd, NULL, NULL);

            if (fd == -1) {
                perror("accept");
            } else {
                puts("Новое подключение");

                if (client_fd == -1)
                    client_fd = fd;
                else {
                    close(fd);
                    puts("Подключение закрыто");
                }
            }
        }

        // Получение данных
        if (client_fd != -1 && FD_ISSET(client_fd, &read_fds)) {
            ssize_t n = recv(client_fd, buffer,
                             sizeof(buffer), 0);

            if (n > 0)
                printf("Получено байтов: %zd\n", n);
            else if (n == 0) {
                puts("Клиент отключился");
                close(client_fd);
                client_fd = -1;
            } else {
                perror("recv");
                close(client_fd);
                client_fd = -1;
            }
        }
    }

    if (client_fd != -1)
        close(client_fd);

    close(server_fd);
    sigprocmask(SIG_SETMASK, &original_mask, NULL);

    return EXIT_FAILURE;
}
